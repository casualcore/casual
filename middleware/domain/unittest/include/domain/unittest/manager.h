//!
//! Copyright (c) 2019, The casual project
//!
//! This software is licensed under the MIT license, https://opensource.org/licenses/MIT
//!

#pragma once

#include "common/process.h"
#include "common/pimpl.h"
#include "common/algorithm/container.h"


#include <vector>
#include <string>

namespace casual
{
   namespace domain::unittest
   {

      struct Manager 
      {
         enum struct Mode
         {
            bare,
            full,
         };

         //! Create and manage a domain manager for unittesting
         //! @param configuration [0..*] YAML content configuration for the domain manager
         Manager( std::vector< std::string_view> configuration, Mode mode = Mode::bare);
         ~Manager();

         Manager( Manager&&) noexcept;
         Manager& operator = ( Manager&&) noexcept;

         const common::process::Handle& handle() const noexcept;
         
         //! Perform an asynchronous shutdown -> does not block until the domain is down.
         //! dtor will clean up the remaining stuff.
         //! Only useful if one wants to interact with a domain in the shutdown phase, should
         // not be used otherwise.
         void async_shutdown();
         
         //! tries to "activate" the domain, i.e. resets environment variables and such
         //! only useful if more than one instance is used
         void activate();

         friend std::ostream& operator << ( std::ostream& out, const Manager& value);

      private:
         struct Implementation;
         common::move::Pimpl< Implementation> m_implementation;
      };

      template< typename... Cs>
      [[nodiscard]] auto manager( Cs&&... configurations)
      {
         return Manager{ common::algorithm::container::emplace::initialize< std::vector< std::string_view>>( std::forward< Cs>( configurations)...)};
      }

      namespace full
      {
         //! Create and manage a domain manager in full mode for unittesting,
         //!  _full mode_ is the opposite of _bare mode_ and will start the domain manager with as users 
         //!  specified in the configuration.
         template< typename... Cs>
         [[nodiscard]] auto manager( Cs&&... configurations)
         {
            return Manager{ common::algorithm::container::emplace::initialize< std::vector< std::string_view>>( std::forward< Cs>( configurations)...), Manager::Mode::full};
         }
      } // full

   } // domain::unittest
} // casual