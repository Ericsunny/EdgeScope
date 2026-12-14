#include "camera.hpp"
#include "system.hpp"
#include <limits>
#include <unistd.h>

namespace edge::camera {
namespace {
// Count directory entries only. Do not walk links, fdinfo or smaps.
// The legacy stream uses -1 for missing/empty data, never a partial count.
int64_t descriptors(const string& path) {
    struct Close { void operator()(DIR* d) const { closedir(d); } };
    std::unique_ptr<DIR,Close> dir(opendir(path.c_str()));
    if (!dir) return -1;
    int64_t n=0;
    for (;;) {
        errno=0;
        auto* entry=readdir(dir.get());
        if (!entry) return !errno && n?n:-1;
        if (digits(entry->d_name) && ++n>4096) return -1;
    }
}
} // namespace

V2Metrics v2_metrics(const Files& fs,int recorder) {
    V2Metrics out;
    if (recorder>0) {
        auto path="/proc/"+std::to_string(recorder);
        Task task,check;
        if (task_stat(fs.read(path+"/stat",4096),task) && task.id==recorder) {
            auto count=descriptors(fs.root+path+"/fd");
            if (task_stat(fs.read(path+"/stat",4096),check) &&
                check.id==task.id && check.start==task.start) {
                const long page=sysconf(_SC_PAGESIZE)/1024;
                if (page>0 && task.rss>=0 && task.rss<=std::numeric_limits<int64_t>::max()/page)
                    out.rss_kib=int64_t(task.rss)*page;
                out.fds=count;
            }
        }
    }
    const string thermal="/sys/class/thermal";
    for (const auto& name:fs.list(thermal)) {
        if (name.compare(0,12,"thermal_zone") || !digits(name.substr(12))) continue;
        auto data=trim(fs.read(thermal+"/"+name+"/temp",128));
        int64_t value;
        auto end=data.data()+data.size();
        auto parsed=std::from_chars(data.data(),end,value);
        if (parsed.ec==std::errc{} && parsed.ptr==end &&
            (!out.max_temp_mc || value>*out.max_temp_mc)) out.max_temp_mc=value;
    }
    return out;
}

string supervisor_sample(int owner,uint64_t& instance) {
    Snapshot s{};
    if (!read_v2(owner,s) || (instance && instance!=s.instance)) return {};
    instance=s.instance;
    auto metrics=v2_metrics(Files{},s.recorder);
    return encode_v2(s,monotonic_ns(),metrics);
}
} // namespace edge::camera
