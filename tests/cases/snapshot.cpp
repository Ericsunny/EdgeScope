#include "diagnostics.hpp"
#include <cstdio>
#include <unistd.h>

// Read the same memfd and inode-matched TCP counters as the native agent.
extern "C" void print_snapshot(FILE *output)
{
    auto report=edge::diagnostics::collect(getpid(),getppid());
    std::fputs(report.c_str(),output);
}
