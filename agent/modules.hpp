#pragma once
#include "core.hpp"
#include <set>

namespace edge {
inline constexpr auto available_modules="threads,switches,io,fd,pss,devices,clients,tcp,gpu,bsp";

inline Options detailed(Options opt) {
    std::set<string> seen;
    size_t start=0;
    while (start<=opt.modules.size()) {
        auto end=opt.modules.find(',',start);
        const string name=opt.modules.substr(start,end-start);
        if (!seen.insert(name).second) throw std::invalid_argument("duplicate module");
        if (name=="devices") opt.devices=true;
        else if (name=="gpu") opt.gpu_busy=true;
        else if (name=="bsp") opt.bsp=true;
        else if (name=="clients" && opt.camera) opt.camera_detail=true;
        else if (opt.selector.empty()) throw std::invalid_argument("check module name, camera and target");
        else if (name=="tcp") opt.tcp=true;
        else if (name=="threads") opt.threads=true;
        else if (name=="switches") opt.switches=true;
        else if (name=="io") opt.io=true;
        else if (name=="fd") opt.fd_detail=true;
        else if (name=="pss") opt.pss=true;
        else throw std::invalid_argument("unknown or unavailable module");
        if (end==string::npos) break;
        start=end+1;
    }
    return opt;
}
} // namespace edge
