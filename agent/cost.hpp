#pragma once
#include "core.hpp"
#include <chrono>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

namespace edge {
// Intervals include the preceding serialization and write. Stage clocks
// measure wall time inside sampling only and can include off-CPU waits.
class Cost {
    using Clock=std::chrono::steady_clock;
    int64_t last_ms=-1,cpu_ns=-1,memory_ms=-1;
    Reading rss,peak;
    long page=sysconf(_SC_PAGESIZE);
    Clock::time_point mark;
    Object stages;
public:
    size_t bytes=0;
    unsigned missed=0;
    void begin() {
        stages=Object{};
        mark=Clock::now();
    }
    void stage(const char* name) {
        auto now=Clock::now();
        stages.add(name,number(std::chrono::duration<double,std::micro>(now-mark).count()));
        mark=now;
    }
    string sample(int64_t ms) {
        timespec t{};
        int64_t ns=clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t)?-1:t.tv_sec*1000000000LL+t.tv_nsec;
        Object out;
        out.add("pid",std::to_string(getpid()));
        out.add("cpu_pct",number(last_ms>=0 && ms>last_ms && cpu_ns>=0 && ns>=cpu_ns ?
            Reading((ns-cpu_ns)/10000./(ms-last_ms)) : Reading()));
        out.add("cpu_ns",ns<0?"null":std::to_string(ns));
        out.add("interval_ms",last_ms<0?"null":std::to_string(ms-last_ms));
        last_ms=ms;
        cpu_ns=ns;
        if (memory_ms<0 || ms-memory_ms>=5000) {
            rss.reset();
            if (auto fp=std::fopen("/proc/self/statm","r")) {
                long total,resident;
                if (std::fscanf(fp,"%ld%ld",&total,&resident)==2 && page>0) rss=resident*(page/1024.);
                std::fclose(fp);
            }
            rusage usage{};
            peak=getrusage(RUSAGE_SELF,&usage)?Reading():Reading(usage.ru_maxrss);
            memory_ms=ms;
        }
        out.add("rss_kib",number(rss));
        out.add("hwm_kib",number(peak));
        out.add("previous_bytes",bytes?std::to_string(bytes):"null");
        out.add("overruns",std::to_string(missed));
        out.add("wall_us",stages.str());
        return out.str();
    }
};
} // namespace edge
