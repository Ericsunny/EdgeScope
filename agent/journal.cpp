#include "journal.hpp"
#include "camera.hpp"
#include "system.hpp"
#include "view.hpp"
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>

namespace edge {
void Journal::parse(const string& line) {
    double t;
    auto end=line.find("]: ");
    auto start=line.rfind('[',end);
    if (pid<=0 || end==string::npos || start==string::npos ||
        line.substr(start+1,end-start-1)!=std::to_string(pid) ||
        std::sscanf(line.c_str(),"[ %lf]",&t)!=1 || !std::isfinite(t) || t<birth) return;
    auto msg=line.c_str()+end+3;
    unsigned long long in;
    unsigned elapsed,yes,n;
    if (std::sscanf(msg,"rtsp-ring: in=%llu",&in)==1 && t>ring) {
        double dt=t-ring;
        fps=ring>=0 && dt>=1 && dt<=12 && in>=frames?Reading((in-frames)/dt):Reading{};
        ring=t;
        frames=in;
    } else if (std::sscanf(msg,">>> 检测统计 %us: 命中 %u/%u",&elapsed,&yes,&n)==3 &&
               t>detect && yes<=n) {
        double dt=t-detect;
        hits=detect>=0 && dt>=3 && dt<=7 && elapsed>runtime && elapsed-runtime>=3 &&
             elapsed-runtime<=7 && n?Reading(100.*yes/n):Reading{};
        runtime=elapsed;
        detect=t;
    }
}

string Journal::report(double now,const string& error) const {
    Object o;
    o.add("schema",quote("edgescope-journal/1"));
    auto field=[&](string key,double t,Reading v,double limit) {
        bool valid=error.empty() && t>=0 && t<=now;
        bool fresh=valid && now-t<=limit;
        o.add(key+"_status",quote(!error.empty()?error:!valid?"missing":!fresh?"stale":v?"ok":"no_interval"));
        o.add(key+"_age_ms",valid?number((now-t)*1000):"null");
        o.add(key,fresh?number(v):"null");
    };
    field("ring_fps",ring,fps,12);
    field("hit_pct",detect,hits,7);
    return o.str();
}

// A separate one-shot command. No journal process or tail in any sampling mode.
string journal_stats(const Options& opt) {
    camera::DetailDemand demand;
    auto before=camera::collect(opt,demand);
    int pid=View{before}["recorder"].value();
    string path="/proc/"+std::to_string(pid)+"/stat";
    Task task;
    auto hz=sysconf(_SC_CLK_TCK);
    if (pid<=0 || hz<=0 || !task_stat(Files{}.read(path),task)) return Journal(0,0).report(0,"no_recorder");
    Journal j(pid,double(task.start)/hz);
    int fds[2];
    if (pipe2(fds,O_CLOEXEC)) return j.report(0,"unavailable");
    auto child=fork();
    if (child==0) {
        if (dup2(fds[1],STDOUT_FILENO)<0) _exit(126);
        execl("/usr/bin/journalctl","journalctl","--no-pager","-b","-u",opt.target.c_str(),
            "-n","100","-o","short-monotonic",static_cast<char*>(nullptr));
        _exit(127);
    }
    close(fds[1]);
    string data;
    auto until=camera::monotonic_ns()+1500000000;
    bool success=false;
    while (child>0) {
        auto now=camera::monotonic_ns();
        pollfd fd{fds[0],POLLIN,0};
        if (now>=until || poll(&fd,1,(until-now)/1000000)<=0) break;
        char buf[4096];
        auto n=read(fds[0],buf,sizeof buf);
        if (n==0) {success=true; break;}
        if (n<0 || data.size()+n>128*1024) break;
        data.append(buf,n);
    }
    close(fds[0]);
    if (child<0) return j.report(0,"unavailable");
    if (!success) kill(child,SIGKILL);
    int status=0;
    pid_t reaped;
    do {reaped=waitpid(child,&status,0);} while (reaped<0 && errno==EINTR);
    if (!success || reaped!=child || !WIFEXITED(status) || WEXITSTATUS(status)) return j.report(0,"unavailable");
    auto after=camera::collect(opt,demand);
    Task check;
    if (View{after}["instance"].text()!=View{before}["instance"].text() ||
        View{after}["recorder"].value()!=pid || !task_stat(Files{}.read(path),check) ||
        check.start!=task.start) return j.report(0,"changed");
    std::istringstream lines(data);
    string line;
    while (std::getline(lines,line)) j.parse(line);
    return j.report(camera::monotonic_ns()/1e9);
}
} // namespace edge
