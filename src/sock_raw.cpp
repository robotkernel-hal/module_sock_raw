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

MODULE_DEF(module_sock_raw, module_sock_raw::sock_raw)

using namespace std;
using namespace std::placeholders;
using namespace robotkernel;
using namespace robotkernel::helpers;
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
    recv_timeout_ns = get_as<uint64_t>(node, "recv_timeout_ns", 1000000);
    protocol = get_as<uint16_t>(node, "protocol", ETH_P_ALL);
} 

//! State transition from PREOP to INIT
void sock_raw::set_state_preop_2_init() {
    // remove stream device
    remove_device(shared_from_this_as<stream>());

    close(sockfd);
    sockfd = 0;
}

//! State transition from INIT to PREOP
void sock_raw::set_state_init_2_preop() {
    int i, ifindex;
    struct ifreq ifr;

    try_grant_cap_net_raw_init();

    // ====> start receiving measurements
    // create raw socket connection
    sockfd = socket(PF_PACKET, SOCK_RAW, htons(protocol));
    if (sockfd <= 0) {
        throw runtime_error(string_printf("socket error on opening SOCK_RAW: %s\n", strerror(errno)));
    }

#ifdef __linux
    if (fcntl(sockfd, F_SETFL, fcntl(sockfd, F_GETFL, 0) | O_NONBLOCK) == -1) {
		throw runtime_error(string_printf("socker error on setting to non-blocking!"));;
	}

    epfd = epoll_create(1);
    
    struct epoll_event ev;
	ev.events = EPOLLIN;
	ev.data.fd = sockfd;
	if (epoll_ctl(epfd, EPOLL_CTL_ADD, sockfd, &ev) == -1) {
        throw runtime_error(string_printf("epoll error: %s\n", strerror(errno)));
	}
#else
    struct timeval timeout;
    timeout.tv_sec = (recv_timeout_ns / 1000) / 1000000;
    timeout.tv_usec = (recv_timeout_ns / 1000) % 1000000;
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif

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
            throw runtime_error(string_printf("unable to make interface running!\n"));
        }

        std::this_thread::sleep_for(1000ms);
    }
    
    struct packet_mreq mreq = {0};
    mreq.mr_ifindex = ifindex; // Use if_nametoindex("eth0") to get this
    mreq.mr_type = PACKET_MR_PROMISC;

    if (setsockopt(sockfd, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        perror("setsockopt PACKET_ADD_MEMBERSHIP");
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
    add_device(shared_from_this_as<stream>());
}
        
//! Character stream based data read
/*!
 * \param[out] buf       Pointer to a buffer which will return data.
 * \param[in] bufsize    Size of data buffer.
 *
 * \return Size of read bytes.
 */
size_t sock_raw::read(void* buf, size_t bufsize) {
#ifdef __linux
    int i, nfds = epoll_wait(epfd, events, MAX_EVENTS, recv_timeout_ns / 1000000);
    for (i = 0; i < nfds; i++) {
        if (events[i].events & EPOLLIN) {
            ssize_t bytesrx = ::recv(sockfd, buf, bufsize, 0);
            return (size_t)bytesrx;
        }
    }
#else
    struct pollfd pfd;
    pfd.fd = sockfd;
    pfd.events = POLLIN;

    int recv_timeout_ms = recv_timeout_ns / 1000000;
    int activity = poll(&pfd, 1, recv_timeout_ms); // timeout in milliseconds

    if (activity < 0) {
        perror("poll");
        return -1;
    } else if (activity == 0) {
        return 0; // timeout
    }

    if (pfd.revents & POLLIN) {
        ssize_t bytesrx = ::recv(sockfd, buf, bufsize, 0);
        return (size_t)bytesrx;
    }
#endif

    return 0;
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

