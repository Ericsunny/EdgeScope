#pragma once
#include "system.hpp"
#include <unistd.h>

namespace edge {
// Keep the legacy command spelling passive. Only a supervisor selector
// requests numeric v2 NDJSON. The normal camera view uses the native panel.
inline Options camera_cli(int argc,char** argv,int first) {
    Options opt;
    opt.watch=opt.camera=opt.basic=true;
    bool legacy=false,journal=false;
    for (int i=first;i<argc;++i) {
        string key=argv[i];
        if (key=="--legacy") { legacy=true; continue; }
        if (key=="--journal-stats") { opt.journal_stats=true; continue; }
        if (key=="--journal") { journal=true; continue; }
        if (key=="--basic") continue;
        if (++i==argc) throw std::invalid_argument("missing camera option value");
        string v=argv[i];
        if (key=="--unit") set_target(opt,"unit",v);
        else if (key=="--supervisor") { set_target(opt,"pid",v); opt.supervisor_v2=true; }
        else if (key=="--interval") opt.interval=parse_int(v,1,60)*1000;
        else if (key=="--count") opt.count=parse_int(v,1,10000000);
        else if (key=="--lang" && (v=="en" || v=="zh")) opt.chinese=v=="zh";
        else throw std::invalid_argument("invalid camera option");
    }
    if (opt.selector.empty()) set_target(opt,"unit","entrance30.service");
    if (legacy && opt.supervisor_v2) throw std::invalid_argument("choose a panel or v2 JSON");
    if (opt.journal_stats && (journal || legacy || opt.supervisor_v2 || opt.interval!=1000 || opt.count))
        throw std::invalid_argument("journal-stats is a one-shot unit query");
    if (journal) {
        if (legacy || opt.supervisor_v2 || opt.count>200 || opt.interval!=1000)
            throw std::invalid_argument("journal requires a unit and at most 200 lines");
        auto n=std::to_string(opt.count?opt.count:20);
        execl("/usr/bin/journalctl","journalctl","--no-pager","-b","-u",opt.target.c_str(),
            "-n",n.c_str(),"-o","short-monotonic",static_cast<char*>(nullptr));
        throw std::runtime_error("journalctl unavailable");
    }
    return opt;
}
} // namespace edge
