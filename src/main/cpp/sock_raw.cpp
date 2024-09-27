//! robotkernel module sock_raw sock_raw
/*!
 * author: Robert Burger
 *
 * $Id$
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

#include "sock_raw.h"
#include <net/if.h> 
#include <arpa/inet.h>
#include <net/ethernet.h> 
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <linux/if_packet.h>
#include <sys/mman.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

#include <libosal/osal.h>
#include <libosal/timer.h>

MODULE_DEF(module_sock_raw, module_sock_raw::sock_raw)

using namespace std;
using namespace std::placeholders;
using namespace robotkernel;
using namespace string_util;
using namespace module_sock_raw;
        
// this need the grant_cap_net_raw kernel module 
// see https://gitlab.com/fastflo/open_ethercat
#define GRANT_CAP_NET_RAW_PROCFS "/proc/grant_cap_net_raw"

static int try_grant_cap_net_raw_init(void) {
    int ret = 0;

    if (access(GRANT_CAP_NET_RAW_PROCFS, R_OK) != 0) {
        // does probably not exist or is not readable
    } else {
        int fd = open(GRANT_CAP_NET_RAW_PROCFS, O_RDONLY);
        if (fd == -1) {
            printf("error opening %s: %s\n", 
                    GRANT_CAP_NET_RAW_PROCFS, strerror(errno));
            ret = -1;
        } else {
            char buffer[1024];
            int n = read(fd, buffer, 1024);
            close(fd);
            if ((n <= 0) || (strncmp(buffer, "OK", 2) != 0)) {
                ret = -1;
            }
        }
    }

    return ret;
}

//! construction
/*!
 * \param node yaml intialization node
 */
sock_raw::sock_raw(const std::string& name, const YAML::Node& node) :
    module_base("module_sock_raw", name, node),
    stream(name, "sock_raw")
{
    ifname = get_as<string>(node, "ifname");
    recv_timeout_ns = get_as<uint64_t>(node, "recv_timeout_ns");
    protocol = get_as<uint16_t>(node, "protocol", ETH_P_ALL);
} 

//! set module state machine to defined state
/*!
 * \param state requested state
 * \return success or failure
 */
int sock_raw::set_state(module_state_t state) {
    kernel& k = *kernel::get_instance();

    log(info, "setting state from %s to %s\n", 
            state_to_string(this->state), state_to_string(state));

    // get transition
    uint32_t transition = GEN_STATE(this->state, state);

    switch (transition) {
        case op_2_safeop:
        case op_2_preop:
        case op_2_init:
        case op_2_boot:
            // ====> stop sending commands
            if (state == module_state_safeop)
                break;
        case safeop_2_preop:
        case safeop_2_init:
        case safeop_2_boot:
            // ====> stop receiving measurements
            // remove stream device
            k.remove_device(static_pointer_cast<stream>(shared_from_this()));

            close(sockfd);
            sockfd = 0;

            if (state == module_state_preop)
                break;
        case preop_2_init:
        case preop_2_boot:
            // ====> deinit devices
        case init_2_init:
            // ====> re-/open sock_raw device
            if (state == module_state_init)
                break;
        case init_2_boot:
            break;
        case boot_2_init:
        case boot_2_preop:
        case boot_2_safeop:
        case boot_2_op:
            // ====> re-/open sock_raw device
            if (state == module_state_init)
                break;
        case init_2_op:
        case init_2_safeop:
        case init_2_preop: {
            // ====> initial devices            
            if (state == module_state_preop)
                break;
        }
        case preop_2_op:
        case preop_2_safeop: {
            int i, ifindex;
            struct ifreq ifr;

            try_grant_cap_net_raw_init();

            // ====> start receiving measurements
            // create raw socket connection
            sockfd = socket(PF_PACKET, SOCK_RAW, htons(protocol));
            if (sockfd <= 0) {
                throw str_exception("socket error on opening SOCK_RAW: %s\n", strerror(errno));
            }

            // set timeouts
            struct timeval timeout;
            timeout.tv_sec = recv_timeout_ns / 1000000000;
            timeout.tv_usec = recv_timeout_ns % 1000000000;
            setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
            setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

            // do not route our frames
            i = 1;
            setsockopt(sockfd, SOL_SOCKET, SO_DONTROUTE, &i, sizeof(i));

            // attach to out network interface
            (void)strcpy(ifr.ifr_name, ifname.c_str());
            ioctl(sockfd, SIOCGIFINDEX, &ifr);
            ifindex = ifr.ifr_ifindex;
            (void)strcpy(ifr.ifr_name, ifname.c_str());
            ifr.ifr_flags = 0;
            ioctl(sockfd, SIOCGIFFLAGS, &ifr);

            bool iff_running = (ifr.ifr_flags & IFF_RUNNING) != 0;
            ifr.ifr_flags = ifr.ifr_flags | IFF_PROMISC | IFF_BROADCAST | IFF_UP;
            ioctl(sockfd, SIOCSIFFLAGS, &ifr);

            int wait_sec = 10;
            while (!iff_running) {
                ioctl(sockfd, SIOCGIFFLAGS, &ifr);
                iff_running = (ifr.ifr_flags & IFF_RUNNING) != 0;
                if (iff_running) {
                    log(info, "interface %s is RUNNING now, wait additional 2 sec for link to be established!\n", ifname.c_str());
                    sleep(2);
                    break;
                } else {
                    log(info, "interface %s is not RUNNING, waiting ...\n", ifname.c_str());
                }

                if (--wait_sec == 0) {
                    throw str_exception("unable to make interface running!\n");
                }

                std::this_thread::sleep_for(1000ms);
            }

            log(info, "binding raw socket to %s\n", ifname.c_str());

            (void)memset(&ifr, 0, sizeof(ifr));
            (void)strncpy(ifr.ifr_name, ifname.c_str(), IFNAMSIZ);
            ioctl(sockfd, SIOCGIFMTU, &ifr);
            mtu_size = ifr.ifr_mtu;
            log(info, "got mtu size %d\n", mtu_size);

            // bind socket to protocol, in this case RAW EtherCAT */
            struct sockaddr_ll sll;
            (void)memset(&sll, 0, sizeof(sll));
            sll.sll_family = AF_PACKET;
            sll.sll_ifindex = ifindex;
            sll.sll_protocol = htons(protocol);
            bind(sockfd, (struct sockaddr *) &sll, sizeof(sll));

            // add stream device
            k.add_device(static_pointer_cast<stream>(shared_from_this()));

            if (state == module_state_safeop)
                break;
        }
        case safeop_2_op:
            // ====> start sending commands
            break;
        case op_2_op:
        case safeop_2_safeop:
        case preop_2_preop:
            // ====> do nothing
            break;
        default:
            break;
    }

    return (this->state = state);
}
        
//! Character stream based data read
/*!
 * \param[out] buf       Pointer to a buffer which will return data.
 * \param[in] bufsize    Size of data buffer.
 *
 * \return Size of read bytes.
 */
size_t sock_raw::read(void* buf, size_t bufsize) {
    ssize_t bytesrx = ::recv(sockfd, buf, bufsize, 0);
    return (size_t)bytesrx;
}

//! Character stream based data write
/*!
 * \param[in] buf       Pointer to a buffer which holds data.
 * \param[in] bufsize   Size of data buffer.
 *
 * \return Size of written bytes.
 */
size_t sock_raw::write(void* buf, size_t bufsize) {
    ssize_t bytestx = ::send(sockfd, buf, bufsize, 0);
    return (size_t)bytestx;
}

