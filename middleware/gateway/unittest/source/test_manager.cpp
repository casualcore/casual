//! 
//! Copyright (c) 2015, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!

#include "common/unittest.h"
#include "common/unittest/file.h"

#include "gateway/unittest/utility.h"

#include "gateway/manager/admin/model.h"
#include "gateway/manager/admin/server.h"
#include "gateway/message.h"

#include "common/environment.h"
#include "common/communication/instance.h"
#include "common/event/listen.h"
#include "common/message/event.h"

#include "common/message/domain.h"
#include "common/algorithm/is.h"
#include "common/posix.h"
#include "common/sink.h"

#include "transaction/context.h"

#include "service/call.h"
#include "service/unittest/utility.h"

#include "domain/unittest/manager.h"
#include "domain/unittest/configuration.h"
#include "domain/unittest/discover.h"
#include "domain/unittest/utility.h"
#include "domain/discovery/api.h"

#include "queue/api/queue.h"
#include "queue/unittest/utility.h"

#include "configuration/model/load.h"
#include "configuration/model/transform.h"
#include "configuration/unittest/utility.h"


namespace casual
{
   using namespace common;
   namespace gateway
   {

      namespace local
      {
         namespace
         {
            namespace configuration
            {
               constexpr auto servers = R"(
domain: 

   groups: 
      - name: base
      - name: user
        dependencies: [ base]
      - name: gateway
        dependencies: [ user]
   
   servers:
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/service/bin/casual-service-manager
        memberships: [ base]
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/transaction/bin/casual-transaction-manager
        memberships: [ base]
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/gateway/bin/casual-gateway-manager
        memberships: [ gateway]
)";

               constexpr auto inbound = R"(
domain: 
   name: inbound
   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:6669
)";
               constexpr auto outbound =  R"(
domain: 
   name: outbound
   gateway:
      outbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:6669
)";

               constexpr auto gateway = R"(
domain: 
   name: gateway-domain

   gateway:
      inbound:
         groups:
            -  alias: inbound-1
               note: xxx
               connections: 
                  -  address: 127.0.0.1:6669
                     note: yyy
      outbound:
         groups: 
            -  alias: outbound-1
               connections:
                  -  address: 127.0.0.1:6669
)";
               

               template< typename... C>
               auto load( C&&... contents)
               {
                  return casual::configuration::unittest::load( std::forward< C>( contents)...);
               }

            } // configuration


            template< typename... C>
            auto domain( C&&... configurations)
            {
               return casual::domain::unittest::manager( configuration::servers, std::forward< C>( configurations)...);
            }

            //! default domain
            auto domain()
            {
               return domain( configuration::gateway);
            }

         } // <unnamed>
      } // local



      TEST( gateway_manager, boot_shutdown)
      {
         common::unittest::Trace trace;

         EXPECT_NO_THROW( {
            auto domain = local::domain(); 
         });
      }

      TEST( gateway_manager, configuration_get)
      {
         common::unittest::Trace trace;

         auto domain = local::domain();

         // wait for the 'bounds' to be connected...
         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         auto origin = local::configuration::load( local::configuration::servers, local::configuration::gateway);

         auto model = casual::configuration::model::transform( casual::domain::unittest::configuration::get());

         EXPECT_TRUE( origin.gateway == model.gateway) << CASUAL_NAMED_VALUE( origin.gateway) << "\n " << CASUAL_NAMED_VALUE( model.gateway);

      }

      namespace local
      {
         namespace
         {
            bool has_address( auto& state, std::string_view name, std::string_view address)
            {
               auto is_group_address = [ name, address]( auto& connection)
               { 
                  return connection.group == name && algorithm::compare::any( address, connection.address.local, connection.address.peer);
               };

               return predicate::boolean( algorithm::find_if( state.connections, is_group_address));
            }
            
         } // <unnamed>
      } // local

      TEST( gateway_manager, configuration_post)
      {
         common::unittest::Trace trace;

         auto domain = local::domain( R"(
domain: 
   name: post
   gateway:
      inbound:
         groups:
            -  alias: A
               note: xxx
               connections: 
                  -  address: 127.0.0.1:7010
                     note: yyy
            -  alias: X
               connections: 
                  -  address: 127.0.0.1:7011
                  -  address: 127.0.0.1:7012
      outbound:
         groups: 
            -  alias: B
               order: 2
               connections:
                  -  address: 127.0.0.1:7010
      reverse:
         inbound:
            groups:
               -  alias: RA
                  connections: 
                     -  address: 127.0.0.1:7020
                     -  address: 127.0.0.1:7021
         outbound:
            groups: 
               -  alias: RB
                  order: 1
                  connections:
                     -  address: 127.0.0.1:7020
               -  alias: RC
                  order: 1
                  connections:
                     -  address: 127.0.0.1:7021
)");

         // wait for the 'bounds' to be connected...
         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());


         auto wanted = local::configuration::load( local::configuration::servers, R"(
domain: 
   name: post
   gateway:
      inbound:
         groups:
            -  alias: X
               connections: 
                  -  address: 127.0.0.1:7013
            -  alias: C
               note: yyy
               connections: 
                  -  address: 127.0.0.1:7001
                     note: yyy

      outbound:
         groups: 
            -  alias: B
               order: 2
               connections:
                  -  address: 127.0.0.1:7013
            -  alias: D
               order: 1
               connections:
                  -  address: 127.0.0.1:7001
      reverse:
         inbound:
            groups:
               -  alias: RA
                  connections: 
                     -  address: 127.0.0.1:7031
                     -  address: 127.0.0.1:7032
         outbound:
            groups: 
               -  alias: RB
                  order: 1
                  connections:
                     -  address: 127.0.0.1:7031
               -  alias: RD
                  order: 1
                  connections:
                     -  address: 127.0.0.1:7032
)");

         // make sure the wanted differs (otherwise we're not testing anything...)
         {
            auto gateway = casual::configuration::model::transform( casual::domain::unittest::configuration::get()).gateway;
            ASSERT_TRUE( wanted.gateway != gateway);
         }

         // When adding/removing and stuff, the order is not guaranteed.
         // We sort groups for deterministic compare
         auto sort_groups = []( auto model)
         {
            algorithm::sort( model.gateway.inbound.groups);
            algorithm::sort( model.gateway.outbound.groups);
            return model;
         };

         // normalize order
         wanted = sort_groups( std::move( wanted));
         

         // post the wanted model (with transformed user representation)
         casual::domain::unittest::configuration::post( casual::configuration::model::transform( wanted));
         
         // wait for the 'bounds' to be connected... and some sanity checks to verify that the 
         // configuration has been applied
         {
            auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 4));

            // inbound
            EXPECT_TRUE( local::has_address( state, "X", "127.0.0.1:7013"));
            EXPECT_TRUE( local::has_address( state, "C", "127.0.0.1:7001"));
            
            // outbound
            EXPECT_TRUE( local::has_address( state, "B", "127.0.0.1:7013"));
            EXPECT_TRUE( local::has_address( state, "D", "127.0.0.1:7001"));

            // reverse inbound
            EXPECT_TRUE( local::has_address( state, "RA", "127.0.0.1:7031"));
            EXPECT_TRUE( local::has_address( state, "RA", "127.0.0.1:7032"));

            // reverse outbound
            EXPECT_TRUE( local::has_address( state, "RB", "127.0.0.1:7031"));
            EXPECT_TRUE( local::has_address( state, "RD", "127.0.0.1:7032"));
         }

         auto updated = sort_groups( casual::configuration::model::transform( casual::domain::unittest::configuration::get()));

         EXPECT_TRUE( wanted.gateway == updated.gateway) << CASUAL_NAMED_VALUE( wanted.gateway) << '\n' << CASUAL_NAMED_VALUE( updated.gateway);

      }

      TEST( gateway_manager, configuration_post_remove_listener)
      {
         common::unittest::Trace trace;

         auto domain = local::domain( R"(
domain: 
   name: remove
   gateway:
      inbound:
         groups:
            -  alias: A
               connections: 
                  -  address: 127.0.0.1:7010
                  -  address: 127.0.0.1:7011
      outbound:
         groups: 
            -  alias: B
               connections:
                  -  address: 127.0.0.1:7010
                  -  address: 127.0.0.1:7011

      reverse:
         inbound:
            groups:
               -  alias: RA
                  connections: 
                     -  address: 127.0.0.1:7020
                     -  address: 127.0.0.1:7021
         outbound:
            groups: 
               -  alias: RB
                  order: 1
                  connections:
                     -  address: 127.0.0.1:7020
                     -  address: 127.0.0.1:7021

)");

         // wait for the 'bounds' to be connected...
         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());


         auto wanted = local::configuration::load( local::configuration::servers, R"(
domain: 
   name: remove
   gateway:
      inbound:
         groups:
            -  alias: A
               connections: 
                  -  address: 127.0.0.1:7010
      outbound:
         groups: 
            -  alias: B
               connections:
                  -  address: 127.0.0.1:7010
                  -  address: 127.0.0.1:7011

      reverse:
         inbound:
            groups:
               -  alias: RA
                  connections: 
                     -  address: 127.0.0.1:7020
                     -  address: 127.0.0.1:7021
         outbound:
            groups: 
               -  alias: RB
                  order: 1
                  connections:
                     -  address: 127.0.0.1:7020
         )");

         // post the wanted model (with transformed user representation)
         casual::domain::unittest::configuration::post( casual::configuration::model::transform( wanted));

         // wait for the 'bounds' to be connected... and some sanity checks to verify that the 
         // configuration has been applied
         {
            auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 2));

            // inbound
            EXPECT_TRUE( local::has_address( state, "A", "127.0.0.1:7010"));
            
            // outbound
            EXPECT_TRUE( local::has_address( state, "B", "127.0.0.1:7010"));

            // reverse inbound
            EXPECT_TRUE( local::has_address( state, "RA", "127.0.0.1:7020"));

            // reverse outbound
            EXPECT_TRUE( local::has_address( state, "RB", "127.0.0.1:7020"));
         }

         auto updated = casual::configuration::model::transform( casual::domain::unittest::configuration::get());

         EXPECT_TRUE( wanted.gateway == updated.gateway) << CASUAL_NAMED_VALUE( wanted.gateway) << '\n' << CASUAL_NAMED_VALUE( updated.gateway);

      }

      TEST( gateway_manager, listen_on_127_0_0_1__6666__outbound__127_0_0_1__6666__expect_connection)
      {
         common::unittest::Trace trace;

         auto domain = local::domain(); 

         EXPECT_TRUE( common::communication::instance::fetch::handle( common::communication::instance::identity::gateway::manager.id));

         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         EXPECT_TRUE( state.connections.size() == 2);
      }

      TEST( gateway_manager, outbound_groups_3___expect_order)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: A
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7001
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7001
            -  connections:
                  -  address: 127.0.0.1:7001
            -  connections:
                  -  address: 127.0.0.1:7001

)";

         auto domain = local::domain( configuration);

         EXPECT_TRUE( common::communication::instance::fetch::handle( common::communication::instance::identity::gateway::manager.id));

         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());
         
         auto& groups = state.outbound.groups;

         EXPECT_TRUE( groups.size() == 3);

         auto order_less = []( auto& l, auto& r){ return l.order < r.order;};
         auto order_equal = []( auto& l, auto& r){ return l.order == r.order;};

         auto unique = algorithm::unique( algorithm::sort( groups, order_less), order_equal);

         EXPECT_TRUE( unique.size() == 3);

      }

      namespace local
      {
         namespace
         {
            namespace service
            {
               void echo() 
               {
                  common::message::service::call::callee::Request request;
                  communication::device::blocking::receive( communication::ipc::inbound::device(), request);
                  
                  auto reply = common::message::reverse::type( request);
                  reply.buffer = std::move( request.buffer);

                  // emulate some sort of work..
                  process::sleep( std::chrono::milliseconds{ 1});

                  communication::device::blocking::send( request.process.ipc, reply);

                  casual::service::unittest::send::ack( request);
               };
            } // service
         } // <unnamed>
      } // local
      
      TEST( gateway_manager, remote1_call__expect_service_remote1)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain: 
   name: B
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

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());


         b.activate();

         // we exposes service a
         casual::service::unittest::advertise( { "b"});

         a.activate();

         const auto data = common::unittest::random::binary( 128);

         // Expect us to reach service "b" via outbound -> inbound -> <service remote1>
         // we act as the server
         {
            auto correlation = casual::service::unittest::send::request( "b", data);

            b.activate();

            // echo the call
            local::service::echo();

            a.activate();

            auto reply = common::communication::ipc::receive< common::message::service::call::Reply>( correlation);

            EXPECT_TRUE( reply.buffer.data == data) << CASUAL_NAMED_VALUE( reply);
         }
      }

      TEST( gateway_manager, advertise_b_to_B__call_b_via_A__simulate_A_get_the_same_call_message_again__loop_between_gateways__expect_error_reply)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain:
   name: B
   gateway:
      inbound:
         groups:
            -  alias: inbound
               connections:
                  -  address: 127.0.0.1:7010
)");

         // we expose service b, in domain B
         casual::service::unittest::advertise( { "b"});

         auto a = local::domain( R"(
domain:
   name: A
   gateway:
      outbound:
         groups:
            -  alias: outbound
               connections:
                  -  address: 127.0.0.1:7010
)");

         const auto a_state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         auto outbound_connection_ipc = a_state.connections.at( 0).ipc;

         ASSERT_TRUE( outbound_connection_ipc);

         const auto data = unittest::random::binary( 256);

         const auto correlation = casual::service::unittest::send::request( "b", data);

         auto loop_device = common::unittest::Instance{};

         trace.line( "receive the call and send call to outbound to simulate a _gateway loop_");
         auto request = communication::ipc::receive< common::message::service::call::callee::Request>( correlation);
         EXPECT_TRUE( request.buffer.data == data);

         trace.line( "emulate loop - later we should receive an error reply");
         {
            auto loop_request = request;
            loop_request.process = loop_device.handle();
            communication::device::blocking::send( outbound_connection_ipc, loop_request);
         }
         
         trace.line( "make sure outbound did not _terminate_");
         {
            auto current = unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 1)).outbound.groups.at( 0).process;
            ASSERT_TRUE( a_state.outbound.groups.at( 0).process == current.pid);
         }
         
         trace.line( "receive the error reply");
         {
            auto reply = communication::device::receive< common::message::service::call::Reply>( loop_device.device, correlation);
            EXPECT_TRUE( reply.code.result == decltype( reply.code.result)::system) << CASUAL_NAMED_VALUE( reply.code);
         }

         trace.line( "reply to the request");
         {
            auto reply = common::message::reverse::type( request);
            reply.buffer = std::move( request.buffer);
            communication::device::blocking::send( request.process.ipc, reply);
         }

         trace.line( "receive the real reply");
         {
            auto reply = communication::ipc::receive< common::message::service::call::Reply>( correlation);
            EXPECT_TRUE( reply.code.result == decltype( reply.code.result)::ok);
            EXPECT_TRUE( reply.buffer.data == data);

         }
      }

      TEST( gateway_manager, remote1_call_in_transaction___expect_same_transaction_in_reply)
      {
         common::unittest::Trace trace;

         auto b = local::domain( local::configuration::inbound);
         auto a = local::domain( local::configuration::outbound);

         auto a_state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         b.activate();

         // we exposes service "a"
         casual::service::unittest::advertise( { "b"});

         a.activate();

      
         const auto trid = common::transaction::id::create( common::process::id());

         // Expect us to reach service "b" via outbound -> inbound -> <service b>
         {
            const auto data = common::unittest::random::binary( 128);

            const auto correlation = casual::service::unittest::send::request( "b", data, trid);
            
            b.activate();

            // echo the call
            local::service::echo();

            a.activate();

            auto reply = common::communication::ipc::receive< common::message::service::call::Reply>( correlation);

            EXPECT_TRUE( reply.buffer.data == data);
         }

         // send commit
         {
            common::message::transaction::commit::Request request{ common::process::handle()};
            request.trid = trid;
            communication::device::blocking::send( communication::instance::outbound::transaction::manager::device(), request);
         }

         // get commit reply
         {
            auto reply = common::communication::ipc::receive< common::message::transaction::commit::Reply>();
            EXPECT_TRUE( reply.trid == trid) << CASUAL_NAMED_VALUE( reply.trid) << "\n" << CASUAL_NAMED_VALUE( trid);
         }
      }

      TEST( gateway_manager, domain_a__to_b_c__b_has_service_example_server___call_echo__scale_down_example_in_b_scale_up_example_in_c___expect_outbound_to_unadvertise_for_b__call_to_c)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain:
   name: B
   servers:
      -  alias: example
         path: "${CASUAL_MAKE_SOURCE_ROOT}/middleware/example/server/bin/casual-example-server"
         instances: 1
         memberships: [ user]
   gateway:
      inbound:
         groups:
            -  alias: in-B
               connections: 
                  -  address: 127.0.0.1:7010
)");

         auto c = local::domain( R"(
domain:
   name: C
   servers:
      -  alias: example
         path: "${CASUAL_MAKE_SOURCE_ROOT}/middleware/example/server/bin/casual-example-server"
         instances: 0
         memberships: [ user]
   gateway:
      inbound:
         groups:
            -  alias: in-C
               connections: 
                  -  address: 127.0.0.1:7011
)");

         auto a = local::domain( R"(
domain:
   name: A
   gateway:
      outbound:
         groups:
            -  alias: out-A
               connections: 
                  -  address: 127.0.0.1:7010
                  -  address: 127.0.0.1:7011
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         auto call_echo = []()
         {
            buffer::Payload payload;
            payload.type = "X_OCTET/";
            common::algorithm::copy( binary::span::make( "casual"), std::back_inserter( payload.data));

            return casual::service::call::invoke( "casual/example/echo", payload, {});
         };

         EXPECT_NO_THROW({
            call_echo();
         });

         // scale down example in B, and scale up example in C
         {
            b.activate();
            casual::domain::unittest::scale::alias( "example", 0);

            c.activate();
            casual::domain::unittest::scale::alias( "example", 1);
         }

         // back to main domain A
         a.activate();

         // expect call to b, unadvertise for b, throw with no_entry
         EXPECT_CODE({
            call_echo();
         }, common::code::xatmi::no_entry);

         // casual/example/echo is not known any more, next call should get a discovery and we'll
         // find the service in C
         EXPECT_NO_THROW({
            call_echo();
         });

         EXPECT_NO_THROW({
            call_echo();
         });

      }

      TEST( gateway_manager,  enqueue_dequeue___expect_message)
      {
         common::unittest::Trace trace;

         constexpr auto queue_manager = R"(
domain: 
   servers:
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/queue/bin/casual-queue-manager
        memberships: [ base]
)";
         constexpr auto queue_configuration = R"(
domain:
   queue:
      groups:
         -  name: A
            queuebase: ":memory:"
            queues:
               - name: a
)";

         auto b = local::domain( local::configuration::inbound, queue_manager, queue_configuration);
         auto a = local::domain( local::configuration::outbound, queue_manager);

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         const auto payload = unittest::random::binary( 1000);
         // we store available in microseconds precision
         const auto available = std::chrono::time_point_cast< std::chrono::microseconds>( common::chronology::time_point::clock::now());

         // enqueue
         {
            auto attributes = queue::Attributes{
               .properties = "foo",
               .reply = "b",
               .available = available
            };

            queue::Message message{
               .attributes = attributes,
               .payload = { .type = "json", .data = payload, .header = header::transform( { "bar:bas"})}
            };

            EXPECT_NO_THROW({
               queue::enqueue( "a", message);
            });
         }

         // dequeue
         {
            auto message = queue::dequeue( "a");

            ASSERT_TRUE( message.size() == 1);
            
            EXPECT_TRUE( message.front().payload.data == payload);
            EXPECT_TRUE( message.front().payload.type == "json");
            EXPECT_TRUE( message.front().payload.header.fields.at( "bar").value() == "bas");
            EXPECT_TRUE( message.front().attributes.properties == "foo");
            EXPECT_TRUE( message.front().attributes.reply == "b");
            EXPECT_TRUE( message.front().attributes.available == available);
         }
      }

      TEST( gateway_manager,  enqueue_dequeue___restart_queuemanager_expect_message)
      {
         common::unittest::Trace trace;

         constexpr auto queue_manager = R"(
domain:
   servers:
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/queue/bin/casual-queue-manager
        memberships: [ base]
        restart: true
)";
         constexpr auto queue_configuration = R"(
domain:
   queue:
      groups:
         -  name: A
            queuebase: ":memory:"
            queues:
               - name: a
)";

         auto b = local::domain( local::configuration::inbound, queue_manager, queue_configuration);
         auto a = local::domain( local::configuration::outbound, queue_manager);

         auto qm = common::communication::instance::fetch::handle( common::communication::instance::identity::queue::manager.id);

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         const auto payload = unittest::random::binary( 1000);

         // enqueue
         {
            EXPECT_NO_THROW({
               queue::enqueue( "a", { .payload = { .type = "json", .data = payload}});
            });
         }

         // dequeue
         {
            auto message = queue::dequeue( "a");

            ASSERT_TRUE( message.size() == 1);

            EXPECT_TRUE( message.front().payload.data == payload);
            EXPECT_TRUE( message.front().payload.type == "json");
         }

         // send signal, queue-manager terminates, wait for queue-manager to spawn again (via event::Spawn)
        {
            bool done = false;
            event::listen(
               event::condition::compose(
                  event::condition::prelude( [pid = qm.pid]()
                  {
                     EXPECT_TRUE( signal::send( pid, code::signal::terminate));
                  }),
                  event::condition::done( [&done]()
                  {
                     return done;
                  })
               ),
               [&done]( const common::message::event::process::Spawn& event)
               {
                  log::debug( "event: ", event);
                  done = event.alias == "casual-queue-manager";
               });
         }

         // because of some unknown factor, the queue-manager needs some time to get ready
         // to handle calls. Strange but is a separate issue.
         process::sleep( std::chrono::milliseconds{ 500});

         // enqueue
         {
            EXPECT_NO_THROW({
               queue::enqueue( "a", { .payload = { .type = "json", .data = payload}});
            });
         }

         // dequeue
         {
            auto message = queue::dequeue( "a");

            ASSERT_TRUE( message.size() == 1);

            EXPECT_TRUE( message.front().payload.data == payload);
            EXPECT_TRUE( message.front().payload.type == "json");
         }
      }


      TEST( gateway_manager, domain_A_B__queue_foo__in_both__disable_foo_in_A___expect_enqueue__no_queue__next_enqueue___ok_to_to_domain_B)
      {
         common::unittest::Trace trace;

         constexpr auto queue_manager = R"(
domain:
   servers:
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/queue/bin/casual-queue-manager
        memberships: [ base]
        restart: true
)";

         auto a = local::domain( queue_manager, R"(
domain:
   name: A
   gateway:
      inbound:
         groups:
            -  alias: in-A
               connections: 
                  -  address: 127.0.0.1:7010
   queue:
      groups:
         -  name: QA
            queuebase: ":memory:"
            queues:
               - name: foo
)"); 

         auto b = local::domain( queue_manager, R"(
domain:
   name: B
   gateway:
      inbound:
         groups:
            -  alias: in-B
               connections: 
                  -  address: 127.0.0.1:7011
                     discovery:
                        forward: true
   queue:
      groups:
         -  name: QB
            queuebase: ":memory:"
            queues:
               - name: foo
)");


         auto c = local::domain( queue_manager, R"(
domain:
   name: C
   gateway:
      outbound:
         groups:
            -  alias: out-A
               order: 1
               connections: 
                  -  address: 127.0.0.1:7010
            -  alias: out-B
               order: 2
               connections: 
                  -  address: 127.0.0.1:7011   
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         // we do a discover, to make sure that we get a determistic order of the queues
         // foo in A should be ordered first
         casual::domain::unittest::discover::request( {}, { "foo"});

         // disable foo in A.
         {
            a.activate();

            // remove foo from A
            auto wanted = local::configuration::load( queue_manager, R"(
domain:
   queue:
      groups:
         -  name: QA
            queuebase: ":memory:"
            queues:
               -  name: foo
                  enable:
                     enqueue: false
                     dequeue: false

)"); 
            casual::domain::unittest::configuration::put( casual::configuration::model::transform( wanted));

         }

         // back to c
         c.activate();

         // enqueue to foo, we should get no_queue, because foo in A is disabled for enqueue.
         // foo is unadvertised by out-A in during this enqueue
         EXPECT_CODE( queue::enqueue( "foo", {}), code::queue::no_queue);

         // we should get to out-B, and enqueue should succeed
         EXPECT_NO_THROW( queue::enqueue( "foo", {}));

         // verify that the message is in B
         {
            b.activate();
            EXPECT_TRUE( queue::dequeue( "foo").size() == 1);
         }
      }

      TEST( gateway_manager, kill_outbound__expect_restart)
      {
         common::unittest::Trace trace;

         auto b = local::domain( local::configuration::inbound);
         auto a = local::domain( local::configuration::outbound);

         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         auto& outbound = state.connections.at( 0);

         // send signal, outbound terminates, wait for outbound to spawn again (via event::Spawn)
         {
            bool done = false;
            event::listen( 
               event::condition::compose( 
                  event::condition::prelude( [pid = outbound.process.pid]()
                  {
                     EXPECT_TRUE( signal::send( pid, code::signal::terminate));
                  }),
                  event::condition::done( [&done]()
                  {
                     return done;
                  })
               ),
               [&done]( const common::message::event::process::Spawn& event)
               {
                  log::debug( "event: ", event);
                  // we're done if outbound spawns
                  done = event.alias == "outbound";
               });
         }
      }

      TEST( gateway_manager, connect_10_outbound_connections)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain: 
   name: multi-connections
   gateway:
      outbound:
         groups: 
            -  connections:
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6669
)";

         auto b = local::domain( local::configuration::inbound);
         auto a = local::domain( configuration);

         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 10));

         using Bound = manager::admin::model::connection::Bound;

         auto bound_count = [&state]( Bound bound)
         {
            return algorithm::accumulate( state.connections, platform::size::type{}, [bound]( auto count, auto& connection)
            {
               if( connection.bound == bound)
                  return count + 1;
               return count;
            });
         };

         EXPECT_TRUE( bound_count( Bound::out) == 10) << "count: " << bound_count( Bound::out) << '\n' << CASUAL_NAMED_VALUE( state);

         b.activate();
         state = unittest::state();

         EXPECT_TRUE( bound_count( Bound::in) == 10) << "count: " << bound_count( Bound::in) << '\n' << CASUAL_NAMED_VALUE( state);
      }

      TEST( gateway_manager, connect__10_outbound_groups__one_connection_each)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain: 
   name: A
   gateway:
      outbound:
         groups: 
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
            -  connections:
               - address: 127.0.0.1:6669
)";


         auto b = local::domain( local::configuration::inbound);
         auto a = local::domain( configuration);

         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 10));

         auto count_bound = []( auto bound)
         {
            return [bound]( auto count, auto& connection)
            {
               if( connection.bound == bound)
                  ++count;
               return count;
            };
         };

         using Bound = manager::admin::model::connection::Bound;

         EXPECT_TRUE( algorithm::accumulate( state.connections, platform::size::type{}, count_bound( Bound::out)) == 10);

         b.activate();
         state = unittest::state();

         EXPECT_TRUE( algorithm::accumulate( state.connections, platform::size::type{}, count_bound( Bound::in)) == 10);
      }

      TEST( gateway_manager, kill_inbound__expect_restart)
      {
         common::unittest::Trace trace;

         auto b = local::domain( local::configuration::inbound);
         auto a = local::domain( local::configuration::outbound);

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         b.activate();
         auto state = unittest::state();
         auto& inbound = state.connections.at( 0);


         // send signal, inbound terminates, wait for inbound and outbound to spawn again (via event::Spawn)
         {
            auto done = false;
            event::listen( 
               event::condition::compose( 
                  event::condition::prelude( [pid = inbound.process.pid]()
                  {
                     EXPECT_TRUE( signal::send( pid, code::signal::terminate));
                  }),
                  event::condition::done( [&done]()
                  {
                     return done;
                  })
               ),
               [&done]( const common::message::event::process::Spawn& event)
               {
                  log::debug( "event: ", event);

                  done = event.alias == "inbound";
               });
         }
      }

      TEST( gateway_manager, outbound_to_non_existent_inbound)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain: 
   name: gateway-domain

   gateway:
      outbound:
         groups:
            -  connections:
               -  address: 127.0.0.1:6666
)";


         auto domain = local::domain( configuration);

         auto state = unittest::state();
         ASSERT_TRUE( state.connections.size() == 1);
         auto& outbound = state.connections.at( 0);
         auto process = common::communication::instance::fetch::handle( outbound.process.pid);
         EXPECT_TRUE( communication::instance::ping( process.ipc) == process);

      }



      TEST( gateway_manager, rediscover_to_not_connected_outbounds)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain: 
   name: gateway-domain

   gateway:
      outbound:
         groups: 
            -  connections:
               -  address: 127.0.0.1:6666
               -  address: 127.0.0.1:6667
)";


         auto domain = local::domain( configuration);

         auto state = unittest::fetch::until( []( const auto& state){ return state.connections.size() >= 2;});
         ASSERT_TRUE( state.connections.size() == 2);

         EXPECT_NO_THROW(
            communication::ipc::receive< casual::domain::discovery::rediscovery::Reply>( casual::domain::discovery::rediscovery::request());
         );
      }

      TEST( gateway_manager, rediscover__1_outbound_not_connected)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections:
               -  address: 127.0.0.1:6669
               -  address: 127.0.0.1:6670
)";

         auto b = local::domain( local::configuration::inbound);
         auto a = local::domain( configuration);

         auto state = unittest::fetch::until(  unittest::fetch::predicate::outbound::connected( 1));
         EXPECT_TRUE( state.connections.size() == 2);

         EXPECT_NO_THROW(
            communication::ipc::receive< casual::domain::discovery::rediscovery::Reply>( casual::domain::discovery::rediscovery::request());
         );
      }

      TEST( gateway_manager, async_5_remote1_call__expect_pending_metric)
      {
         common::unittest::Trace trace;

         constexpr auto count = 5;
         
         auto b = local::domain( R"(
domain: 
   name: B
   gateway:
      inbound:
         groups:
            -  connections:
               -  address: 127.0.0.1:6669
)");

         // we exposes service "a"
         casual::service::unittest::advertise( { "a"});

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections:
               -  address: 127.0.0.1:6669
)");

         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         auto outbound = [ &state]() -> strong::ipc::id
         {            
            if( auto found = algorithm::find_if( state.connections, unittest::fetch::predicate::is::outbound()))
               return found->ipc;

            return {};
         }();

         ASSERT_TRUE( outbound);


         // subscribe to metric events
         event::subscribe( common::process::handle(), { common::message::event::service::Calls::type()});

         // Expect us to reach service remote1 via outbound -> inbound -> <service remote1>
         // we act as the server
         {
            const auto data = common::unittest::random::binary( 128);

            
            auto correlations = algorithm::generate_n< count>( [ &data]()
            {
               return casual::service::unittest::send::request( "a", data);
            });

            b.activate();

            algorithm::for_n< count>( []()
            {
               // echo the call
               local::service::echo();
            });

            a.activate();

            for( auto& correlation : correlations)
            {
               auto reply = common::communication::ipc::receive< common::message::service::call::Reply>( correlation);
               EXPECT_TRUE( reply.buffer.data ==  data);
            }
         }

         // consume the metric events (most likely from inbound cache)
         {
            std::vector< common::message::event::service::Metric> metrics;

            while( metrics.size() < count)
            {
               auto filter_metric = []( auto& metric){ return metric.service == "a";};

               auto event = common::communication::ipc::receive< common::message::event::service::Calls>();

               // filter out only metrics for service 'a' (could come metrics for .casual/gateway/state)
               algorithm::container::append( algorithm::filter( event.metrics, filter_metric), metrics);
            }

            auto order_pending = []( auto& lhs, auto& rhs){ return lhs.pending < rhs.pending;};
            algorithm::sort( metrics, order_pending);

            ASSERT_TRUE( metrics.size() == count) << CASUAL_NAMED_VALUE( metrics);
            // all should be 0 pending
            EXPECT_TRUE(( algorithm::all_of( metrics, []( auto& metric){ return metric.pending == common::chronology::duration::zero();})));
         }
      }

      TEST( gateway_manager, async_call_no_reply__expect_no_pending_state)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain: 
   name: B   
   servers:
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
        memberships: [ user]

   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7012
)");

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7012
)");


         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());
         
         ASSERT_TRUE( state.connections.size() == 1);
         auto connection = state.connections.at( 0);

         
         // send call request to a->b connection with no-reply flag
         {
            common::message::service::call::callee::Request request{ common::process::handle()};
            request.service.name = "casual/example/echo";
            request.buffer.type = common::buffer::type::binary;
            request.buffer.data = common::unittest::random::binary( 128);
            request.flags = common::message::service::call::request::Flag::no_reply | common::message::service::call::request::Flag::no_transaction;
            
            communication::device::blocking::send( connection.ipc, request);
         }

         // we expect no pending tasks in the outbound group
         {
            auto state = unittest::state();

            ASSERT_TRUE( state.outbound.groups.size() == 1);
            auto& outbound = state.outbound.groups.at( 0);

            EXPECT_TRUE( outbound.pending.tasks.empty()) << CASUAL_NAMED_VALUE( state);
         }
      }

      TEST( gateway_manager_connect, inbound__native_tcp_connect_disconnect_10_times___expect_still_listening)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain: 
   name: B
   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7010
)");

         // make sure the connection listen.
         auto state = unittest::fetch::until( unittest::fetch::predicate::listeners( 1));

         common::algorithm::for_n< 10>( []()
         {
            auto socket = communication::tcp::connect( communication::tcp::Address{ "127.0.0.1:7010"});
            ASSERT_TRUE( socket);
         });

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7010
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

      }

      TEST( gateway_manager_connect, reverse_outbound__native_tcp_connect_disconnect_10_times___expect_still_listening)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      reverse:
         outbound:
            groups:
               -  connections: 
                     -  address: 127.0.0.1:7010
)");
         // make sure the connection listen.
         unittest::fetch::until( unittest::fetch::predicate::listeners( 1));

         common::algorithm::for_n< 10>( []()
         {
            auto socket = communication::tcp::connect( communication::tcp::Address{ "127.0.0.1:7010"});
            ASSERT_TRUE( socket);
         });

         auto b = local::domain( R"(
domain: 
   name: B
   gateway:
      reverse:
         inbound:
            groups:
               -  connections: 
                     -  address: 127.0.0.1:7010
)");

         a.activate();
         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

      }

      TEST( gateway_manager_connect, native_tcp_listen_to_outbound__accept_and_disconnect_10_times___expect_still_trying_to_connect)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7010
)");

         // 10 bad listeners
         common::algorithm::for_n< 10>( []()
         {
            communication::tcp::Listener listener{ communication::tcp::Address{ "127.0.0.1:7010"}};
            ASSERT_TRUE( listener());
         });

         auto b = local::domain( R"(
domain: 
   name: B
   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7010
)");

         a.activate();
         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

      }

      TEST( gateway_manager_connect, native_tcp_listen_to_reverse_inbound__accept_and_disconnect_10_times___expect_still_trying_to_connect)
      {
         common::unittest::Trace trace;

         auto b = local::domain( R"(
domain: 
   name: B
   gateway:
      reverse:
         inbound:
            groups:
               -  connections: 
                     -  address: 127.0.0.1:7010
)");

         // 10 bad listeners
         common::algorithm::for_n< 10>( []()
         {
            communication::tcp::Listener listener{ communication::tcp::Address{ "127.0.0.1:7010"}};
            ASSERT_TRUE( listener());
         });

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      reverse:
         outbound:
            groups:
               -  connections: 
                     -  address: 127.0.0.1:7010
)");


         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

      }

      namespace local
      {
         namespace
         {
            constexpr auto is_connecting = []( auto count)
            {
               return [count]( auto& state)
               {
                  return algorithm::count_if( state.connections,
                        unittest::fetch::predicate::is::runlevel::connecting()) == count;
               };
            };

            constexpr auto is_failed_listeners = []( auto count)
            {
               return [count]( auto& state)
               {
                  return algorithm::count_if( state.listeners, unittest::fetch::predicate::is::runlevel::failed()) == count;
               };
            };

         } // <unnamed>
      } // local


      TEST( gateway_manager_outbound_connect, outbound_non_existent_address__expect_retry)
      {
         common::unittest::Trace trace;

         constexpr auto outbound = R"(
domain: 
   name: outbound
   gateway:
      outbound:
         groups:
            -  connections: 
                  -  address: non.existent.local:70001
)";

         auto a = local::domain( outbound);

         unittest::fetch::until( local::is_connecting( 1));
      }

      TEST( gateway_manager_outbound_connect, reverse_inbound_non_existent_address__expect_runlevel_connecting)
      {
         common::unittest::Trace trace;

         constexpr auto reverse_inbound = R"(
domain: 
   name: reverse_inbound
   gateway:
      reverse:
         inbound:
            groups:
               -  connections: 
                     -  address: non.existent.local:70001
)";

         auto a = local::domain( reverse_inbound);

         unittest::fetch::until( local::is_connecting( 1));
      }


      TEST( gateway_manager_inbound_listen, non_existent_address__expect_fail)
      {
         common::unittest::Trace trace;

         constexpr auto inbound = R"(
domain: 
   name: inbound
   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: non.existent.local:70001
)";

         auto a = local::domain( inbound);

         unittest::fetch::until( local::is_failed_listeners( 1));
      }

      TEST( gateway_manager_outbound, reverse___non_existent_address__expect_fail)
      {
         common::unittest::Trace trace;

         constexpr auto reverse_outbound = R"(
domain: 
   name: reverse_outbound
   gateway:
      reverse:
         outbound:
            groups:
               -  connections: 
                     -  address: non.existent.local:70001
)";

         auto a = local::domain( reverse_outbound);

         unittest::fetch::until( local::is_failed_listeners( 1));
      }

      TEST( gateway_manager_inbound, address_in_use__expect_fail)
      {
         common::unittest::Trace trace;
         
         constexpr auto inbound = R"(
domain: 
   name: inbound
   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7010
                  -  address: 127.0.0.1:7010
)";

         auto a = local::domain( inbound);

         unittest::fetch::until( local::is_failed_listeners( 1));
      }

      TEST( gateway_manager, A_B__pending_call_A_to_B__shutdown_B__send_implicit_update_to_A_outbound__expect_direct_reply__not_over_to_inbound)
      {
         common::unittest::Trace trace;
         
         auto b = local::domain( R"(
domain:
   name: B
   gateway:
      inbound:
         groups:
            -  alias: in-b
               connections:
                  -  address: 127.0.0.1:7010
)");
         
         // this unittest advertise service b and x
         casual::service::unittest::advertise( { "b"});
         casual::service::unittest::advertise( { "x"});

         auto a = local::domain( R"(
domain:
   name: A
   gateway:
      outbound:
         groups:
            -  alias: out-a
               connections:
                  -  address: 127.0.0.1:7010
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());
      
         const auto payload = common::unittest::random::binary( 128);

         
         // the service call request will wait until the `b` is available.
         const auto correlation = casual::service::unittest::send::wait::request( "b", payload);

         b.activate();

         // make sure we receive the service call request, to guarantee that the call is in flight
         const auto b_request = communication::ipc::receive< common::message::service::call::callee::Request>( correlation);


         const auto inbound = unittest::inbound::group( unittest::state(), "in-b").value();

         // now we've got a in-flight call to b. We emulate a shutdown in B by sending
         // shutdown directly to inbound
         {
            common::message::shutdown::Request shutdown{ common::process::handle()};
            common::communication::device::blocking::send( inbound.process.ipc, shutdown);
         }

         a.activate();

         // Wait/verify that the outbound has received the disconnect message
         {
            auto disconnecting_mode = []( auto& state)
            {
               return state.connections.at( 0).runlevel == decltype( state.connections.at( 0).runlevel)::disconnecting;
            };

            unittest::fetch::until( disconnecting_mode);
         }

         // lookup for 'x' should be absent
         {
            auto reply = casual::service::unittest::lookup( "x");
            EXPECT_TRUE( reply.absent());
         }
         
         b.activate();

         // send the reply from B to A
         {
            auto reply = common::message::reverse::type( b_request);
            reply.buffer = b_request.buffer;
            communication::device::blocking::send( b_request.process.ipc, reply);
         }

    
         // for good measure, receive the reply
         {
            a.activate();
            EXPECT_TRUE( payload == casual::service::unittest::receive( correlation));
         }

      }

      TEST( gateway_manager_outbound, transaction_resource_error_reply_on_remote_connection_lost___expect_TX_FAIL)
      {
         common::unittest::Trace trace;

         // Sink child signals
         signal::callback::registration< code::signal::child>( [](){});

         auto b = local::domain( R"(
domain: 
   name: B
   groups:
      -  name: user
         dependencies: [ base]
   
   servers:
      - path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
        memberships: [ user]

   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7012
)");

         // get a handle for b:s inbound
         auto inbound = unittest::fetch::until( unittest::fetch::predicate::listeners( 1)).inbound.groups.at( 0).process;
         ASSERT_TRUE( inbound);

         auto a = local::domain( R"(
domain: 
   name: A
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7012
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 1));
         
         // call service in B in transaction
         {
            using namespace std::literals;

            EXPECT_EQ( casual::transaction::context().begin(), code::tx::ok);

            buffer::Payload payload;
            payload.type = "X_OCTET/";
            common::algorithm::copy( binary::span::make( "casual"sv), std::back_inserter( payload.data));

            auto result = casual::service::call::invoke( "casual/example/domain/echo/B", payload, {});

            EXPECT_TRUE( result.buffer.data == payload.data);

         }

         // We shutdown b "hard"
         signal::send( inbound.pid, code::signal::terminate);

         // We expect hazard.
         EXPECT_EQ( casual::transaction::context().commit(), code::tx::fail);
      }

      // TODO the pending call hack has been removed and need to be replaced with some sort of _pending timeout_
      TEST( gateway_manager_inbound, DISABLED_A_B_kill_A_rollback_during_pending_call__expect_TPESVCERR_no_pending)
      {
         common::unittest::Trace trace;

         constexpr std::string_view system = R"(
system:
   resources:
      -  key: rm-mockup
         server: "${CASUAL_MAKE_BUILD_ROOT}/middleware/transaction/bin/rm-proxy-casual-mockup"
         xa_struct_name: casual_mockup_xa_switch_static
         libraries:
            -  casual-mockup-rm
)";

         auto b = local::domain( system, R"(
domain:
   name: B
   transaction:
      resources:
         -  name: example-resource-server
            key: rm-mockup
            instances: 1
   servers:
   -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-resource-server
      arguments: [ --nested-calls, x ]
      memberships: [ user]
   gateway:
      inbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7001
)");


         // we advertise service a
         casual::service::unittest::advertise( { "x"});

         auto a = local::domain( system, R"(
domain:
   name: A
   transaction:
      resources:
         -  name: example-resource-server
            key: rm-mockup
            instances: 1
   servers:
      -  alias: a-forward
         path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-resource-server
         arguments: [ --nested-calls, casual/example/resource/nested/calls/B, casual/example/resource/nested/calls/B]
         memberships: [ user]
   gateway:
      outbound:
         groups:
            -  connections: 
                  -  address: 127.0.0.1:7001
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         auto call_service = []( auto service)
         {
            buffer::Payload payload;
            payload.type = "X_OCTET/";
            payload.data = common::unittest::random::binary( 512);

            return casual::service::send::invoke( service, payload, {});
         };

         [[maybe_unused]] auto send_reply = []( auto& request)
         {
            auto reply = common::message::reverse::type( request);
            reply.code.result = decltype( reply.code.result)::ok;
            reply.buffer = request.buffer;

            EXPECT_TRUE( request.service.name == "x");

            // ack to SM
            casual::service::unittest::send::ack( request);
            common::communication::device::blocking::send( request.process.ipc, reply);
         };

         auto receive_reply = []()
         {
            auto reply = common::communication::ipc::receive< common::message::service::call::Reply>();
            return reply.code.result;
         };

         // get the pid of the A-forward
         auto a_forward = casual::domain::unittest::server( casual::domain::unittest::state(), "a-forward");
         EXPECT_TRUE( a_forward);

         // The following is the flow:
         // * call nested/calls/B via nested/calls/A  (two calls to nested/calls/B)
         // * first on will be in progress, since we will not reply ( from x)
         // * second will be pending in B inbound
         // * kill a-forward -> TPESVCERR 
         // * TM issue rollback
         // * B inbound just replies TPETIME (to the died process) and clean up
         // * We reply from x to nested/calls/B -> B inbound, ack to B SM
         // * B get a lookup::Reply from B SM -> inbound does not have any pending any more (replied during rollback) -> lookup::discard to B SM.
         // * We just call domain/echo/B to ensure that example-server instance in B is not reserved (lookup discard)

         call_service( "casual/example/resource/nested/calls/A");

         // receive the first request
         auto request = common::communication::ipc::receive< common::message::service::call::callee::Request>();

         // kill the one who has started the transaction
         common::signal::send( a_forward.pid, common::code::signal::kill);

         // we should get a service-error from our call to casual/example/resource/nested/calls/A
         EXPECT_EQ( receive_reply(), common::code::xatmi::service_error);
         
         // switch to B
         b.activate();
         // reply to the only call that got through, the other one was pending and inbound replied to A 
         // when the rollback from A's TM arrived (the call was pending)
         send_reply( request);

         // call casual/example/resource/domain/echo//B to make sure instance reservation was released
         {
            a.activate();

            call_service( "casual/example/resource/domain/echo/B");
            EXPECT_EQ( receive_reply(), common::code::xatmi::ok);
         }
      }

      TEST( gateway_manager, A_B_nested__expect_execution_id_span_to_be_propagated)
      {
         common::unittest::Trace trace;

         
         auto b = local::domain( R"(
system:
   resources:
      -  key: rm-mockup
         server: "${CASUAL_MAKE_BUILD_ROOT}/middleware/transaction/bin/rm-proxy-casual-mockup"
         xa_struct_name: casual_mockup_xa_switch_static
         libraries:
            -  casual-mockup-rm
domain:
   name: B
   transaction:
      resources:
         -  name: example-resource-server
            key: rm-mockup
            instances: 1
   servers:
      -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-resource-server
         arguments: [ --nested-calls, x]
         memberships: [ user]
   gateway:
      inbound:
         groups:
            -  alias: in-b
               connections:
                  -  address: 127.0.0.1:7010
)");
         

         casual::service::unittest::advertise( { "x"});
         
                  

         auto a = local::domain( R"(
domain:
   name: A
   gateway:
      outbound:
         groups:
            -  alias: out-a
               connections:
                  -  address: 127.0.0.1:7010
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         {
            buffer::Payload payload;
            payload.type = "X_OCTET/";
            payload.data = common::unittest::random::binary( 512);
            casual::service::send::invoke( "casual/example/resource/nested/calls/B", payload, {});
         }

         {
            auto request = communication::ipc::receive< common::message::service::call::callee::Request>();
            communication::device::blocking::send( request.process.ipc, common::message::reverse::type( request));
            {
               b.activate();
               casual::service::unittest::send::ack( request);
               a.activate();
            }


            EXPECT_TRUE( request.parent.service == "casual/example/resource/nested/calls/B");
            EXPECT_TRUE( request.parent.span) << CASUAL_NAMED_VALUE( request);
            EXPECT_TRUE( request.parent.span != common::execution::context::get().span);

         }
      }

      TEST( gateway_manager, A_B__forward_to_b__expect_metrics_with_correct_span_from_outbound)
      {
         common::unittest::Trace trace;

         
         auto b = local::domain( R"(
domain:
   name: B
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         // we advertise service b
         casual::service::unittest::advertise( { "b"});
  
            
         auto a = local::domain( R"(
domain:
   name: A
   servers:
      -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
         arguments: [ --forward, b]
         memberships: [ user]
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
   )");

         // subscribe to metric event
         common::event::subscribe( common::process::handle(), { common::message::event::service::Calls::type()});

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         const auto payload = unittest::random::binary( 1024);  
         auto correlation = casual::service::unittest::send::request( "casual/example/forward", payload);
         
         // receive the call to b. It won't have the same correlation, since "forward" does its own tpcall
         const auto b_request = common::communication::ipc::receive< common::message::service::call::callee::Request>();

         {
            EXPECT_TRUE( b_request.service.name == "b");
            EXPECT_TRUE( b_request.parent.service == "casual/example/forward");
            EXPECT_TRUE( b_request.parent.span) << CASUAL_NAMED_VALUE( b_request);

            // reply to the call
            auto reply = common::message::reverse::type( b_request);
            reply.code.result = decltype( reply.code.result)::ok;
            reply.buffer = b_request.buffer;
            communication::device::blocking::send( b_request.process.ipc, reply);

            // we don't ack the request. It doesn't matter.
         }

         // receive the reply to the call to forward
         {
            const auto reply = common::communication::ipc::receive< common::message::service::call::Reply>( correlation);
            EXPECT_TRUE( reply.buffer.data == payload);
         }


         // consume the metric events
         {
            std::vector< common::message::event::service::Metric> metrics;

            common::unittest::eventually::succeed( [ &metrics]()
            {
               if( auto event = common::communication::ipc::non::blocking::receive< common::message::event::service::Calls>())
                  algorithm::container::append( event->metrics, metrics);

               return algorithm::find( metrics, "casual/example/forward") && algorithm::find( metrics, "b");
            });

            auto forward = algorithm::find( metrics, "casual/example/forward");
            auto outbound = algorithm::find( metrics, "b");

            EXPECT_TRUE( forward->span != strong::execution::span::id{});
            // no parent span yet
            EXPECT_TRUE( forward->parent.span == strong::execution::span::id{}) << CASUAL_NAMED_VALUE( *forward);
            EXPECT_TRUE( outbound->span != strong::execution::span::id{});
            EXPECT_TRUE( outbound->parent.span != strong::execution::span::id{});
            // outbound should have parent span from forward
            EXPECT_TRUE( outbound->parent.span == forward->span) << CASUAL_NAMED_VALUE( *outbound);

            // the span from outbound should be the same as the one we got in b_request
            EXPECT_TRUE( outbound->span == b_request.parent.span) << CASUAL_NAMED_VALUE( *outbound);
         }
      }

      TEST( gateway_manager_inbound, advertise_b_in_B__5ms_timeout__call_b_from_A__twice__expect__timeout_for_both_calls)
      {
         common::unittest::Trace trace;
         
         auto b = local::domain( R"(
domain:
   name: B
   services:
      -  name: b
         execution:
            timeout:
               duration: 5ms

   gateway:
      inbound:
         groups:
            -  alias: in-b
               connections:
                  -  address: 127.0.0.1:7010
)");
         
         casual::service::unittest::advertise( { "b"});

         auto a = local::domain( R"(
domain:
   name: A
   gateway:
      outbound:
         groups:
            -  alias: out-a
               connections:
                  -  address: 127.0.0.1:7010
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

         const auto payload = unittest::random::binary( 1024);
         
         auto correlation_1 = casual::service::unittest::send::request( "b", payload);
         auto correlation_2 = casual::service::unittest::send::request( "b", payload);

         // the first call will arrive
         auto first_request = communication::ipc::receive< common::message::service::call::callee::Request>( correlation_1);

         // first one get's a 'in-flight-timeout'
         EXPECT_TRUE( communication::ipc::receive< common::message::service::call::Reply>( correlation_1).code.result == code::xatmi::timeout);
         // second gets a 'pending timeout' in inbound B from B service-manager
         EXPECT_TRUE( communication::ipc::receive< common::message::service::call::Reply>( correlation_2).code.result == code::xatmi::timeout);

         // send ack for the first request
         b.activate();
         casual::service::unittest::send::ack( first_request);
         a.activate();
         

         // make sure that we can call the service a -> it has been unreserved
         // This assumes that we're running the unittest on a machine that can
         // do a _remote call_ within 5ms (which is extremely long time).
         {
            auto correlation = casual::service::unittest::send::request( "b", payload);
            {
               b.activate();
               auto request = communication::ipc::receive< common::message::service::call::callee::Request>( correlation);
               auto reply = common::message::reverse::type( request);
               reply.buffer = std::move( request.buffer);
               communication::device::blocking::send( request.process.ipc, reply);
               casual::service::unittest::send::ack( request);
               a.activate();
            }
            auto reply = communication::ipc::receive< common::message::service::call::Reply>( correlation);
            EXPECT_TRUE( reply.buffer.data == payload);
            EXPECT_TRUE( reply.code.result == decltype( reply.code.result)::ok);
         }
      }

      TEST( gateway_manager_outbound, enable_disabled_connection__expect_connected)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain:
   name: a

   gateway:
      inbound:
         groups:
            -  alias: in
               connections:
                  -  address: 127.0.0.1:7600
)");

         auto b = local::domain( R"(
domain:
   name: b
   groups:
      -  name: some_group
         enabled: false

   gateway:
      outbound:
         groups:
            -  alias: out
               connections:
                  -  address: 127.0.0.1:7600
                     memberships: [ some_group]
)");

         {
            auto state = unittest::state();

            auto disabled_count = algorithm::count_if( state.connections, unittest::fetch::predicate::is::runlevel::disabled());
            EXPECT_TRUE( disabled_count == 1) << "wanted: 1, actual: " << disabled_count;
         }

         auto wanted = local::configuration::load( R"(
domain:
   groups:
      -  name: some_group
         enabled: true
)");
         casual::domain::unittest::configuration::put( casual::configuration::model::transform( wanted));

         {
            auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected());

            auto connected_count = algorithm::count_if( state.connections, unittest::fetch::predicate::is::runlevel::connected());
            EXPECT_TRUE( connected_count == 1) << "wanted: 1, actual: " << connected_count;
         }
      }

      TEST( gateway_manager_inbound, enable_disabled_connection__expect_connected)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain:
   name: a

   gateway:
      outbound:
         groups:
            -  alias: out
               connections:
                  -  address: 127.0.0.1:7600
)");

         auto b = local::domain( R"(
domain:
   name: b
   groups:
      -  name: some_group
         enabled: false

   gateway:
      inbound:
         groups:
            -  alias: in
               connections:
                  -  address: 127.0.0.1:7600
                     memberships: [ some_group]
)");

         {
            auto state = unittest::state();

            auto disabled_count = algorithm::count_if( state.listeners, unittest::fetch::predicate::is::runlevel::disabled());
            EXPECT_TRUE( disabled_count == 1) << "wanted: 1, actual: " << disabled_count;
         }

         auto wanted = local::configuration::load( R"(
domain:
   groups:
      -  name: some_group
         enabled: true
)");
         casual::domain::unittest::configuration::put( casual::configuration::model::transform( wanted));

         auto state = unittest::fetch::until( unittest::fetch::predicate::inbound::connected( 1));

         auto connected_count = algorithm::count_if( state.connections, unittest::fetch::predicate::is::runlevel::connected());
         EXPECT_TRUE( connected_count == 1) << "wanted: 1, actual: " << connected_count;
      }

      TEST( gateway_manager_outbound, disable_enabled_connection__expect_disconnected)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain:
   name: a

   gateway:
      inbound:
         groups:
            -  alias: in
               connections:
                  -  address: 127.0.0.1:7600
)");

         auto b = local::domain( R"(
domain:
   name: b
   groups:
      -  name: some_group
         enabled: true

   gateway:
      outbound:
         groups:
            -  alias: out
               connections:
                  -  address: 127.0.0.1:7600
                     memberships: [ some_group]
)");

         unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 1));

         auto wanted = local::configuration::load( R"(
domain:
   groups:
      -  name: some_group
         enabled: false
)");
         casual::domain::unittest::configuration::put( casual::configuration::model::transform( wanted));

         auto state = unittest::fetch::until( unittest::fetch::predicate::outbound::connected( 0));

         auto disabled_count = algorithm::count_if( state.connections, unittest::fetch::predicate::is::runlevel::disabled());
         EXPECT_TRUE( disabled_count == 1) << "wanted: 1, actual: " << disabled_count;
      }

      TEST( gateway_manager_inbound, disable_enabled_connection__expect_disconnected)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain:
   name: a

   gateway:
      outbound:
         groups:
            -  alias: out
               connections:
                  -  address: 127.0.0.1:7600
)");

         auto b = local::domain( R"(
domain:
   name: b
   groups:
      -  name: some_group
         enabled: true

   gateway:
      inbound:
         groups:
            -  alias: in
               connections:
                  -  address: 127.0.0.1:7600
                     memberships: [ some_group]
)");

         unittest::fetch::until( unittest::fetch::predicate::inbound::connected( 1));

         auto wanted = local::configuration::load( R"(
domain:
   groups:
      -  name: some_group
         enabled: false
)");
         casual::domain::unittest::configuration::put( casual::configuration::model::transform( wanted));

         auto state = unittest::fetch::until( unittest::fetch::predicate::inbound::connected( 0));

         auto disabled_count = algorithm::count_if( state.listeners, unittest::fetch::predicate::is::runlevel::disabled());
         EXPECT_TRUE( disabled_count == 1) << "wanted: 1, actual: " << disabled_count;
      }

   } // gateway

} // casual
