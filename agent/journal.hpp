#pragma once
#include "core.hpp"

namespace edge {
struct Journal {
    int pid;
    double birth;
    double ring=-1,detect=-1;
    unsigned long long frames=0;
    unsigned runtime=0;
    Reading fps,hits;
    Journal(int recorder,double since):pid(recorder),birth(since){}
    void parse(const string& line);
    string report(double now,const string& error="") const;
};
string journal_stats(const Options&);
} // namespace edge
