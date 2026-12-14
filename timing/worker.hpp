#pragma once
#include "system.hpp"
#include <sys/stat.h>

namespace edge {
struct CameraChain {
    int supervisor=0,recorder=0,worker=0;
    unsigned children=0;
    string error;
    int reject(const char* why) { error=why; return 0; }
};

// A scanner fork can inherit the supervisor's comm. Resolve ancestry after
// collecting all rows. Neither cgroup enumeration order nor comm alone
// identifies the owner. A second root or an extra worker is ambiguous.
inline int camera_worker(const Files& fs,const string& unit,CameraChain& out) {
    out={};
    Options options;
    set_target(options,"unit",unit);
    const string base="/system.slice/"+options.target+"/cgroup.procs";
    for (const auto root:{"/sys/fs/cgroup","/sys/fs/cgroup/systemd"}) {
        bool clipped=false;
        std::istringstream group(fs.read(root+base,65536,&clipped));
        if (clipped) return out.reject("group-truncated");
        std::map<int,int> parents;
        std::vector<int> workers,supervisors;
        int pid=0;
        unsigned inspected=0;
        while (group>>pid) {
            if (++inspected>4096) return out.reject("group-truncated");
            if (pid<1 || parents.count(pid)) continue;
            string dir="/proc/"+std::to_string(pid);
            string status=fs.read(dir+"/stat");
            auto pos=status.rfind(')');
            if (pos==string::npos) continue;
            std::istringstream fields(status.substr(pos+1));
            char state;
            int ppid=0;
            if (!(fields>>state>>ppid) || state=='Z') continue;
            parents[pid]=ppid;
            if (trim(fs.read(dir+"/comm"))=="camera_service") supervisors.push_back(pid);
            std::istringstream args(fs.read(dir+"/cmdline"));
            string first,role;
            if (std::getline(args,first,'\0') && std::getline(args,role,'\0') &&
                role=="--selfpath-worker") workers.push_back(pid);
        }
        if (supervisors.empty()) continue;
        if (workers.size()!=1) return out.reject("worker-count");
        out.worker=workers.front();
        out.recorder=parents.at(out.worker);
        if (!parents.count(out.recorder)) return out.reject("worker-parent");
        out.supervisor=parents.at(out.recorder);
        bool found=false;
        for (int id:supervisors) {
            if (id==out.supervisor) found=true;
            else if (parents.at(id)==out.supervisor && id!=out.recorder && id!=out.worker)
                ++out.children;
            else return out.reject("supervisor-ambiguous");
        }
        if (!found || out.worker==out.supervisor || out.recorder==out.supervisor)
            return out.reject("supervisor-parent");
        struct stat w{},r{};
        auto exe=[&](int id){return fs.root+"/proc/"+std::to_string(id)+"/exe";};
        if (stat(exe(out.worker).c_str(),&w) || stat(exe(out.recorder).c_str(),&r) ||
            w.st_dev!=r.st_dev || w.st_ino!=r.st_ino || w.st_uid!=r.st_uid)
            return out.reject("worker-image");
        return out.worker;
    }
    return out.reject("no-supervisor");
}
inline int camera_worker(const Files& fs,const string& unit) {
    CameraChain chain;
    return camera_worker(fs,unit,chain);
}
} // namespace edge
