#pragma once
#include <string>
#include <arpa/inet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstring>

namespace android::netdevice {
inline bool up(const std::string& ifname) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    struct ifreq ifr{};
    std::strncpy(ifr.ifr_name, ifname.c_str(), IFNAMSIZ - 1);
    bool ok = (ioctl(fd, SIOCGIFFLAGS, &ifr) == 0);
    if (ok) {
        ifr.ifr_flags |= IFF_UP | IFF_RUNNING;
        ok = (ioctl(fd, SIOCSIFFLAGS, &ifr) == 0);
    }
    close(fd);
    return ok;
}
inline bool down(const std::string& ifname) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    struct ifreq ifr{};
    std::strncpy(ifr.ifr_name, ifname.c_str(), IFNAMSIZ - 1);
    bool ok = (ioctl(fd, SIOCGIFFLAGS, &ifr) == 0);
    if (ok) {
        ifr.ifr_flags &= ~IFF_UP;
        ok = (ioctl(fd, SIOCSIFFLAGS, &ifr) == 0);
    }
    close(fd);
    return ok;
}
inline bool setAddr4(const std::string& ifname, const std::string& addr, int prefix) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    struct ifreq ifr{};
    std::strncpy(ifr.ifr_name, ifname.c_str(), IFNAMSIZ - 1);
    auto* sin = reinterpret_cast<struct sockaddr_in*>(&ifr.ifr_addr);
    sin->sin_family = AF_INET;
    if (inet_pton(AF_INET, addr.c_str(), &sin->sin_addr) != 1 || ioctl(fd, SIOCSIFADDR, &ifr) != 0) {
        close(fd);
        return false;
    }
    uint32_t mask = prefix == 0 ? 0 : (~0U << (32 - prefix));
    sin->sin_addr.s_addr = htonl(mask);
    bool ok = (ioctl(fd, SIOCSIFNETMASK, &ifr) == 0);
    close(fd);
    return ok;
}
}  // namespace android::netdevice
