//! 
//! Copyright (c) 2015, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!


#include "transaction/manager/action.h"
#include "transaction/manager/handle.h"
#include "transaction/manager/admin/transform.h"
#include "transaction/common.h"

#include "common/process.h"
#include "common/environment.h"
#include "common/environment/normalize.h"
#include "common/event/send.h"
#include "common/communication/instance.h"
#include "common/communication/ipc/flush/send.h"
#include "common/instance.h"
#include "common/algorithm/compare.h"

#include "common/code/raise.h"
#include "common/code/casual.h"


#include <string>

namespace casual
{
   using namespace common;

   namespace transaction::manager::action
   {

      namespace resource::proxy
      {
         namespace scale
         {
            void instances( State& state, state::resource::Proxy& proxy)
            {
               Trace trace{ "transaction:manager::action::resource::proxy::scale::instances"};
               common::log::debug( "update instances for resource: ", proxy);
            
               auto count = proxy.configuration.instances - range::size( proxy.instances);

               if( count > 0)
               {
                  while( count-- > 0)
                  {
                     auto found = algorithm::find( state.system.configuration.resources, proxy.configuration.key);

                     if( ! found)
                        return;

                     try
                     {
                        auto pid = process::spawn(
                           found->server,
                           {
                              "--id", std::to_string( proxy.id.value()),
                           },
                           { common::instance::variable( { proxy.configuration.name, proxy.id.value()})}
                        );

                        proxy.instances.emplace_back( proxy.id, pid);
                     }
                     catch( ...)
                     {
                        common::event::error::send( common::exception::capture().code(), "failed to spawn resource-proxy-instance: " + found->server);
                     }
                  }
               }
               else
               {
                  auto end = std::end( proxy.instances);

                  for( auto& instance : range::make( end + count, end))
                  {
                     switch( instance.state())
                     {
                        using State = decltype( instance.state());

                        case State::spawned:
                        {
                           common::log::debug( "Instance has not register yet. We, kill it...: ", instance);

                           process::lifetime::terminate( { instance.process.pid});
                           instance.state( State::shutdown);
                           break;
                        }
                        case State::shutdown:
                        {
                           common::log::debug( "instance already in shutdown state - ", instance);
                           break;
                        }
                        default:
                        {
                           common::log::debug( "shutdown instance: ", instance);
                           instance.state( State::shutdown);
                           communication::ipc::flush::send( instance.process.ipc, message::shutdown::Request{});
                           break;
                        }
                     }
                  }
               }
            }
         } // scale


         std::vector< admin::model::resource::Proxy> instances( State& state, std::vector< admin::model::scale::resource::proxy::Instances> instances)
         {
            Trace trace{ "transaction::manager::action::resource::proxy::instances"};

            std::vector< admin::model::resource::Proxy> result;

            // Make sure we only update a specific RM one time
            for( auto& directive : algorithm::unique( algorithm::sort( instances)))
            {
               if( auto resource = state.find_resource( directive.name))
               {
                  resource->configuration.instances = directive.instances;
                  scale::instances( state, *resource);
                  result.push_back( admin::transform::resource::proxy( *resource));
               }

               // else:
               // User did not use correct resource-id. We propagate this by not including
               // the resource in the result
      
            }

            return result;
         }

      } // resource::proxy

      auto recover( State& state, std::vector< common::transaction::global::ID> gtrids, admin::model::recover::Directive directive) -> std::vector< common::transaction::global::ID>
      {
         Trace trace{ "transaction::manager::action::recover"};

         using Directive = admin::model::recover::Directive;

         if( common::algorithm::compare::none( directive, Directive::commit, Directive::rollback))
            common::code::raise::error( common::code::casual::invalid_argument, "Invalid recover directive");


         auto start_recovery = [ &state, directive]( const common::transaction::global::ID& gtrid)
         {
            if( auto found = common::algorithm::find( state.transactions, gtrid))
            {
               common::log::debug( "found: ", *found);

               if( found->stage != state::transaction::Stage::involved)
                  return false;

               // The transaction is in the involved stage and can be recovered.
               // we just push the appropriate request (commit or rollback) to the IPC device
               // that will be handled later.

               if( directive == Directive::commit)
               {
                  // we put our self as the sender of the commit request
                  common::message::transaction::commit::Request request{ common::process::handle()};
                  request.trid = found->branches.at( 0).trid;
                  ipc::device().push( request);
               }
               else
               {
                  // we put our self as the sender of the rollback request
                  common::message::transaction::rollback::Request request{ common::process::handle()};
                  request.trid = found->branches.at( 0).trid;
                  ipc::device().push( request);
               }

               return true;
            }
         
            return false;
         };

         return common::algorithm::container::erase_if(
            // make sure we only attempt recovery on unique gtrids
            common::algorithm::container::sort::unique( std::move( gtrids)), 
            common::predicate::negate( start_recovery));
      }
         
   } //transaction::manager::action
} // casual
