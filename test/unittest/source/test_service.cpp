//!
//! Copyright (c) 2021, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!

#define CASUAL_NO_XATMI_UNDEFINE

#include "common/unittest.h"

#include "domain/unittest/manager.h"
#include "domain/unittest/utility.h"
#include "domain/unittest/configuration.h"

#include "service/unittest/utility.h"

#include "gateway/unittest/utility.h"

#include "common/communication/instance.h"
#include "common/message/event.h"
#include "common/event/listen.h"
#include "common/communication/ipc/send.h"

#include "service/lookup.h"
#include "service/call/context.h"

#include "configuration/unittest/utility.h"
#include "configuration/model/transform.h"

#include "transaction/unittest/utility.h"

#include "casual/xatmi.h"

#include <chrono>

namespace casual
{
   using namespace common;

   namespace test::domain::service
   {
      namespace local
      {
         namespace
         {


            namespace configuration
            {
               constexpr auto base =  R"(
domain: 
   groups: 
      -  name: base
      -  name: user
         dependencies: [ base]
      -  name: gateway
         dependencies: [ user]
   
   servers:
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/service/bin/casual-service-manager"
         memberships: [ base]
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/transaction/bin/casual-transaction-manager"
         memberships: [ base]
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/gateway/bin/casual-gateway-manager"
         memberships: [ gateway]
)";
            } // configuration


            template< typename... C>
            auto domain( C&&... configurations)
            {
               return casual::domain::unittest::manager( configuration::base, std::forward< C>( configurations)...);
            }

            namespace is
            {
               auto service( std::string_view name)
               {
                  return [name]( auto& service)
                  {
                     return service.name == name;
                  };
               }
                        
            } // is

            struct Instance
            {
               common::communication::ipc::inbound::Device device;

               auto process() const { return common::process::Handle( common::process::id(), device.connector().handle().ipc());}
            };

            namespace emulate
            {
               auto exit( common::strong::process::id pid)
               {
                  common::message::event::process::Exit event;
                  event.state.pid = pid;
                  event.state.reason = common::process::lifetime::exit::Reason::exited;
                  common::communication::device::blocking::send( communication::instance::outbound::service::manager::device(), event);
               }
            } // emulate
               

         } // <unnamed>
      } // local

      TEST( test_service, two_server_alias__service_restriction)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain: 
   name: A
   servers:         
      -  alias: A
         path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server"
         memberships: [ user]
         restrictions:
            -  casual/example/echo

      -  alias: B
         path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server"
         memberships: [ user]
         restrictions:
            -  casual/example/sink

)");

         auto state = casual::service::unittest::state();

         // check that we excluded services that doesn't match the restrictions
         EXPECT_TRUE( ! algorithm::find_if( state.services, local::is::service( "casual/example/uppercase")));


         {
            auto service = algorithm::find_if( state.services, local::is::service( "casual/example/echo"));
            ASSERT_TRUE( service);
            EXPECT_TRUE( service->instances.sequential.size() == 1) << CASUAL_NAMED_VALUE( service->instances.sequential);
            EXPECT_TRUE( service->instances.concurrent.empty());
         }

         {
            auto service = algorithm::find_if( state.services, local::is::service( "casual/example/sink"));
            ASSERT_TRUE( service);
            EXPECT_TRUE( service->instances.sequential.size() == 1) << CASUAL_NAMED_VALUE( service->instances.sequential);
            EXPECT_TRUE( service->instances.concurrent.empty());
         }
      }

      TEST( test_service, service_restriction_regex)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain: 
   name: A
   servers:         
      -  alias: A
         path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server"
         memberships: [ user]
         restrictions:
            -  ".*/echo$"
            -  ".*/sink$"

)");

         auto state = casual::service::unittest::state();

         // check that we excluded services that doesn't match the restrictions
         EXPECT_TRUE( ! algorithm::find_if( state.services, local::is::service( "casual/example/uppercase")));


         {
            auto service = algorithm::find_if( state.services, local::is::service( "casual/example/echo"));
            ASSERT_TRUE( service);
            EXPECT_TRUE( service->instances.sequential.size() == 1) << CASUAL_NAMED_VALUE( service->instances.sequential);
            EXPECT_TRUE( service->instances.concurrent.empty());
         }

         {
            auto service = algorithm::find_if( state.services, local::is::service( "casual/example/sink"));
            ASSERT_TRUE( service);
            EXPECT_TRUE( service->instances.sequential.size() == 1) << CASUAL_NAMED_VALUE( service->instances.sequential);
            EXPECT_TRUE( service->instances.concurrent.empty());
         }
      }

      namespace local
      {
         namespace
         {
            auto lookup = []( auto service, auto context)
            {
               auto& manager = communication::instance::outbound::service::manager::device();
               casual::message::service::lookup::Request request( process::handle());
               request.context = context;
               request.requested = service;

               auto reply = communication::ipc::call( manager, request);

               // discard the lookup
               {
                  common::message::service::lookup::discard::Request message{ process::handle()};
                  message.correlation = reply.correlation;
                  message.reply = false;
                  communication::device::blocking::send( manager, message);
               }

               return reply;
            };
            
         } // <unnamed>
      } // local

      TEST( test_service, lookup_restriction_depending_on_where_the_lookup_comes_from)
      {
         common::unittest::Trace trace;


         auto b = casual::domain::unittest::manager( local::configuration::base, R"(
domain: 
   name: B
   servers:         
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server"
         memberships: [ user]
   services:
      -  name: casual/example/echo
         routes: [ b]
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");

         auto a = casual::domain::unittest::manager( local::configuration::base, R"(
domain: 
   name: A
   servers:         
      -  path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server"
         memberships: [ user]
   services:
      -  name: casual/example/echo
         routes: [ a]
   gateway:
      outbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
)");
         auto state = gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected( 1));

         // internal
         {
            casual::message::service::lookup::request::Context context;
            context.requester = decltype( context.requester)::internal;
            auto reply = local::lookup( "b", context);
            EXPECT_TRUE( reply.state == decltype( reply.state)::idle);
         }

         // external
         {
            casual::message::service::lookup::request::Context context;
            context.requester = decltype( context.requester)::external;
            // remote service - absent
            auto reply = local::lookup( "b", context);
            EXPECT_TRUE( reply.state == decltype( reply.state)::absent);
            // local service
            reply = local::lookup( "a", context);
            EXPECT_TRUE( reply.state == decltype( reply.state)::idle);
         }

         // external with discover forward
         {
            casual::message::service::lookup::request::Context context;
            context.requester = decltype( context.requester)::external_discovery;

            {
               // local service
               auto reply = local::lookup( "a", context);
               EXPECT_TRUE( reply.state == decltype( reply.state)::idle);
            }
            {
               // remote service - idle (found)
               auto reply = local::lookup( "b", context);
               EXPECT_TRUE( reply.state == decltype( reply.state)::idle);
            }
         }

      }

      TEST( test_service, service_call_to_route__expect_metric_to_use_route_name)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain:
   servers:
      -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
         memberships: [ user]

   services:
      -  name: casual/example/echo
         routes: [ a, b]
)");

         // Subscribe to the metric event
         common::message::event::service::Calls event;
         common::event::subscribe( common::process::handle(), { event.type()});

         // Call service to generate metric
         {
            auto buffer = tpalloc( X_OCTET, nullptr, 128);
            auto len = tptypes( buffer, nullptr, nullptr);
            tpcall( "b", buffer, len, &buffer, &len, 0);
            EXPECT_TRUE( tperrno == 0) << "tperrno: " << tperrnostring( tperrno);
         }

         // Wait for event to be delivered
         {
            common::communication::device::blocking::receive(
               common::communication::ipc::inbound::device(),
               event);

            ASSERT_TRUE( event.metrics.size() == 1);
            auto& metric = event.metrics.at( 0);
            ASSERT_TRUE( metric.service == "b") << "received: " << metric.service;
         }
      }

      TEST( test_service, nested_service_call__expect_metric_to_contain_parent)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain:
   servers:
      -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
         memberships: [ user]

   services:
      -  name: casual/example/echo
)");

         // Set the name of the current service
         const std::string calling_service{ "caller"};
         execution::context::service::set( calling_service);

         // Subscribe to the metric event
         common::message::event::service::Calls event;
         common::event::subscribe( common::process::handle(), { event.type()});

         // Call service to generate metric
         {
            auto buffer = tpalloc( X_OCTET, nullptr, 128);
            auto len = tptypes( buffer, nullptr, nullptr);
            tpcall( "casual/example/echo", buffer, len, &buffer, &len, 0);
            EXPECT_TRUE( tperrno == 0) << "tperrno: " << tperrnostring( tperrno);
         }

         // Wait for event to be delivered
         {
            common::communication::device::blocking::receive(
               common::communication::ipc::inbound::device(),
               event);

            ASSERT_TRUE( event.metrics.size() == 1);
            auto& metric = event.metrics.at( 0);
            ASSERT_TRUE( metric.parent.service == calling_service) << CASUAL_NAMED_VALUE( metric.parent);
         }
      }

      TEST( test_service, service_call_to_atomic_service__expect_trid)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain:
   servers:
      -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
         memberships: [ user]
         restrictions:
            - casual/example/atomic/echo
)");

         // Subscribe to the metric event
         common::message::event::service::Calls event;
         common::event::subscribe( common::process::handle(), { event.type()});

         // Call service to generate metric
         {
            auto buffer = tpalloc( X_OCTET, nullptr, 128);
            auto len = tptypes( buffer, nullptr, nullptr);
            tpcall( "casual/example/atomic/echo", buffer, len, &buffer, &len, 0);
            EXPECT_TRUE( tperrno == 0) << "tperrno: " << tperrnostring( tperrno);
         }

         // Wait for event to be delivered
         {
            common::communication::device::blocking::receive(
               common::communication::ipc::inbound::device(),
               event);

            ASSERT_TRUE( event.metrics.size() == 1);
            auto& metric = event.metrics.at( 0);
            ASSERT_TRUE( metric.service == "casual/example/atomic/echo") << "received: " << metric.service;
            ASSERT_TRUE( metric.trid);
         }
      }

      TEST( test_service, multiplex_call_to_service__kill_server__expect_multiplex_detect_ipc_device_is_gone)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain:
   servers:
      -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
         memberships: [ user]
         instances: 1
         restrictions:
            - casual/example/echo
)");

         // lookup / reserve the instance
         auto lookup = casual::service::lookup::reply( casual::service::Lookup{ "casual/example/echo", {}});

         common::unittest::Instance instance;

         communication::select::Directive directive;
         communication::ipc::send::Coordinator coordinator{ directive};

         long error_count = 0;


         // we send as many request we can until the send::coordinator fails to send, due to 
         // example server can't send the replies (our inbound gets "full").
         // we want the send::Coordinator to create a socket to the example server ipc device
         {

            message::service::call::callee::Request request{ instance.handle()};
            request.buffer.type = buffer::type::binary;
            request.buffer.data = unittest::random::binary( 64);
            request.service = lookup.service;

            auto error_callback = [ &error_count]( auto& ipc, auto& complete){ ++error_count;};

            // this will render unexpected unreserves for casual/example/echo to SM -> error logs
            // We'll just ignore this, to keep the unittest less complex.
            while( coordinator.empty())
               coordinator.send( lookup.process.ipc, request, error_callback);
         }

         // Ok, now we've got send::Coordinator to be "bound"  to example-server inbound
         // ipc device.
         // If we kill example-server, send::Coordinator should detect that the ipc-device is
         // logically removed (even if the socket keeps it alive due to fd reference counting and such)
         {
            common::message::event::process::Exit event;
            auto guard = common::event::scope::subscribe( common::process::handle(), { event.type()});

            signal::send( lookup.process.pid, code::signal::kill);

            // wait until DM knows about it, and has removed the ipc device
            while( event.state.pid != lookup.process.pid)
            {
               common::communication::device::blocking::receive(
                  common::communication::ipc::inbound::device(),
                  event);
            }

            // try to send all "cached" messages -> invoke error-callback
            while( ! coordinator.empty())
               coordinator.send();

            EXPECT_TRUE( error_count > 0);
         }



      }

      TEST( test_service, service_casual_example_sleep_execution_timeout_duration_100ms__call_service__prepare_shutdown____expect__assassination_event)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   servers:
      -  path: ${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server
         memberships: [ user]
         instances: 1
         arguments:
            - --sleep
            - 30s
   services:
      -  name: "casual/example/sleep"
         execution:
            timeout:
               duration: "100ms"
               contract: "kill"
)";

         auto domain = casual::domain::unittest::manager( local::configuration::base, configuration);

         auto state = casual::domain::unittest::state();
         auto example_server_handle = casual::domain::unittest::server( state, "casual-example-server");
         ASSERT_TRUE( example_server_handle);

         // setup subscription to verify event
         common::event::subscribe( common::process::handle(), { common::message::event::process::Assassination::type()});

         int descriptor{};
         {
            // Call casual/example/sleep service
            auto buffer = tpalloc( X_OCTET, nullptr, 128);
            auto len = tptypes( buffer, nullptr, nullptr);
            descriptor = tpacall( "casual/example/sleep", buffer, len, 0);
            tpfree( buffer);
         }

         {
            // simulate shutdown of example-server
            common::message::domain::process::prepare::shutdown::Request request;
            request.process = common::process::handle();
            request.processes.push_back( example_server_handle);

            common::communication::ipc::call( common::communication::instance::outbound::service::manager::device(), request);
         }

         {
            // check reply from service, expect error due to timeout and shutdown
            auto buffer = tpalloc( X_OCTET, nullptr, 128);
            auto len = tptypes( buffer, nullptr, nullptr);
            auto result = tpgetrply( &descriptor, &buffer, &len, 0);
            EXPECT_EQ( result, -1);
            EXPECT_EQ( tperrno, TPETIME);
            tpfree( buffer);
         }

         {
            // check if assassinate is triggered
            common::message::event::process::Assassination event;
            EXPECT_TRUE( common::communication::device::blocking::receive(
               common::communication::ipc::inbound::device(),
               event));

            EXPECT_EQ( event.target, example_server_handle);
            EXPECT_EQ( event.contract, decltype( event.contract)::kill);
         }
      }

      TEST( test_service, runtime_configuration_update)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   services:
      -  name: "some_service"
         execution:
            timeout:
               duration: "100s"
               contract: "linger"
)";

         auto domain = casual::domain::unittest::manager( local::configuration::base, configuration);

         auto update = casual::configuration::unittest::load( local::configuration::base, R"(
domain:
   services:
      -  name: "some_service"
         execution:
            timeout:
               duration: "42s"
               contract: "kill"
)");
         casual::domain::unittest::configuration::post( casual::configuration::model::transform( update));

         auto state = casual::service::unittest::state();

         EXPECT_TRUE( state.routes.empty());

         auto service = algorithm::find_if( state.services, local::is::service( "some_service"));
         ASSERT_TRUE( service);

         EXPECT_EQ( service->name, "some_service");
         EXPECT_EQ( service->execution.timeout.duration, std::chrono::seconds{ 42});
         EXPECT_EQ( service->execution.timeout.contract, common::service::execution::timeout::contract::Type::kill);
      }


      TEST( test_service, advertise_a__10_acall_no_reply_to_a___ack_to_SM__expect__deadline_remaining_to_be_100ms)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain:
   name: A
   services:
      -  name: a
         execution:
            timeout:
               duration: 100ms

)");
         casual::service::unittest::advertise( { "a"});

         static constexpr auto acall_a = []()
         {
            auto buffer = tpalloc( X_OCTET, nullptr, 128);
            auto len = tptypes( buffer, nullptr, nullptr);
            EXPECT_TRUE( tpacall( "a", buffer, len, TPNOREPLY) != -1) << "tperrno: " << tperrnostring( tperrno);
            tpfree( buffer);
         };

         // do the first call
         acall_a();

         algorithm::for_n( 9, []()
         {
            auto request = communication::ipc::receive< common::message::service::call::callee::Request>();
            // This test exist because of historical behaviour and has been adapted
            // to check for new behaviour.
            //
            // At one time Casual did not treat service calls with TPNOREPLY in
            // a special way.
            // Time spent waiting for a free service was included in the service
            // execution time. This introduced nondeterministic values for
            // request.deadline.remaining. In the 1.8 timeframe Casual was modified
            // to start the "execution timer" when the service starts execution.
            // For a TPNOREPLY call this is sensible as nobody is waiting for
            // a reply, so the time spent waiting is not relevant to the caller.
            // The reasonable semantic for service timeout in this case 1is to
            // apply it to just the service execution. Effectivly starting a new
            // "independent" service execution. For "normal" nested calls the
            // "outermost" service timeout applies to the sum of all involved
            // services.
            // This means that on "service entry" in this test the
            // "remaining" time (in the callee::Request message) should be
            // equal to the service timeout.
            EXPECT_TRUE( request.deadline.remaining == 100ms ) << CASUAL_NAMED_VALUE( request);

            // do another nested call to "self"
            acall_a();

            // simulate some execution time for the service.
            process::sleep( 20ms);
            // send ack to SM
            casual::service::unittest::send::ack( request);
      });
         // process the final call to "a" to end the test cleanly.
         auto request = communication::ipc::receive< common::message::service::call::callee::Request>();
         // deadline.remaining should be the timeout of the service
         EXPECT_TRUE( request.deadline.remaining == 100ms) << CASUAL_NAMED_VALUE( request);

         // send ack to SM
         casual::service::unittest::send::ack( request);
      }
      
      TEST( test_service, domain_A_advertise_a_b_domain_B_advertise_b__domain_C_call_a_with_trid__then_call_b_with_trid__expect_call_to_domain_A)
      {
         common::unittest::Trace trace;

         auto a = local::domain( R"(
domain:
   name: A
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010

         )");

         casual::service::unittest::advertise( { "a", "b"});

         auto b = local::domain( R"(
domain:
   name: B
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7011
         )");

         casual::service::unittest::advertise( { "b"});

         auto c = local::domain( R"(
domain:
   name: C
   gateway:
      outbound:
         groups:
            -  alias: A-out
               order: 20
               connections:
                  -  address: 127.0.0.1:7010
            -  alias: B-out
               order: 10 # precedence over A-out
               connections:
                  -  address: 127.0.0.1:7011
         )");

         gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected());

         auto data = unittest::random::binary( 128);
         auto trid = common::transaction::id::create();

         // call the service a
         auto correlation = casual::service::unittest::send::request( "a", data, trid);

         // receive the call in domain A and reply
         {
            a.activate();

            auto request = communication::ipc::receive< common::message::service::call::callee::Request>();
            EXPECT_TRUE( request.service.name == "a") << CASUAL_NAMED_VALUE( request);
            EXPECT_TRUE( request.buffer.data == data) << CASUAL_NAMED_VALUE( request.buffer.data);
            EXPECT_TRUE( request.trid.global() == trid.global()) << CASUAL_NAMED_VALUE( request.trid);

            auto reply = common::message::reverse::type( request);
            communication::device::blocking::send( request.process.ipc, reply);

            // send ack to SM
            casual::service::unittest::send::ack( request);
         }

         // back to c
         c.activate();

         EXPECT_NO_THROW( casual::service::unittest::receive( correlation));

         // call the service b
         correlation = casual::service::unittest::send::request( "b", data, trid);

         // expect to receive the call in domain A. SM should group based on trid.
         {
            a.activate();

            auto request = communication::ipc::receive< common::message::service::call::callee::Request>();
            EXPECT_TRUE( request.service.name == "b") << CASUAL_NAMED_VALUE( request);
            EXPECT_TRUE( request.buffer.data == data) << CASUAL_NAMED_VALUE( request.buffer.data);
            EXPECT_TRUE( request.trid.global() == trid.global()) << CASUAL_NAMED_VALUE( request.trid);

            auto reply = common::message::reverse::type( request);
            communication::device::blocking::send( request.process.ipc, reply);

            // send ack to SM
            casual::service::unittest::send::ack( request);
         }

         // back to c
         c.activate();

         // receive the call for good measure.
         EXPECT_NO_THROW( casual::service::unittest::receive( correlation));

         // commit the trid
         casual::transaction::unittest::commit( trid);

      }

      TEST( test_service, domain_A_B__domain_B_advertise_x__lookup_x___A_advertize_x__lookup_x_twice__pending_lookup_to_x__process_exit_in_A__expect_lookup_reply_to_x_in_B)
      {
         common::unittest::Trace trace;

         struct
         {
            local::Instance a;
            local::Instance b;

         } instance;

         auto b = local::domain( R"(
domain:
   name: B
   gateway:
      inbound:
         groups:
            -  connections:
                  -  address: 127.0.0.1:7010
         )");


         casual::service::unittest::advertise( { "x"}, instance.b.process());


         auto a = local::domain( R"(
domain:
   name: A
   gateway:
      outbound:
         groups:
            -  alias: a
               connections:
                  -  address: 127.0.0.1:7010
         )");

         const auto state = gateway::unittest::fetch::until( gateway::unittest::fetch::predicate::outbound::connected());
         
         // lookup x in B
         casual::service::unittest::wait::until::advertised( "x");

         // advertise x in A
         casual::service::unittest::advertise( { "x"}, instance.a.process());

         // send call to x, twice
         auto lookups = std::array{ casual::service::Lookup{ "x", {}}, casual::service::Lookup{ "x", {}}};

         // the second lookup is now pending. Lets emulate exit of A
         local::emulate::exit( instance.a.process().pid);

         // we should get a lookup reply for outbound
         {
            auto b_connection = state.connections.at( 0).ipc;

            auto lookup_reply = casual::service::lookup::reply( std::move( lookups[ 1]));
            EXPECT_TRUE( lookup_reply.process.ipc == b_connection);

            // discard for good measure
            casual::service::lookup::discard( std::move( lookup_reply));
         }
      }

   } // test::domain::service

} // casual
