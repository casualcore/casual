//!
//! Copyright (c) 2022, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!

#include "domain/unittest/utility.h"

#include "domain/manager/admin/server.h"
#include "domain/manager/admin/call.h"

#include "common/unittest.h"

namespace casual
{
   using namespace common;
   namespace domain::unittest
   {
      namespace local
      {
         namespace
         {

            auto find_instance = []( auto& range, auto& alias, auto index)
               -> decltype( range.at( 0).instances.at( index).handle)
            {
               if( auto found = algorithm::find( range, alias))
                  return found->instances.at( index).handle;

               return {};
            };
         } // <unnamed>
      } // local

      namespace home
      {
         Directory::Directory()
         {
            environment::variable::set( "CASUAL_DOMAIN_HOME", m_home.path().string());

            // reset all (hopefully) environment based 'values'
            environment::reset();
         }

         Directory::~Directory()
         {
            // check if we have been moved from
            if( ! m_home)
               return;

            environment::variable::unset( "CASUAL_DOMAIN_HOME");
            environment::reset();
         }

      } // home

      manager::admin::model::State state()
      {
         return manager::admin::call::service< manager::admin::model::State>( manager::admin::service::name::state);
      }

      common::process::Handle server( const manager::admin::model::State& state, std::string_view alias, platform::size::type index)
      {
         return local::find_instance( state.servers, alias, index);
      }

      common::strong::process::id executable( const manager::admin::model::State& state, std::string_view alias, platform::size::type index)
      {
         return local::find_instance( state.executables, alias, index);
      }

      namespace scale
      {
         void alias( std::string alias, platform::size::type instances)
         {
            auto argument = std::vector< manager::admin::model::scale::Alias>{ { .name = std::move( alias), .instances = instances}};

            manager::admin::call::service( 
               manager::admin::service::name::scale::aliases, 
               argument);
         }
      } // scale


      namespace instances
      {
         bool count( const manager::admin::model::State& model, std::string_view alias, platform::size::type count)
         {
            auto has_count = [ alias, count]( auto& entity)
            {
               if( entity.alias != alias)
                  return false;

               if( std::ssize( entity.instances) != count)
                  return false;

               return std::ranges::all_of( entity.instances, []( auto& instance)
               {
                  return instance.state == decltype( instance.state)::running;
               }); 
            };

            return algorithm::any_of( model.servers, has_count) || algorithm::any_of( model.executables, has_count);
         }

         namespace has
         {
            bool state( const manager::admin::model::State& model, std::string_view alias, manager::admin::model::instance::State state)
            {
               auto has_state = [ alias, state]( auto& entity)
               {
                  if( entity.alias != alias)
                     return false;

                  return algorithm::all_of( entity.instances, [ state]( auto& instance){ return instance.state == state;});
               };

               return algorithm::any_of( model.servers, has_state) || algorithm::any_of( model.executables, has_state);
            }
            
         } // has
         
      } // instances  

      namespace fetch::predicate
      {
         namespace alias::has
         {
            auto instances( std::string_view expression, platform::size::type count) -> common::unique_function< bool( const manager::admin::model::State&)>
            {
               return [ expression = std::regex{ expression.data(), expression.size()}, count]( const manager::admin::model::State& state)
               {  
                  // we do a copy of the range, since this is only used in unittests...
                  auto is_alias_has_count = [ &expression, count]( auto range)
                  {
                     auto matched = common::algorithm::filter( range, [ &expression]( auto& value){ return std::regex_match( value.alias, expression);});

                     return matched && common::algorithm::all_of( matched, [ count]( auto& value)
                     {
                        return common::algorithm::count_if( value.instances, []( auto& instance)
                        { 
                           return instance.state == decltype( instance.state)::running;}
                        ) == count;

                     });
                  };

                  return is_alias_has_count( state.servers) || is_alias_has_count( state.executables);
               };
            }

            auto state_count( std::string_view alias, manager::admin::model::instance::State state, platform::size::type count) -> common::unique_function< bool( const manager::admin::model::State&)>
            {
               return [ alias, state, count]( const manager::admin::model::State& model)
               {
                  auto count_state = [ state, count]( auto& instances)
                  {
                     return std::ranges::count_if( instances, [ state]( auto& instance)
                     {
                        return instance.state == state;
                     }) == count;
                  };

                  if( auto found = algorithm::find( model.servers, alias))
                  {
                     return count_state( found->instances);
                  }
                  if( auto found = algorithm::find( model.executables, alias))
                  {
                     return count_state( found->instances);
                  }
                  return false;
               };
            }

         } // alias::has
            
      } // fetch::predicate

   } // domain::unittest
} // casual
