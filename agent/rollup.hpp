#pragma once
#include "files.hpp"
#include <future>
#include <map>

namespace edge {
inline string read_rollup(const Files& files,const string& path,int64_t sampled) {
    int error=0;
    std::istringstream lines(files.read(path+"/smaps_rollup",16384,nullptr,&error));
    string line,key,unit,extra;
    Reading pss,clean,dirty;
    while (std::getline(lines,line)) {
        std::istringstream row(line);
        long long value;
        if (!(row>>key>>value>>unit) || value<0 || unit!="kB" || (row>>extra)) continue;
        if (key=="Pss:") pss=value;
        if (key=="Private_Clean:") clean=value;
        if (key=="Private_Dirty:") dirty=value;
    }
    Object out;
    out.add("sample_ms",std::to_string(sampled));
    out.add("status",quote(pss?"ok":error==EACCES || error==EPERM?"denied":"unavailable"));
    out.add("pss_kib",number(pss));
    out.add("private_kib",number(clean && dirty?Reading(*clean+*dirty):Reading{}));
    return out.str();
}

// At most one outstanding batch. Only explicit one-shot invocations wait
// synchronously. An in-flight batch owns its inputs and joins on shutdown.
class Rollups {
    using Key=std::pair<int,uint64_t>;
    using Rows=std::map<Key,string>;
    std::future<Rows> worker;
    std::vector<Key> targets;
    Rows rows;
    int64_t last=-1;
    bool due=false,failed=false;
    static Rows sample(const Files& files,const std::vector<Key>& targets,int64_t now);
public:
    void begin(int64_t now,int interval);
    string get(const Files& files,int pid,uint64_t start,int64_t now,bool once);
    void launch(const Files& files,int64_t now);
};
} // namespace edge
