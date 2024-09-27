//! robotkernel module sock_raw sock_raw
/*!
 * author: Robert Burger <robert.burger@dlr.de>
 */

/*
 * This file is part of robotkernel.
 *
 * robotkernel is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * robotkernel is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with robotkernel.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef MODULE_SOCK_RAW__SOCK_RAW_H
#define MODULE_SOCK_RAW__SOCK_RAW_H

#include <list>
#include <string>
#include <stdint.h>
#include <condition_variable>
#include <mutex>

#include "robotkernel/kernel.h"
#include "robotkernel/trigger_base.h"
#include "robotkernel/module_intf.h"
#include "robotkernel/module_base.h"
#include "robotkernel/exceptions.h"

#include "yaml-cpp/yaml.h"

//! module_sock_raw::
namespace module_sock_raw {
#ifdef EMACS
}
#endif

class sock_raw :
    public std::enable_shared_from_this<sock_raw>,
    public robotkernel::module_base,
    public robotkernel::stream
{
    public: 
        int sockfd;
        std::string ifname;
        uint64_t recv_timeout_ns;
        uint16_t protocol;

        int mtu_size;

    public:
        //! construction
        /*!
         * \param node yaml intialization node
         */
        sock_raw(const std::string& name, const YAML::Node& node);

        //! destruction 
        ~sock_raw() {};

        //! second stage init routine
        void init() {};

        //! module trigger callback
        void tick() {};

        //! set module state machine to defined state
        /*!
         * \param state requested state
         * \return success or failure
         */
        int set_state(module_state_t state);

        //! Character stream based data read
        /*!
         * \param[out] buf       Pointer to a buffer which will return data.
         * \param[in] bufsize    Size of data buffer.
         *
         * \return Size of read bytes.
         */
        virtual size_t read(void* buf, size_t bufsize);
        
        //! Character stream based data write
        /*!
         * \param[in] buf       Pointer to a buffer which holds data.
         * \param[in] bufsize   Size of data buffer.
         *
         * \return Size of written bytes.
         */
        virtual size_t write(void* buf, size_t bufsize);
};

//! module_sock_raw::
#ifdef EMACS
{
#endif
};

#endif // MODULE_SOCK_RAW__SOCK_RAW_H

