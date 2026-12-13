#pragma once
#include "system.hpp"
#include <sys/stat.h>

namespace edge {
// Resolve only a unique supervisor -> recorder -> worker chain in one unit.
// Check the image as well as the role since the worker can be named "exe".
inline int camera_worker(const Files& fs,const string& unit) {
    Options options;
    set_target(options,"unit",unit);
    const string base="/system.slice/"+options.target+"/cgroup.procs";
    for (const auto root:{"/sys/fs/cgroup","/sys/fs/cgroup/systemd"}) {
        std::istringstream group(fs.read(root+base));
        std::map<int,int> parents;
        std::vector<int> workers;
        int pid=0,supervisor=0;
        while (group>>pid) {
            if (pid<1) continue;
            string dir="/proc/"+std::to_string(pid);
            string status=fs.read(dir+"/stat");
            auto pos=status.rfind(')');
            if (pos==string::npos) continue;
            std::istringstream fields(status.substr(pos+1));
            char state;
            int ppid=0;
            if (!(fields>>state>>ppid) || state=='Z') continue;
            parents[pid]=ppid;
            if (trim(fs.read(dir+"/comm"))=="camera_service") {
                if (supervisor && supervisor!=pid) return 0;
                supervisor=pid;
            }
            std::istringstream args(fs.read(dir+"/cmdline"));
            string first,role;
            if (std::getline(args,first,'\0') && std::getline(args,role,'\0') &&
                role=="--selfpath-worker") workers.push_back(pid);
        }
        if (!supervisor) continue;
        if (workers.size()!=1) return 0;
        int worker=workers.front(),recorder=parents.at(worker);
        if (!parents.count(recorder) || parents.at(recorder)!=supervisor) return 0;
        struct stat w{},r{};
        auto exe=[&](int id){return fs.root+"/proc/"+std::to_string(id)+"/exe";};
        if (stat(exe(worker).c_str(),&w) || stat(exe(recorder).c_str(),&r) ||
            w.st_dev!=r.st_dev || w.st_ino!=r.st_ino || w.st_uid!=r.st_uid) return 0;
        return worker;
    }
    return 0;
}
} // namespace edge
