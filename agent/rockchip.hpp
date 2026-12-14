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
    DeviceDirectory devfreq,isp_nodes;
    string soc;
    string compatible;
    int64_t last_ms = -1;
    std::map<string,Frame> previous;
    string clocks(int64_t ms,bool gpu_busy);
    string paths(int64_t ms);
public:
    explicit Rockchip(Files source = {});
    string platform() const;
    string collect(int64_t ms,bool gpu_busy=false,bool basic=false);
};
} // namespace edge
