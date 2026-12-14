#pragma once
#include "system.hpp"
#include <sys/stat.h>
#include <unistd.h>

namespace edge {
// Explicit fallback only. Never resolve rkcammon through PATH or enable
// its implicit tracing. Old JSON clients depend on v2 numeric timestamps.
inline Options camera_cli(int argc,char** argv,int first) {
    Options opt;
    opt.watch=opt.camera=opt.basic=true;
    bool legacy=false,journal=false,supervisor=false;
    for (int i=first;i<argc;++i) {
        string key=argv[i];
        if (key=="--legacy") { legacy=true; continue; }
        if (key=="--journal") { journal=true; continue; }
        if (key=="--basic") continue;
        if (++i==argc) throw std::invalid_argument("missing camera option value");
        string v=argv[i];
        if (key=="--unit") set_target(opt,"unit",v);
        else if (key=="--supervisor") { set_target(opt,"pid",v); supervisor=true; }
        else if (key=="--interval") opt.interval=parse_int(v,1,60)*1000;
        else if (key=="--count") opt.count=parse_int(v,1,10000000);
        else if (key=="--lang" && (v=="en" || v=="zh")) opt.chinese=v=="zh";
        else throw std::invalid_argument("invalid camera option");
    }
    if (opt.selector.empty()) set_target(opt,"unit","entrance30.service");
    if (journal) {
        if (legacy || supervisor || opt.count>200 || opt.interval!=1000)
            throw std::invalid_argument("journal requires a unit and at most 200 lines");
        auto n=std::to_string(opt.count?opt.count:20);
        execl("/usr/bin/journalctl","journalctl","--no-pager","-b","-u",opt.target.c_str(),
            "-n",n.c_str(),"-o","short-monotonic",static_cast<char*>(nullptr));
        throw std::runtime_error("journalctl unavailable");
    }
    if (legacy || supervisor) {
        constexpr auto path="/usr/local/bin/rkcammon";
        struct stat a{},b{};
        if (stat("/proc/self/exe",&a) || stat(path,&b) || (a.st_dev==b.st_dev && a.st_ino==b.st_ino))
            throw std::runtime_error("separate legacy rkcammon required");
        auto interval=std::to_string(opt.interval/1000),count=std::to_string(opt.count);
        const char* args[]={path,"--basic",supervisor?"--supervisor":"--unit",opt.target.c_str(),
            "--interval",interval.c_str(),opt.count?"--count":nullptr,count.c_str(),nullptr};
        execv(path,const_cast<char* const*>(args));
        throw std::runtime_error("cannot execute legacy rkcammon");
    }
    return opt;
}
} // namespace edge
