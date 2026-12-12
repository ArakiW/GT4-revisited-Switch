// A stub for newlib and libnx, which have no interface enumeration.
//
// The engine uses getifaddrs to find the machine's own IPv4 address (the broadcast
// address of the local network, for LAN play). The Switch's network interface is
// managed by libnx's nifm service, which has no ifaddrs equivalent, so this reports
// the failure honestly: -1 with ENOSYS, rather than an empty list, which would read as
// "this machine has no network card at all".

#pragma once

#include <errno.h>
#include <sys/socket.h>

struct ifaddrs {
    struct ifaddrs* ifa_next;
    char* ifa_name;
    unsigned int ifa_flags;
    struct sockaddr* ifa_addr;
    struct sockaddr* ifa_netmask;
    struct sockaddr* ifa_dstaddr;
    void* ifa_data;
};

static inline int getifaddrs(struct ifaddrs** list) {
    if (list) *list = (struct ifaddrs*)0;
    errno = ENOSYS;
    return -1;
}

static inline void freeifaddrs(struct ifaddrs* list) { (void)list; }
