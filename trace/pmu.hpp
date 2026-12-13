#pragma once
#include "core.hpp"
namespace edge {
struct GroupCount {
    uint64_t nr,enabled,running,cycles,instructions;
    bool usable() const { return nr==2 && running && running<=enabled; }
    double scaled(uint64_t count) const { return double(count)*enabled/running; }
    std::string report() const {
        if (!usable()) throw std::runtime_error("PMU group not scheduled");
        Object o;
        o.add("enabled_ns",quote(std::to_string(enabled)));
        o.add("running_ns",quote(std::to_string(running)));
        o.add("cycles",number(scaled(cycles)));
        o.add("instructions",number(scaled(instructions)));
        o.add("ipc",cycles?number(double(instructions)/cycles):"null");
        return o.str();
    }
};
}
