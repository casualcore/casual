//! 
//! Copyright (c) 2015, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!


#include "domain/manager/transform.h"

#include "common/domain.h"
#include "common/environment/expand.h"

#include "common/code/raise.h"
#include "common/code/casual.h"

#include "common/algorithm/compare.h"
#include "common/array.h"

#include "common/build.h"

#include "casual/assert.h"


namespace casual
{
   using namespace common;

   namespace domain::manager::transform
   {
      namespace local
      {
         namespace
         {
            auto membership( const std::vector< std::string>& members, const std::vector< manager::state::Group>& groups)
            {
               return algorithm::accumulate( members, std::vector< strong::group::id>{}, [&groups]( auto result, auto& member)
               {
                  if( auto found = common::algorithm::find( groups, member))
                     result.push_back( found->id);
                  else
                     code::raise::error( code::casual::invalid_configuration, "unresolved dependency to group '", member, "' - dependency to non existing group?" );
                  
                  return result;
               });
            }


            template< typename C, typename T>
            void modify( const C& value, T& target, const std::vector< manager::state::Group>& groups)
            {
               target.alias = value.alias;
               target.arguments = value.arguments;
               target.note = value.note;
               target.path = value.path;
               target.restart = value.lifetime.restart;
               target.enabled = value.enabled;

               target.environment.variables = value.environment.variables;

               target.memberships = local::membership( value.memberships, groups);

               // If empty, we make it member of '.global'
               if( target.memberships.empty())
                  target.memberships = local::membership( { ".global"}, groups);

               target.scale( value.instances);

            }
         } // <unnamed>
      } // local

      void modify( const casual::configuration::model::domain::Executable& source, manager::state::Executable& target, const std::vector< manager::state::Group>& groups)
      {
         local::modify( source, target, groups);
      }

      void modify( const casual::configuration::model::domain::Server& source, manager::state::Server& target, const std::vector< manager::state::Group>& groups)
      {
         local::modify( source, target, groups);
      }

      namespace local
      {
         namespace
         {

            namespace transform
            {
               namespace detail
               {
                  manager::state::Executable executable( const configuration::model::domain::Executable& value, const std::vector< manager::state::Group>& groups)
                  {
                     auto result = manager::state::Executable::create();
                     local::modify( value, result, groups);
                     return result;
                  }

                  manager::state::Server executable( const configuration::model::domain::Server& value, const std::vector< manager::state::Group>& groups)
                  {
                     auto result = manager::state::Server::create();
                     local::modify( value, result, groups);
                     return result;
                  }
                  
               } // detail

               auto executable( const std::vector< manager::state::Group>& groups)
               {
                  return [&groups]( auto& value)
                  {
                     return detail::executable( value, groups);
                  };
               }
            } // transform


            namespace model
            {
               auto group()
               {
                  return []( const manager::state::Group& value)
                  {
                     manager::admin::model::Group result;

                     result.id = value.id.value();
                     result.name = value.name;
                     result.note = value.note;
                     result.enabled = value.enabled;

                     result.dependencies = algorithm::transform( value.dependencies, []( auto& id)
                     {
                        return id.value();
                     });

                     return result;
                  };
               }

               namespace detail
               {

                  template< typename R>
                  auto instance()
                  {
                     return []( auto& value)
                     {
                        auto state = []( auto state)
                        {
                           using IN = decltype( state);
                           using OUT = manager::admin::model::instance::State;

                           switch( state)
                           {
                              case IN::disabled: return OUT::disabled;
                              case IN::running: return OUT::running;
                              case IN::scale_out: return OUT::scale_out;
                              case IN::scale_in: return OUT::scale_in;
                              case IN::exit: return OUT::exit;
                              case IN::error: return OUT::error;
                           }
                           return OUT::error;

                        };

                        R result;
                        result.handle = value.handle;
                        result.state = state( value.state());
                        result.spawnpoint = value.spawnpoint;
                        return result;
                     };
                  }

                  template< typename R, typename T>
                  auto transform( const T& value)
                  {
                     R result;

                     result.id = value.id.value();
                     result.alias = value.alias;
                     result.path = value.path;
                     result.arguments = value.arguments;
                     result.note = value.note;
                     result.enabled = value.enabled;
                     using instance_type = typename R::instance_type;
                     result.instances = algorithm::transform( value.instances, detail::instance< instance_type>());
                     result.memberships = algorithm::transform( value.memberships, []( auto id){
                        return id.value();
                     });

                     result.environment.variables = algorithm::transform( value.environment.variables, []( auto& v)
                     {  
                        return static_cast< const std::string&>( v);
                     });

                     result.restart = value.restart;
                     result.restarts = value.initiated_restarts;

                     return result;
                  }
                  
               } // detail

               auto excecutable()
               {
                  return []( const manager::state::Executable& value)
                  {
                     return detail::transform< manager::admin::model::Executable>( value);
                  };
               }

               auto server( const manager::State& state)
               {
                  return []( const manager::state::Server& value)
                  {
                     return detail::transform< manager::admin::model::Server>( value);
                  };
               }

            
               auto tasks( const casual::task::Coordinator& tasks)
               {
                  manager::admin::model::State::Tasks result;

                  auto transform_task = []( auto& task)
                  {
                     manager::admin::model::Task result;
                     
                     result.id = task.id();
                     result.description = task.action().description();
                     return result;
                  };
                  for( auto& group : tasks.active())
                     algorithm::transform( group.tasks(), result.running, transform_task);

                  for( auto& group : tasks.pending())
                     algorithm::transform( group.tasks(), result.pending, transform_task);
                  
                  return result;
               }

               auto grandchild()
               {
                  return []( const manager::state::Grandchild& grandchild)
                  {
                     manager::admin::model::Grandchild result;
                     result.handle = grandchild.handle;
                     result.alias = grandchild.alias;
                     result.path = grandchild.path;

                     return result;
                  };
               }

            } // model

         } // <unnamed>
      } // local

      std::string_view description( Mode mode)
      {
         switch( mode)
         {
            case Mode::bare: return "bare";
            case Mode::full: return "full";
         }
         return "<unknown>";
      }

      manager::admin::model::State state( const manager::State& state)
      {
         manager::admin::model::State result;

         auto transform_runlevel = []( auto runlevel)
         {
            using Result = manager::admin::model::state::Runlevel;
            switch( runlevel)
            {
               using Source = decltype( runlevel);
               case Source::startup: return Result::startup;
               case Source::running: return Result::running;
               case Source::shutdown: return Result::shutdown;
               case Source::error: return Result::error;
            }
            return Result::error;
         };

         result.runlevel = transform_runlevel( state.runlevel());

         result.version = build::version();
         result.identity = common::domain::identity();

         result.groups = algorithm::transform( state.groups, local::model::group());
         result.servers = algorithm::transform( state.servers, local::model::server( state));
         result.executables = algorithm::transform( state.executables, local::model::excecutable());
         //result.event = local::model::event( state.event);
         result.tasks = local::model::tasks( state.tasks);
         result.grandchildren = algorithm::transform( state.grandchildren, local::model::grandchild());

         return result;
      }

      namespace local
      {
         namespace
         {
            namespace detail
            {
               std::vector< state::Group> mandatory_groups()
               {
                  std::vector< state::Group> result;

                  auto add_group = [ &result]( std::string name, std::vector< std::string_view> dependencies, std::string note)
                  {
                     auto resolve_dependencies = [&result]( const std::vector< std::string_view>& dependencies)
                     {
                        return common::algorithm::transform( dependencies, [&result]( auto name) -> strong::group::id
                        {
                           if( auto found = common::algorithm::find( result, name))
                              return found->id;
                           return strong::group::id{};
                        });
                     };

                     result.push_back( state::Group{ 
                        .name = std::move( name),
                        .dependencies = resolve_dependencies( dependencies),
                        .note = std::move( note)
                     });
                  };

                  add_group( ".casual.core", {}, "domain-manager internal group");
                  add_group( ".casual.master", { ".casual.core"}, "the master and (implicit) parent of all groups");
                  add_group( ".casual.transaction", { ".casual.master"}, "casual transaction group");
                  add_group( ".casual.queue", { ".casual.transaction"}, "casual queue group");
                  add_group( ".casual.file", { ".casual.transaction"}, "casual file group");
                  add_group( ".global", { ".casual.queue", ".casual.transaction", ".casual.file"}, "user global group");
                  add_group( ".casual.gateway", { ".global"}, "casual gateway group");

                  return result;
               }
            } // detail

            std::vector< manager::state::Group> groups( std::span< configuration::model::domain::Group> sources) 
            {
               auto result = detail::mandatory_groups();

               // remove user group that conflicts with mandatory groups
               // otherwise users could overwrite mandatory and mess with boot order and such.
               sources = algorithm::remove_if( sources, [&]( auto& group)
               {
                  return algorithm::find( result, group.name);
               });

               // 'two phase' - we add all groups, and then take care of dependencies. Hence, we don't rely on order...
               algorithm::transform( sources, std::back_inserter( result), []( auto& group)
               {
                  return manager::state::Group{ 
                     .name = group.name, 
                     .enabled = group.enabled, 
                     .note = group.note};
               });

               auto get_group = [ &result]( std::string_view name) -> manager::state::Group&
               {
                  if( auto found = algorithm::find( result, name))
                     return *found;
                  
                  code::raise::error( code::casual::invalid_configuration, "failed to find group ", name);
               };

               // take care of dependencies
               for( auto& source : sources)
               {
                  auto& group = get_group( source.name);
                  group.dependencies = local::membership( source.dependencies, result);
               }

               // make sure 'all' non internal groups (groups not starting with '.') have dependency to '.global'
               {
                  for( auto& group : result)
                     if( ! group.name.starts_with( "."))
                        if( group.dependencies.empty())
                           group.dependencies.push_back( get_group( ".global").id);
               }

               // we need to make sure .casual.gateway group has dependency to all non internal groups
               // to ensure that the gateway boots last
               {
                  auto& gateway = get_group( ".casual.gateway");

                  for( auto& group : result)
                     if( ! group.name.starts_with( "."))
                        if( ! std::ranges::contains( gateway.dependencies, group.id))
                           gateway.dependencies.push_back( group.id);
               }

               return result;
            }

            std::vector< state::Server> mandatory_servers( const State& state, manager::transform::Mode mode)
            {
               std::vector< state::Server> result;

               auto deduce_path = []( auto name)
               {
                  auto path = common::process::path().parent_path() / name;

                  if( std::filesystem::exists( path))
                     return path;

                  return std::filesystem::path{ name};
               };
              
               {
                  auto server = state::Server::create();
                  server.alias = "casual-domain-discovery";
                  server.path = deduce_path( "casual-domain-discovery");
                  server.memberships.push_back( state.group( ".casual.core") );
                  server.note = "handles discovery from/to other domains";
                  server.enabled = true;
                  server.restart = true;
                  server.scale( 1);
                  result.push_back( std::move( server));
               }

               if( mode == manager::transform::Mode::full)
               {
                  {
                     auto server = state::Server::create();
                     server.alias = "casual-service-manager";
                     server.path = deduce_path( "casual-service-manager");
                     server.memberships.push_back( state.group( ".casual.master") );
                     server.note = "service lookup and management";
                     server.restart = true;
                     server.enabled = true;
                     server.scale( 1);
                     result.push_back( std::move( server));
                  }
                  {
                     auto server = state::Server::create();
                     server.alias = "casual-transaction-manager";
                     server.path = deduce_path( "casual-transaction-manager");
                     server.memberships.push_back( state.group( ".casual.transaction") );
                     server.note = "manage transactions in this domain";
                     server.restart = true;
                     server.enabled = true;
                     server.scale( 1);
                     result.push_back( std::move( server));
                  }
                  // the following servers can be optionally enabled based on the configuration
                  {
                     auto server = state::Server::create();
                     server.alias = "casual-queue-manager";
                     server.path = deduce_path( "casual-queue-manager");
                     server.memberships.push_back( state.group( ".casual.queue") );
                     server.note = "manage queues in this domain";
                     server.restart = true;
                     server.enabled = state.configuration.model.queue.enabled.value_or( true);
                     server.scale( server.enabled ? 1 : 0);
                     result.push_back( std::move( server));
                  }
                  {
                     auto server = state::Server::create();
                     server.alias = "casual-file-manager";
                     server.path = deduce_path( "casual-file-manager");
                     server.memberships.push_back( state.group( ".casual.file") );
                     server.note = "manage files in this domain";
                     server.restart = true;
                     server.enabled = state.configuration.model.file.enabled.value_or( true);
                     server.scale( server.enabled ? 1 : 0);
                     result.push_back( std::move( server));
                  }
                  {
                     auto server = state::Server::create();
                     server.alias = "casual-gateway-manager";
                     server.path = deduce_path( "casual-gateway-manager");
                     server.memberships.push_back( state.group( ".casual.gateway") );
                     server.note = "manage connections to and from other domains";
                     server.restart = true;
                     server.enabled = state.configuration.model.gateway.enabled.value_or( true);
                     server.scale( server.enabled ? 1 : 0);
                     result.push_back( std::move( server));
                  }
               }

               return result;
            }
            
         } // <unnamed>
      } // local

      manager::State model( configuration::Model model, transform::Mode mode)
      {
         Trace trace{ "domain::transform::state"};
         log::debug( "configuration: ", model);
         log::debug( "mode: ", mode);
         
         // Set the domain
         common::domain::identity( common::domain::Identity{ environment::expand( model.domain.name)});
         manager::State result;

         result.configuration.model = std::move( model);

         auto& domain = result.configuration.model.domain;
         result.groups = local::groups( domain.groups);

         // Add our self to processes that this domain has. Mostly to
         // make it symmetric
         {

            manager::state::Server manager{ strong::server::id::generate()};
            result.manager_id = manager.id;
            manager.alias = "casual-domain-manager";
            manager.path = "casual-domain-manager";
            manager.memberships.push_back( result.group( ".casual.master"));
            manager.note = "responsible for all executables in this domain";

            manager::state::Server::instance_type instance{ common::process::handle()};
            instance.wanted = manager::state::instance::Wanted::running;
            instance.spawnpoint = platform::time::clock::type::now();
            manager.instances.push_back( std::move( instance));

            result.servers.push_back( std::move( manager));
         }

         // add mandatory servers, depending on the "boot mode"
         algorithm::container::append( local::mandatory_servers( result, mode), result.servers);

         // Handle executables
         algorithm::container::append( algorithm::transform( domain.servers, local::transform::executable( result.groups)), result.servers);
         algorithm::container::append( algorithm::transform( domain.executables, local::transform::executable( result.groups)), result.executables);

         log::debug( "result.servers: ", result.servers);

         return result;
      }


      std::vector< manager::state::Executable> alias( 
         const std::vector< casual::configuration::model::domain::Executable>& values, 
         const std::vector< manager::state::Group>& groups)
      {
         Trace trace{ "domain::transform::alias"};

         return algorithm::transform( values, local::transform::executable( groups));
      }

      std::vector< manager::state::Server> alias( 
         const std::vector< casual::configuration::model::domain::Server>& values, 
         const std::vector< manager::state::Group>& groups)
      {
         Trace trace{ "domain::transform::alias"};

         return algorithm::transform( values, local::transform::executable( groups));
      }


      configuration::Model model( const manager::State& state)
      {
         configuration::Model result;

         // handle disabled models for queue, file, and gateway, if any.
         // If a manager is disabled, we use the original configuration for that model.
         {
            auto handle_enabled = []( auto& source, auto& target)
            {
               if( source.enabled.has_value() && ! *source.enabled)
                  target = source;
               else
                  target.enabled = source.enabled;
            };

            handle_enabled( state.configuration.model.queue, result.queue);
            handle_enabled( state.configuration.model.file, result.file);
            handle_enabled( state.configuration.model.gateway, result.gateway);
         }

         const auto reserved_groups = std::array{ 
            state.group( ".casual.master"),
            state.group( ".casual.core"),
            state.group( ".casual.transaction"),
            state.group( ".casual.file"),
            state.group( ".casual.queue"),
            state.group( ".casual.gateway"),
            };

         // .global group is special. We assign it to executables/servers that does not have any other 
         // group membership -> to help with boot order and such.
         // We need to "remove" the .global group when transforming to configuration model.
         // That is, users does not "know" about the .global group directly, and should not see it 
         // in the configuration model.

         auto public_group = [ &reserved_groups, global = state.group( ".global")]( auto id)
         {
            return  id != global && ! algorithm::find( reserved_groups, id);
         };

         auto transform_dependencies = [ &state, &public_group]( auto& ids)
         {
            return algorithm::transform_if( ids, [&state]( auto id)
            {
               return state.group( id).name;
            }, public_group);
         };

         result.system = state.configuration.model.system;

         result.domain.name = common::domain::identity().name;
         result.domain.environment = state.configuration.model.domain.environment;


         result.domain.groups = algorithm::transform_if( state.groups, [&transform_dependencies]( auto& group)
         {
            configuration::model::domain::Group result;
            result.name = group.name;
            result.note = group.note;
            result.enabled = group.enabled;
            result.dependencies = transform_dependencies( group.dependencies);
            return result;
         }, public_group);

         // We filter on reserved group memberships for entities (servers/executables), to exclude
         // entities that we have added our self, like casual-service-manager and such.
         // We don't filter away entities that has '.global' group.
         auto has_not_reserved_membership = [ &reserved_groups]( auto& entity)
         {
            return ! predicate::boolean( algorithm::find_first_of( entity.memberships, reserved_groups));
         };

         result.domain.servers = algorithm::transform_if( state.servers, [ &transform_dependencies]( auto& server)
         {
            configuration::model::domain::Server result;
            result.alias = server.alias;
            result.path = server.path;
            result.arguments = server.arguments;
            result.environment.variables = server.environment.variables;
            result.memberships = transform_dependencies( server.memberships);
            result.instances = server.instances.size();
            result.enabled = server.enabled;
            result.note = server.note;
            result.lifetime.restart = server.restart;

            return result;
         }, has_not_reserved_membership);

         result.domain.executables = algorithm::transform_if( state.executables, [ &transform_dependencies]( auto& executable)
         {
            configuration::model::domain::Executable result;
            result.alias = executable.alias;
            result.path = executable.path;
            result.arguments = executable.arguments;
            result.environment.variables = executable.environment.variables;
            result.memberships = transform_dependencies( executable.memberships);
            result.instances = executable.instances.size();
            result.enabled = executable.enabled;
            result.note = executable.note;
            result.lifetime.restart = executable.restart;

            return result;
         }, has_not_reserved_membership);
         
         return result;
      }

   } // domain::manager::transform
} // casual
