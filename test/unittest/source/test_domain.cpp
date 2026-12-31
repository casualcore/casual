//! 
//! Copyright (c) 2015, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!


#include "common/unittest.h"

#include "common/message/server.h"
#include "common/environment/expand.h"
#include "common/unittest/environment.h"

#include "domain/unittest/manager.h"
#include "domain/unittest/utility.h"
#include "domain/unittest/configuration.h"

#include "configuration/model/transform.h"
#include "configuration/unittest/utility.h"

#include "common/communication/instance.h"
#include "common/communication/ipc/send.h"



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
      -  name: gateway
         dependencies: [ user]
   
   servers:
      - path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/service/bin/casual-service-manager"
        memberships: [ base]
      - path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/transaction/bin/casual-transaction-manager"
        memberships: [ base]
)";


            } // configuration
         } // <unnamed>
      } // local
      
      TEST( test_domain, no_configuration)
      {
         common::unittest::Trace trace;

         auto manager = casual::domain::unittest::manager();

         EXPECT_TRUE( communication::instance::ping( manager.handle().ipc) == manager.handle());
      }


      TEST( test_domain, example_server_4_instances___kill_one___expect_shutdown)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain:
   servers:
      -  alias: example
         path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/example/server/bin/casual-example-server"
         memberships: [ user]
         instances: 4
)");

         // find and kill one instance
         {
            auto state = casual::domain::unittest::fetch::until( casual::domain::unittest::fetch::predicate::alias::has::instances( "example", 4));

            auto example = algorithm::find( state.servers, "example");
            ASSERT_TRUE( example);
            signal::send( example->instances.at( 1).handle.pid, code::signal::terminate);
         }

         casual::domain::unittest::fetch::until( casual::domain::unittest::fetch::predicate::alias::has::instances( "example", 3));
      }

      TEST( test_domain, kill_QM_restart__multiplex_send_via_QM_outbound_instance___expect_device_to_reconnect)
      {
         common::unittest::Trace trace;

         auto domain = casual::domain::unittest::manager( local::configuration::base, R"(
domain:
   servers:
      - path: "${CASUAL_MAKE_BUILD_ROOT}/middleware/queue/bin/casual-queue-manager"
        memberships: [ base]
        restart: true
)");

         auto& manager = communication::instance::outbound::queue::manager::device();
         auto origin_pid = manager.connector().process().pid;

         // kill TM
         {
            signal::send( origin_pid, code::signal::terminate);

            casual::domain::unittest::fetch::until( [ origin_pid]( auto& state)
            {
               if( auto found = algorithm::find( state.servers, "casual-queue-manager"))
                  return found->instances.at( 0).handle != origin_pid;

               return false;
            });
         }

         // Call ping, to QM-outbound-instance that is referring to the "old" address of QM.
         // This will trigger "reconnect", and the the new address will be looked up via DM.
         {
            communication::select::Directive directive;
            communication::ipc::send::Coordinator multiplex{ directive};

            auto correlation = multiplex.send(
               manager,
               common::message::server::ping::Request{ process::handle()}
            );

            EXPECT_TRUE( correlation);
            EXPECT_TRUE( communication::ipc::receive< common::message::server::ping::Reply>( correlation).process != origin_pid);
         }
         
      }

      namespace local
      {
         namespace
         {
            auto path_guard()
            {
               auto path_string = common::environment::expand( common::string::compose( 
                  "${CASUAL_MAKE_BUILD_ROOT}/middleware/domain/bin:",
                  "${CASUAL_MAKE_BUILD_ROOT}/middleware/service/bin:",
                  "${CASUAL_MAKE_BUILD_ROOT}/middleware/queue/bin:",
                  "${CASUAL_MAKE_BUILD_ROOT}/middleware/transaction/bin:",
                  "${CASUAL_MAKE_BUILD_ROOT}/middleware/file/bin:",
                  "${CASUAL_MAKE_BUILD_ROOT}/middleware/gateway/bin:",
                  "${PATH}"));

               // set PATH so DM spawn finds the necessary binaries
               return common::unittest::environment::scoped::variable( "PATH", path_string);
            }
         } // <unnamed>
      } // local

      TEST( test_domain, boot_full_defaults__expect__SM_TM_QM_FM_GM_running)
      {
         common::unittest::Trace trace;

         auto guard = local::path_guard();


         auto a = casual::domain::unittest::full::manager( R"(
domain:
   name: A
)");
         
         auto state = casual::domain::unittest::state();

         using State = casual::domain::manager::admin::model::instance::State;

         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-service-manager", State::running));
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-transaction-manager", State::running));
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-queue-manager", State::running));
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-gateway-manager", State::running));
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-file-manager", State::running)) << CASUAL_NAMED_VALUE( state.servers);
      }

      TEST( test_domain, boot_full_QM_FM_disabled__expect__SM_TM_GM_running)
      {
         common::unittest::Trace trace;

         auto guard = local::path_guard();


         auto a = casual::domain::unittest::full::manager( R"(
domain:
   name: A
   queue:
      enabled: false
   file:
      enabled: false
)");
         
         auto state = casual::domain::unittest::state();

         using State = casual::domain::manager::admin::model::instance::State;

         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-service-manager", State::running));
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-transaction-manager", State::running));
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-queue-manager", State::disabled));
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-file-manager", State::disabled)) << CASUAL_NAMED_VALUE( state.servers);
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-gateway-manager", State::running));
      }

      TEST( test_domain, boot_full__configuration_post__queue_disabled___expect__QM_disabled)
      {
         common::unittest::Trace trace;

         auto guard = local::path_guard();

         auto a = casual::domain::unittest::full::manager( R"(
domain:
   name: A
)");

         {
            auto wanted = R"(
domain:
   name: A
   queue:
      enabled: false
      note: "queue is disabled"
)";
            auto configuration = casual::domain::unittest::configuration::post( 
               casual::configuration::model::transform( configuration::unittest::load( wanted)));

            EXPECT_TRUE( configuration.domain.value().queue.value().enabled.value() == false) << CASUAL_NAMED_VALUE( configuration);
         }

         auto state = casual::domain::unittest::state();

         using State = casual::domain::manager::admin::model::instance::State;
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-queue-manager", State::disabled)) << CASUAL_NAMED_VALUE( state.servers);
          
      }

      TEST( test_domain, boot_full_QM_disabled___configuration_post__queue_enabled___expect__QM_enabled)
      {
         common::unittest::Trace trace;

         auto guard = local::path_guard();

         auto a = casual::domain::unittest::full::manager( R"(
domain:
   name: A
   queue:
      enabled: false
)");


         {
            auto state = casual::domain::unittest::state();

            using State = casual::domain::manager::admin::model::instance::State;
            EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-queue-manager", State::disabled)) << CASUAL_NAMED_VALUE( state.servers);

         }

         {
            auto wanted = R"(
domain:
   name: A
   queue:
      enabled: true
      note: "queue is enabled"
)";
            auto configuration = casual::domain::unittest::configuration::post( 
               casual::configuration::model::transform( configuration::unittest::load( wanted)));

            EXPECT_TRUE( configuration.domain.value().queue.value().enabled.value() == true) << CASUAL_NAMED_VALUE( configuration);
            EXPECT_TRUE( configuration.domain.value().queue.value().note.value() == "queue is enabled") << CASUAL_NAMED_VALUE( configuration);
         }

         auto state = casual::domain::unittest::state();

         using State = casual::domain::manager::admin::model::instance::State;
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-queue-manager", State::running)) << CASUAL_NAMED_VALUE( state.servers);

      }

      TEST( test_domain, boot_full_QM_disabled___configuration_post__absent_enabled___expect__QM_enabled)
      {
         common::unittest::Trace trace;

         auto guard = local::path_guard();

         auto a = casual::domain::unittest::full::manager( R"(
domain:
   name: A
   queue:
      enabled: false
)");


         {
            auto state = casual::domain::unittest::state();

            using State = casual::domain::manager::admin::model::instance::State;
            EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-queue-manager", State::disabled)) << CASUAL_NAMED_VALUE( state.servers);

         }

         {
            auto wanted = R"(
domain:
   name: A
   queue:
      note: "queue is enabled"
)";
            auto configuration = casual::domain::unittest::configuration::post( 
               casual::configuration::model::transform( configuration::unittest::load( wanted)));
            
            EXPECT_TRUE( configuration.domain.value().queue.value().enabled.has_value() == false) << CASUAL_NAMED_VALUE( configuration);
            EXPECT_TRUE( configuration.domain.value().queue.value().note.value() == "queue is enabled") << CASUAL_NAMED_VALUE( configuration);
         }

         auto state = casual::domain::unittest::state();

         using State = casual::domain::manager::admin::model::instance::State;
         EXPECT_TRUE( casual::domain::unittest::instances::has::state( state, "casual-queue-manager", State::running)) << CASUAL_NAMED_VALUE( state.servers);

      }

   } // test

} // casual
