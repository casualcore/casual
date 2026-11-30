//!
//! Copyright (c) 2022, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!
#include "common/unittest.h"

#include "queue/api/queue.h"
#include "queue/common/ipc/message.h"
#include "queue/unittest/utility.h"

#include "domain/unittest/manager.h"
#include "domain/unittest/configuration.h"

#include "gateway/unittest/utility.h"

#include "common/communication/instance.h"
#include "common/execute.h"
#include "common/sink.h"

#include "casual/tx.h"

namespace casual
{
   using namespace common;

   namespace test
   {
      namespace local
      {
         namespace
         {
            namespace configuration
            {
               constexpr auto base = R"(
domain: 
   groups: 
      -  name: base
      -  name: queue
         dependencies: [ base]
      -  name: user
         dependencies: [ queue]
      -  name: end
         dependencies: [ user]
   
   servers:
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/service/bin/casual-service-manager"
         memberships: [ base]
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/transaction/bin/casual-transaction-manager"
         memberships: [ base]
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/queue/bin/casual-queue-manager"
         memberships: [ queue]
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/gateway/bin/casual-gateway-manager"
         memberships: [ end]
   
)";
   
            } // configuration

            template< typename... Cs>
            auto domain( Cs&&... configurations)
            {
               return casual::domain::unittest::manager( local::configuration::base, std::forward< Cs>( configurations)...);
            }

            // lookup queue, if 'reserved' discard the lookup (unreserve the queue)
            auto lookup_and_discard( std::string name, auto context)
            {
               casual::queue::ipc::message::lookup::Request request{ process::handle()};
               request.context = std::move( context);
               request.name = std::move( name);
               auto result = communication::ipc::call( communication::instance::outbound::queue::manager::device(), request);

               if( result)
               {
                  casual::queue::ipc::message::lookup::discard::Request discard{ process::handle()};
                  discard.correlation = result.correlation;
                  std::ignore = communication::ipc::call( communication::instance::outbound::queue::manager::device(), discard);
               }

               return result;
            }


            auto message()
            {
               queue::Message result{ .payload = { .type = "payload", .data = unittest::random::binary( 1024)}};
               return result;
            }

            namespace dequeue
            {
               auto until( const std::string& queue)
               {
                  return unittest::fetch::until( [ queue]()
                  { 
                     return queue::dequeue( queue);
                  })
                  ( []( auto&& message)
                  {
                     return ! message.empty();
                  });
               }
            } // dequeue

         } // <unnamed>
      } // local

      TEST( test_queue, lookup_restriction_depending_on_where_the_lookup_comes_from)
      {
         common::unittest::Trace trace;


         auto b = local::domain( R"(
domain: 
   name: B
   queue:
      groups:
         -  alias: B
            queuebase: ':memory:'
            queues:
               -  name: b1
               -  name: b2
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         auto a = local::domain( R"(
domain: 
   name: A
   queue:
      groups:
         -  alias: A
            queuebase: ':memory:'
            queues:
               -  name: a1
               -  name: a2
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");
         auto state = gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected( 1));

         // internal
         {
            casual::queue::ipc::message::lookup::request::Context context;
            context.requester = decltype( context.requester)::internal;
            auto reply = local::lookup_and_discard( "b1", context);
            EXPECT_TRUE( reply);
         }

         // external
         {
            casual::queue::ipc::message::lookup::request::Context context;
            context.requester = decltype( context.requester)::external;
            // remote queue - absent
            EXPECT_TRUE( ! local::lookup_and_discard( "b1", context));
            // local queue
            EXPECT_TRUE( local::lookup_and_discard( "a1", context)); 
         }

         // external-discovery
         {
            casual::queue::ipc::message::lookup::request::Context context;
            context.requester = decltype( context.requester)::external_discovery;
            // remote queue - already discovered 
            EXPECT_TRUE( local::lookup_and_discard( "b1", context));
            // remote queue - not discovered
            EXPECT_TRUE( ! local::lookup_and_discard( "b2", context));
            // local queue
            EXPECT_TRUE( local::lookup_and_discard( "a1", context));
         }

      }

      TEST( test_queue, forward_a1_to_b1___shutdown_B__enqueue_a1__expect_forward_fail_to_a1_error___boot_B__enqueue_a1_expect_forward_success_to_b1)
      {
         common::unittest::Trace trace;

         // sink child signals 
         common::signal::callback::registration< common::code::signal::child>( [](){});


         auto boot_domain_b = []()
         {
            return local::domain( R"(
domain: 
   name: B
   queue:
      groups:
         -  alias: B
            queuebase: ':memory:'
            queues:
               -  name: b1
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         };

         auto b = boot_domain_b();

         auto a = local::domain( R"(
domain: 
   name: A
   queue:
      groups:
         -  alias: A
            queuebase: ':memory:'
            queues:
               -  name: a1
      forward:
         groups:
            -  alias: FA
               queues:
               -  source: a1
                  instances: 2
                  target: 
                     queue: b1
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected());

         const auto origin = local::message();
         
         // make sure all parts knows about b1
         queue::enqueue( "b1", origin);
         EXPECT_TRUE( ! queue::dequeue( "b1").empty());
         
         // shutdown b
         common::sink( std::move( b));

         // wait until we've lost the connection
         gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected( 0));

         {            
            // should fail, of course...
            EXPECT_ANY_THROW( queue::enqueue( "b1", origin));
         }

         // Add a few for the forward, they will block
         algorithm::for_n< 5>( [ &origin]()
         {
            queue::enqueue( "a1", origin);
         });

         // boot b again...
         b = boot_domain_b();
         a.activate();
         gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected( 1));


         // the forward should have "self heal" and work. We add a few more
         algorithm::for_n< 5>( [ &origin]()
         {
            queue::enqueue( "a1", origin);
         });

         // we should get the 5 from before the boot, and the 5 from after.
         algorithm::for_n< 10>( [ &origin]()
         {
            auto message = local::dequeue::until( "b1");

            ASSERT_TRUE( ! message.empty());
            EXPECT_TRUE( message.front().payload.data == origin.payload.data);
         });
      }


      TEST( test_queue, enable_enqueue_dequeue)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain: 
   name: B
   queue:
      groups:
         -  alias: B
            queuebase: ':memory:'
            queues:
               -  name: a
                  enable:
                     enqueue: false
               -  name: b
                  enable:
                     dequeue: false
               -  name: c
                  enable:
                     enqueue: false
                     dequeue: false
               -  name: d

                  
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");
         gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected());

         auto enqueue = []( std::string name) -> std::error_code
         {
            try
            {
               queue::Message message;
               queue::enqueue( name, message);
               return common::code::queue::ok;
            }
            catch( const std::system_error& error)
            {
               return error.code();
            }
         };

         auto dequeue = []( std::string name) -> std::error_code
         {
            try
            {
               auto message = queue::dequeue( name);
               if( ! message.empty())
                  return common::code::queue::ok;
               else 
                  return common::code::queue::no_message;
            }
            catch( const std::system_error& error)
            {
               return error.code();
            }
         };


         EXPECT_TRUE( enqueue( "a") == common::code::queue::no_queue);
         EXPECT_TRUE( enqueue( "b") == common::code::queue::ok);
         EXPECT_TRUE( enqueue( "c") == common::code::queue::no_queue);
         EXPECT_TRUE( enqueue( "d") == common::code::queue::ok);

         EXPECT_TRUE( dequeue( "a") == common::code::queue::no_message);
         EXPECT_TRUE( dequeue( "b") == common::code::queue::no_queue);
         EXPECT_TRUE( dequeue( "c") == common::code::queue::no_queue);
         // we've enqueued to d before
         EXPECT_TRUE( dequeue( "d") == common::code::queue::ok);

      }

      TEST( test_queue, domain_A_B__in_A__queue_forward_a_to_b__in_B__no_b___runtime_configure_B_add_b__expect_forward_to_b)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain: 
   name: B
   queue:
      groups:
         -  alias: B
            queuebase: ':memory:'
            queues:
               -  name: x                  
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         auto a = local::domain( R"(
domain: 
   name: A
   queue:
      groups:
         -  alias: A
            queuebase: ':memory:'
            queues:
               -  name: a
      forward:
         groups:
            -  alias: FA
               queues:
                  -  source: a
                     target: 
                        queue: b
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");
         gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected());

         // enqueue message to a
         queue::enqueue( "a", local::message());

         // add queue b in domain B
         {
            b.activate();

            auto user = casual::domain::unittest::configuration::get();

            ASSERT_TRUE( user.domain);
            ASSERT_TRUE( user.domain->queue);
            ASSERT_TRUE( user.domain->queue->groups);
            ASSERT_TRUE( user.domain->queue->groups->size() == 1);

            user.domain->queue->groups->at( 0).queues.push_back( casual::configuration::user::domain::queue::Queue{ .name = "b"});

            casual::domain::unittest::configuration::post( std::move( user));
         }

         // we're still in B
         // We expect the forward to kick in via topology update
         {
            auto message = local::dequeue::until( "b");
            EXPECT_TRUE( ! message.empty());
         }

      }

      TEST( test_queue, domain_A_B__queue_b_in_B___dequeue_b_in_transaction__no_message___expect_transaction_commit)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain: 
   name: B
   queue:
      groups:
         -  alias: B
            queuebase: ':memory:'
            queues:
               -  name: b             
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");
         gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected());


         ASSERT_TRUE( tx_begin() == TX_OK);

         // dequeue non existing message from b
         EXPECT_TRUE( queue::dequeue( "b").empty());
         
         EXPECT_TRUE( tx_commit() == TX_OK);

         // check outbound state
         {
            auto state = gateway::unittest::state();

            ASSERT_TRUE( state.outbound.groups.size() == 1);
            EXPECT_TRUE( state.outbound.groups.at( 0).pending.transactions.empty());
         }
      }
      
   } // test
} // casual
