#pragma once
#include "core.hpp"
#include <csignal>

namespace edge {
// The server has no terminal or SSH stream. Every viewer, including the
// first, is a client. The last disconnect releases the abstract address.
class Hub {
    int listener;
    std::vector<int> peers;
public:
    explicit Hub(int fd):listener(fd){}
    bool alive();
    void publish(const string& line);
};
using Producer=int (*)(const Options&,Hub*);
int subscribe(const Options&,Producer,volatile std::sig_atomic_t& stopping);
} // namespace edge
