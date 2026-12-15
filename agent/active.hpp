#pragma once
#include <sys/socket.h>
#include <sys/un.h>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <unistd.h>

namespace edge {
// Linux abstract name, private to this network namespace. No stale lock file
// on a crash. Only intrusive helpers participate, never the basic collector.
struct ActiveLease {
    int fd;
    ActiveLease():fd(socket(AF_UNIX,SOCK_DGRAM|SOCK_CLOEXEC,0)) {
        sockaddr_un a{};
        a.sun_family=AF_UNIX;
        constexpr char name[]="edgescope.active.v1";
        std::memcpy(a.sun_path+1,name,sizeof name-1);
        if (fd<0 || bind(fd,reinterpret_cast<sockaddr*>(&a),offsetof(sockaddr_un,sun_path)+sizeof name)) {
            if (fd>=0) close(fd);
            throw std::runtime_error("active helper busy or lease unavailable");
        }
    }
    ActiveLease(const ActiveLease&)=delete;
    ~ActiveLease(){close(fd);}
};
} // namespace edge
