//! 
//! Copyright (c) 2015, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!


#include "common/unittest.h"
#include "common/unittest/file.h"

#include "common/chronology.h"

#include "common/service/type.h"

#include "configuration/model/transform.h"
#include "configuration/model/load.h"
#include "configuration/user.h"
#include "configuration/example/model.h"
#include "configuration/model.h"



namespace casual
{
   using namespace common;
   namespace configuration
   {
      namespace local
      {
         namespace
         {
            auto configuration = []( auto content)
            {
               auto path = unittest::file::temporary::content( ".yaml", std::move( content));
               return configuration::model::load( { path});
            };

            template< typename... C>
            auto load( C&&... contents)
            {
               auto files = common::unittest::file::temporary::contents( ".yaml", std::forward< C>( contents)...);

               auto get_path = []( auto& file){ return static_cast< std::filesystem::path>( file);};

               return casual::configuration::model::load( common::algorithm::transform( files, get_path));
            }
         } // <unnamed>
      } // local


      TEST( configuration_model_transform, default_domain)
      {
         common::unittest::Trace trace;

         auto model = model::transform( configuration::user::Model{});

         EXPECT_TRUE( model.domain.name.empty());
      }

      TEST( configuration_model_transform, simple_configuration)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  
)";
         
         auto model = local::configuration( configuration);

         EXPECT_TRUE( model.domain.name == "model");
      }


      TEST( configuration_model_transform, example_configuration_roundtrip__expect_equality)
      {
         common::unittest::Trace trace;

         const auto origin = example::model();

         // roundtrip
         const auto result = model::transform( model::transform( origin));

         EXPECT_TRUE( origin.domain.environment == result.domain.environment) << CASUAL_NAMED_VALUE( origin.domain.environment) << "\n" << CASUAL_NAMED_VALUE( result.domain.environment);
         EXPECT_TRUE( origin.domain.servers == result.domain.servers) << CASUAL_NAMED_VALUE( origin.domain.servers) << "\n" << CASUAL_NAMED_VALUE( result.domain.servers);
         EXPECT_TRUE( origin.domain.executables == result.domain.executables);
         EXPECT_TRUE( origin.domain.groups == result.domain.groups);
         EXPECT_TRUE( origin.service.global == result.service.global) << CASUAL_NAMED_VALUE( origin.service.global) << "\n" << CASUAL_NAMED_VALUE( result.service.global);
         EXPECT_TRUE( origin.service == result.service) << CASUAL_NAMED_VALUE( origin.service) << "\n" << CASUAL_NAMED_VALUE( result.service);
         EXPECT_TRUE( origin.transaction == result.transaction) << CASUAL_NAMED_VALUE( origin.transaction) << "\n" << CASUAL_NAMED_VALUE( result.transaction);
         EXPECT_TRUE( origin.gateway == result.gateway) << CASUAL_NAMED_VALUE( origin.gateway) << "\n" << CASUAL_NAMED_VALUE( result.gateway);
         EXPECT_TRUE( origin.queue == result.queue) << CASUAL_NAMED_VALUE( origin.queue) << "\n" << CASUAL_NAMED_VALUE( result.queue);
         EXPECT_TRUE( origin.file == result.file) << CASUAL_NAMED_VALUE( origin.file) << "\n" << CASUAL_NAMED_VALUE( result.file);
         EXPECT_TRUE( false) << CASUAL_NAMED_VALUE( result.file);

         EXPECT_TRUE( origin == result) << "\n" << CASUAL_NAMED_VALUE( origin) << "\n " << CASUAL_NAMED_VALUE( result);
      }

      TEST( configuration_model_transform, service_restriction)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  servers:
    - path: a
      restrictions: [ a1, a2, a3]
    - path: b
    - path: c
      restrictions: [ c1, c2]
)";
         
         auto model = local::configuration( configuration);

         EXPECT_TRUE( model.domain.name == "model");
         ASSERT_TRUE( model.domain.servers.size() == 3) << CASUAL_NAMED_VALUE( model);
         ASSERT_TRUE( model.service.restriction.servers.size() == 2) << CASUAL_NAMED_VALUE( model);

         {
            auto& restriction = model.service.restriction.servers.at( 0);
            EXPECT_TRUE( restriction.alias == "a") << CASUAL_NAMED_VALUE( model.service.restriction.servers);
            EXPECT_TRUE(( restriction.services == std::vector< std::string>{ "a1", "a2", "a3"}));
         }

         {
            auto& restriction = model.service.restriction.servers.at( 1);
            EXPECT_TRUE( restriction.alias == "c");
            EXPECT_TRUE(( restriction.services == std::vector< std::string>{ "c1", "c2"}));
         }
      }

      TEST( configuration_model_transform, server_group_enable)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: model
   groups:
      -  name: A
      -  name: B
         dependencies: [ A]
      -  name: C
         enabled: false
         dependencies: [ B]

      -  name: X
      -  name: Y
         enabled: false
         dependencies: [ X]
      -  name: Z
         dependencies: [ Y]
   
   servers:
      -  path: a
         memberships: [ A]
      -  path: b
         memberships: [ B]
      -  path: c
         memberships: [ C]
      -  path: x
         memberships: [ X]
      -  path: y
         memberships: [ Y]
      -  path: z
         memberships: [ Z]
)";
         
         auto model = local::configuration( configuration);

         auto get_server = [ &model]( std::string alias)
         {
            auto found = algorithm::find( model.domain.servers, alias);
            CASUAL_ASSERT( found);
            return *found;
         };

         EXPECT_TRUE( get_server( "a").enabled == true);
         EXPECT_TRUE( get_server( "b").enabled == true);
         EXPECT_TRUE( get_server( "c").enabled == false);
         EXPECT_TRUE( get_server( "x").enabled == true);
         EXPECT_TRUE( get_server( "y").enabled == false);
         EXPECT_TRUE( get_server( "z").enabled == false);

      }

      TEST( configuration_model_transform, service_visibility)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: model
   default:
      service:
         visibility: undiscoverable
   services:
      -  name: discoverable
         visibility: discoverable
      -  name: undiscoverable
         visibility: undiscoverable
      -  name: default
)";
         
         auto model = local::configuration( configuration);

         ASSERT_TRUE( algorithm::find( model.service.services, "discoverable"));
         ASSERT_TRUE( algorithm::find( model.service.services, "undiscoverable"));
         ASSERT_TRUE( algorithm::find( model.service.services, "default"));

         using Visibility = common::service::visibility::Type;
         EXPECT_TRUE( algorithm::find( model.service.services, "discoverable")->visibility == Visibility::discoverable);
         EXPECT_TRUE( algorithm::find( model.service.services, "undiscoverable")->visibility == Visibility::undiscoverable);
         EXPECT_TRUE( algorithm::find( model.service.services, "default")->visibility == Visibility::undiscoverable);
      }

      TEST( configuration_model_transform, gateway)
      {
         common::unittest::Trace trace;

         auto model = local::load( R"(
domain:
  gateway:
    outbound:
      groups:
         -  connections:
               - address: "a.se:9981"
         -  alias: foo
            connections:
               -  address: x.se:7000
    reverse:
      inbound:
        groups:
         -  connections:
               -  address: b.se:9980
         )",
         R"(
domain:
  gateway:
    outbound:
      groups:
         -  connections:
               -  address: c.se:9981
               -  address: d.se:9981
         -  alias: foo # append to foo in previous file
            connections:
               -  address: y.se:7000
   
         )");

         ASSERT_TRUE( model.gateway.outbound.groups.size() == 3) << CASUAL_NAMED_VALUE( model.gateway.outbound.groups);
         {
            auto& group = model.gateway.outbound.groups.at( 0);
            EXPECT_TRUE( group.alias == "outbound");
            ASSERT_TRUE( group.connections.size() == 1);
            EXPECT_TRUE( group.connections.at( 0).address == "a.se:9981");
         }
         {
            auto& group = model.gateway.outbound.groups.at( 1);
            EXPECT_TRUE( group.alias == "foo");
            // expect connections from both files...
            ASSERT_TRUE( group.connections.size() == 2) << CASUAL_NAMED_VALUE( model.gateway);
            EXPECT_TRUE( group.connections.at( 0).address == "x.se:7000");
            EXPECT_TRUE( group.connections.at( 1).address == "y.se:7000");
         }
         {
            auto& group = model.gateway.outbound.groups.at( 2);
            EXPECT_TRUE( group.alias == "outbound.2");
            ASSERT_TRUE( group.connections.size() == 2) << CASUAL_NAMED_VALUE( model.gateway);
            EXPECT_TRUE( group.connections.at( 0).address == "c.se:9981");
            EXPECT_TRUE( group.connections.at( 1).address == "d.se:9981");
         }

      }

      TEST( configuration_model_transform, transaction)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  transaction:
    resources: 
       - name: r1
       - name: r2
  
  groups:
    - name: a
      resources: [ r1]
    - name: b
      resources: [ r2]
  servers:
    - path: a
    - path: b
      memberships: [ a]
    - path: c
      memberships: [ b]
    - path: d
      memberships: [ a, b]
    - path: e
      resources: [ r1]
)";
         
         auto model = local::configuration( configuration);

         EXPECT_TRUE( model.domain.name == "model");
         EXPECT_TRUE( model.domain.servers.size()  == 5);
         
         ASSERT_TRUE( model.transaction.resources.size() == 2) << CASUAL_NAMED_VALUE( model);
         EXPECT_TRUE( model.transaction.resources.at( 0).name == "r1");
         EXPECT_TRUE( model.transaction.resources.at( 1).name == "r2");

         ASSERT_TRUE( model.domain.servers.size() == 5);
         {
            auto& server =  model.domain.servers.at( 1);
            EXPECT_TRUE( server.path == "b");
            EXPECT_TRUE( server.memberships == std::vector< std::string>{ "a"});
         }
         {
            auto& server =  model.domain.servers.at( 2);
            EXPECT_TRUE( server.path == "c");
            EXPECT_TRUE( server.memberships == std::vector< std::string>{ "b"});
         }
         {
            auto& server =  model.domain.servers.at( 3);
            EXPECT_TRUE( server.path == "d");
            EXPECT_TRUE(( server.memberships == std::vector< std::string>{ "a", "b"}));
         }
         {
            auto found = algorithm::find( model.transaction.mappings, "e");
            ASSERT_TRUE( found);
            EXPECT_TRUE( found->resources == std::vector< std::string>{ "r1"});
         }

      }

      TEST( configuration_model_transform, service_no_defaults)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  services:
    - name: a
      execution:
         timeout:
            duration: 88s
            contract: abort 
)";
         
         auto model = local::configuration( configuration);

         EXPECT_TRUE( model.domain.name == "model");
         ASSERT_TRUE( model.service.services.size()  == 1);
         EXPECT_TRUE( model.service.services.at(0).name == "a");

         EXPECT_TRUE( model.service.services.at(0).timeout.duration == common::chronology::from::string( "88s"));
         EXPECT_TRUE( model.service.services.at(0).timeout.contract == common::service::execution::timeout::contract::Type::abort);

      }


      TEST( configuration_model_transform, service_no_defaults_with_error)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  services:
    - name: a
      execution:
         timeout:
            duration: 88s
            contract: some_none_existing_contract
)";
         
         EXPECT_THROW( local::configuration( configuration), std::system_error);

      }

      TEST( configuration_model_transform, service_with_defaults)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model

  default:
    service:
      execution:
        timeout:
          duration: 77s
          contract: kill

  services:
    - name: a
      routes: [b]
)";
         
         auto model = local::configuration( configuration);

         EXPECT_TRUE( model.domain.name == "model");
         ASSERT_TRUE( model.service.services.size()  == 1);
         EXPECT_TRUE( model.service.services.at(0).name == "a");

         EXPECT_TRUE( model.service.services.at(0).timeout.duration == common::chronology::from::string( "77s"));
         EXPECT_TRUE( model.service.services.at(0).timeout.contract == common::service::execution::timeout::contract::Type::kill );
      }


      TEST( configuration_model_transform, deprecated_service__to_global_service)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: model

   service:
      execution:
         timeout:
            duration: 53min
            contract: linger
)";
         
         auto model = local::configuration( configuration);

         EXPECT_TRUE( model.service.global.timeout.duration == common::chronology::from::string( "53min"));
         EXPECT_TRUE( model.service.global.timeout.contract == common::service::execution::timeout::contract::Type::linger);

      }

      TEST( configuration_model_transform, service_with_default_and_global_service_config)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model

  service:
    execution:
      timeout:
        duration: 53min
        contract: interrupt

  default:
    service:
      execution:
        timeout:
          duration: 77s
          contract: kill

  services:
    - name: a
      routes: [b]
    - name: b
      execution:
        timeout:
          duration: 97ms
          contract: linger
)";
         
         auto model = local::configuration( configuration);

         EXPECT_TRUE( model.domain.name == "model");
         ASSERT_TRUE( model.service.services.size()  == 2);

         EXPECT_TRUE( model.service.services.at(0).name == "a");
         EXPECT_TRUE( model.service.services.at(0).timeout.duration == common::chronology::from::string( "77s"));
         EXPECT_TRUE( model.service.services.at(0).timeout.contract == common::service::execution::timeout::contract::Type::kill );

         EXPECT_TRUE( model.service.services.at(1).name == "b");
         EXPECT_TRUE( model.service.services.at(1).timeout.duration == common::chronology::from::string( "97ms"));
         EXPECT_TRUE( model.service.services.at(1).timeout.contract == common::service::execution::timeout::contract::Type::linger );

         EXPECT_TRUE( model.service.global.timeout.duration == common::chronology::from::string( "53min"));
         EXPECT_TRUE( model.service.global.timeout.contract == common::service::execution::timeout::contract::Type::interrupt );

      }



      TEST( configuration_model_transform, service_with_error_in_defaults)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model

  default:
    service:
      execution:
        timeout:
          duration: 77s
          contract: some_none_existing_contract

  services:
    - name: a
      routes: [b]
)";
         
         EXPECT_THROW( local::configuration( configuration), std::system_error);

      }

      TEST( configuration_model_remove, remove_servers_B_from_A)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: model
   servers:
      - alias: a
        path: a
      - alias: b
        path: b
      - alias: c
        path: c
)";

         constexpr auto remove = R"(
domain:
   name: model
   servers:
      - alias: b
        path: b
)";

         constexpr auto expected = R"(
domain:
   name: model
   servers:
      - alias: a
        path: a
      - alias: c
        path: c
)";

         auto A = local::configuration( configuration);
         auto B = local::configuration( remove);
         auto result = local::configuration( expected);

         A = set_difference( A, std::move( B));

         EXPECT_TRUE( A == result) << CASUAL_NAMED_VALUE( A) << "\n" << CASUAL_NAMED_VALUE( result);
      }

      TEST( configuration_model_remove, remove_transactions_B_from_A)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  transaction:
    resources: 
      - name: r1
      - name: r2
)";

         constexpr auto remove = R"(
domain:
  name: model
  transaction:
    resources: 
       - name: r2
)";

         constexpr auto expected = R"(
domain:
  name: model
  transaction:
    resources: 
       - name: r1
)";

         auto A = local::configuration( configuration);
         auto B = local::configuration( remove);
         auto result = local::configuration( expected);

         A = set_difference( A, std::move( B));

         EXPECT_TRUE( A == result) << CASUAL_NAMED_VALUE( A) << "\n" << CASUAL_NAMED_VALUE( result);
      }

      TEST( configuration_model_remove, remove_services_B_from_A)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  services:
    - name: a
    - name: b
)";

         constexpr auto remove = R"(
domain:
  name: model
  services:
    - name: b
)";

         constexpr auto expected = R"(
domain:
  name: model
  services:
    - name: a
)";

         auto A = local::configuration( configuration);
         auto B = local::configuration( remove);
         auto result = local::configuration( expected);

         A = set_difference( A, std::move( B));

         EXPECT_TRUE( A == result) << CASUAL_NAMED_VALUE( A) << "\n" << CASUAL_NAMED_VALUE( result);
      }

      TEST( configuration_model_remove, remove_queues_B_from_A)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
  name: model
  services:
    - name: a
    - name: b
)";

         constexpr auto remove = R"(
domain:
  name: model
  services:
    - name: b
)";

         constexpr auto expected = R"(
domain:
  name: model
  services:
    - name: a
)";

         auto A = local::configuration( configuration);
         auto B = local::configuration( remove);
         auto result = local::configuration( expected);

         A = set_difference( A, std::move( B));

         EXPECT_TRUE( A == result) << CASUAL_NAMED_VALUE( A) << "\n" << CASUAL_NAMED_VALUE( result);
      }

      TEST( configuration_model_set_operations, A_union_B)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: A
   servers:
      - alias: a
        path: a
)";

         constexpr auto add = R"(
domain:
   name: B
   servers:
      - alias: b
        path: b
)";

         constexpr auto expected = R"(
domain:
   name: B
   servers:
      - alias: a
        path: a
      - alias: b
        path: b
)";

         auto A = local::configuration( configuration);
         auto B = local::configuration( add);
         auto result = local::configuration( expected);

         A = set_union( A, std::move( B));

         EXPECT_TRUE( A == result) << CASUAL_NAMED_VALUE( A) << "\n" << CASUAL_NAMED_VALUE( result);
      }

      TEST( configuration_model_set_operations, intersection_A_and_B)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: A
   servers:
      - alias: a
        path: a
      - alias: b
        path: b
)";

         constexpr auto add = R"(
domain:
   name: B
   servers:
      - alias: b
        path: b
      - alias: c
        path: c
)";

         constexpr auto expected = R"(
domain:
   name: A
   servers:
      - alias: b
        path: b
)";

         auto A = local::configuration( configuration);
         auto B = local::configuration( add);
         auto result = local::configuration( expected);

         A = set_intersection( A, std::move( B));

         EXPECT_TRUE( A == result) << CASUAL_NAMED_VALUE( A) << "\n" << CASUAL_NAMED_VALUE( result);
      }


      TEST( configuration_model_set_operations, A_union_B__partial_override_of_A_in_B)
      {
         common::unittest::Trace trace;

         constexpr auto configuration = R"(
domain:
   name: A
   global:
      service:
         execution:
            timeout:
               duration: 90
               contract: kill
   servers:
      - alias: a
        path: a
)";

         // note: we do not override contract
         constexpr auto add = R"(
domain:
   name: B
   global:
      service:
         execution:
            timeout:
               duration: 45
   servers:
      - alias: b
        path: b
)";

         // expect contract from A to carry over, but duration to be overridden
         constexpr auto expected = R"(
domain:
   name: B
   global:
      service:
         execution:
            timeout:
               duration: 45
               contract: kill
   servers:
      - alias: a
        path: a
      - alias: b
        path: b
)";

         auto A = local::configuration( configuration);
         auto B = local::configuration( add);
         auto result = local::configuration( expected);

         A = set_union( A, std::move( B));

         EXPECT_TRUE( A == result) << CASUAL_NAMED_VALUE( A) << "\n" << CASUAL_NAMED_VALUE( result);
      }

   } // configuration

} // casual
