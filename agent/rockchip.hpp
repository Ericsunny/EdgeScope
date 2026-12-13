#pragma once
#include "files.hpp"
#include <map>

namespace edge {
class Rockchip {
    struct Frame {
        uint64_t count, loss;
        string format;
    };
    Files files;
    string soc;
    string compatible;
    int64_t last_ms = -1;
    std::map<string,Frame> previous;
    string clocks() const;
    string paths(int64_t ms);
public:
    explicit Rockchip(Files source = {});
    string platform() const;
    string collect(int64_t ms);
};
} // namespace edge
