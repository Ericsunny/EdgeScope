#include "diagnostics.hpp"
#ifdef EDGESCOPE_TCP
#include "tcp.hpp"
#include "system.hpp"
#include <chrono>
#endif
#include <cstdio>
#include <unistd.h>

// Read the same memfd and inode-matched TCP counters as the native agent.
extern "C" void print_snapshot(FILE *output)
{
#ifdef EDGESCOPE_TCP
    static edge::tcp::Sampler sampler;
    edge::Task t;
    if (!edge::task_stat(edge::Files{}.read("/proc/self/stat"),t)) std::abort();
    auto report=edge::diagnostics::collect(getpid(),getppid(),&sampler.links);
    auto now=std::chrono::steady_clock::now().time_since_epoch();
    auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
    report+=",\"tcp\":"+sampler.sample({{t.id,t.start}},ms,100);
#else
    auto report=edge::diagnostics::collect(getpid(),getppid());
#endif
    std::fputs(report.c_str(),output);
}
