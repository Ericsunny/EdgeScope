#pragma once
#include "resources.hpp"
#include "rollup.hpp"
#include <map>

namespace edge {
struct Task {
    int id = 0;
    string name, state;
    uint64_t ticks = 0, start = 0, faults = 0, major = 0;
    long rss = 0;
    int threads = 0;
};
bool task_stat(const string& line, Task& result);
void set_target(Options& options, const string& type, const string& value);

class System {
    using Counters = std::map<string, uint64_t>;
    Options opt;
    Files files;
    DeviceDirectory thermal_nodes,block;
    Counters previous, current;
    Resources resources;
    Rollups rollups;
    int64_t last_ms = -1;
    int64_t thermal_ms=-1;
    string cached_thermal;
    double dt = 0;
    long hz, page_kib;
    Reading delta(const string& key, uint64_t value);
    string cpu(Object& system);
    string memory();
    string thermals();
    string disks();
    string interfaces();
    string processes();
    string activity(const string& path,const string& key,bool thread);
    string describe(const Task& task, const string& path, bool thread);
public:
    std::vector<std::pair<int,uint64_t>> selected;
    explicit System(Options options, Files source = {});
    string collect(int64_t now_ms);
};
} // namespace edge
