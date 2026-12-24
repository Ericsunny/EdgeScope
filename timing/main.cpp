#include "active.hpp"
#include "version.hpp"
#include "window.hpp"
#include "guard.hpp"
#include "camera.hpp"
#include "worker.hpp"
#include "elf.hpp"
#include "system.hpp"
#include <chrono>
#include <ctime>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <poll.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using namespace edge;
using Clock=std::chrono::steady_clock;
volatile sig_atomic_t stopped=0;
void halt(int) {stopped=1;}
struct Probe {const char *name,*symbol;bool returning,api;};
constexpr Probe hooks[]={
    {"es_prep","rga_scale_to",false,false},{"es_infer","npu_infer",false,false},
    {"es_run","rknn_run",false,true},{"es_ran","rknn_run",true,true},
    {"es_get","rknn_outputs_get",false,true},{"es_got","rknn_outputs_get",true,true},
    {"es_release","rknn_outputs_release",false,true},{"es_end","npu_infer",true,false}
};

bool put(const string& path,string data,bool append=false) {
    int fd=open(path.c_str(),O_WRONLY|O_CLOEXEC|(append?O_APPEND:O_TRUNC));
    if (fd<0) return false;
    data+='\n';
    bool ok=write(fd,data.data(),data.size())==ssize_t(data.size());
    close(fd);
    return ok;
}

// A second process owns cleanup. EOF also fires if the reader is killed.
// Never truncate global event definitions or touch another trace instance.
struct Session {
    string root,dir,group;
    int stream=-1,lease=-1;
    pid_t guard=-1;
    bool clean() const {
        put(dir+"/tracing_on","0");
        put(dir+"/events/enable","0");
        put(dir+"/current_tracer","nop");
        for (int n=0;n<20 && rmdir(dir.c_str()) && errno!=ENOENT;++n) usleep(20000);
        bool ok=access(dir.c_str(),F_OK)!=0;
        for (const auto& h:hooks) {
            string name=group+"/"+h.name;
            if (!access((root+"/events/"+name).c_str(),F_OK) &&
                !put(root+"/uprobe_events","-:"+name,true)) ok=false;
        }
        return ok;
    }
    void start() {
        root=access("/sys/kernel/tracing/instances",F_OK)?"/sys/kernel/debug/tracing":"/sys/kernel/tracing";
        dir=root+"/instances/esXXXXXX";
        if (!mkdtemp(dir.data())) throw std::runtime_error("private tracefs unavailable");
        group=dir.substr(dir.rfind('/')+1);
        if (!access((root+"/events/"+group).c_str(),F_OK)) {
            rmdir(dir.c_str());
            throw std::runtime_error("group collision");
        }
        int p[2];
        if (pipe2(p,O_CLOEXEC)) {rmdir(dir.c_str());throw std::runtime_error("pipe");}
        guard=fork();
        if (!guard) {
            close(p[1]);
            char c;
            while (read(p[0],&c,1)<0 && errno==EINTR) {}
            _exit(clean()?0:1);
        }
        close(p[0]);
        if (guard<0) {close(p[1]);rmdir(dir.c_str());throw std::runtime_error("guard");}
        lease=p[1];
        if (!put(dir+"/tracing_on","0") || !put(dir+"/trace_clock","mono"))
            throw std::runtime_error("monotonic trace clock unavailable");
    }
    bool finish() {
        if (stream>=0) {close(stream);stream=-1;}
        if (lease<0) return true;
        close(lease);lease=-1;
        int status=0;
        pid_t id;
        do {id=waitpid(guard,&status,0);} while (id<0 && errno==EINTR);
        return id==guard && WIFEXITED(status) && !WEXITSTATUS(status);
    }
    ~Session(){if (!finish()) std::cerr<<"cleanup failed for "<<group<<'\n';}

    bool enable(const string& event,const string& filter) const {
        const auto path=dir+"/events/"+event;
        return put(path+"/filter",filter) && put(path+"/enable","1");
    }
    template<class Check>
    void attach(Window& w,const string& proc,const string& api,const Symbols& symbols,Check checkpoint) {
        string pid=std::to_string(w.worker),worker="common_pid == "+pid;
        for (const auto& h:hooks) {
            checkpoint();
            string name=group+"/"+h.name;
            std::ostringstream line;
            line<<(h.returning?"r:":"p:")<<name<<" "<<(h.api?api:proc+"/exe")
                <<":0x"<<std::hex<<symbols.at(h.symbol)<<(h.returning?" result=$retval:s32":"");
            if (!put(root+"/uprobe_events",line.str(),true) || !enable(name,worker))
                throw std::runtime_error("cannot attach "+name);
        }
        checkpoint();
        w.scheduler=enable("sched/sched_switch","prev_pid == "+pid+" || next_pid == "+pid);
        const bool sched=w.scheduler && enable("sched/sched_wakeup","pid == "+pid) &&
            enable("raw_syscalls/sys_exit",worker+" && id == "+std::to_string(SYS_ioctl));
        checkpoint();
        const auto file=dir+"/set_ftrace_filter";
        bool load=put(file,"rga2_dma_flush_range") && put(file,"rga2_irq",true);
        bool npu=sched && put(file,"rknpu_submit_ioctl",true);
        checkpoint();
        if ((load || npu) && put(dir+"/current_tracer","function")) {
            w.driver=npu;
            w.rga=load;
        }
        checkpoint();
        stream=open((dir+"/trace_pipe").c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
        if (stream<0 || !put(dir+"/tracing_on","1")) throw std::runtime_error("trace reader");
    }
};

uint64_t identity(const string& proc) {
    Task task;
    if (!task_stat(Files{}.read(proc+"/stat"),task) || task.state=="Z") return 0;
    return task.start;
}
double cpu_ms() {
    timespec value{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&value)) return -1;
    return value.tv_sec*1000.+value.tv_nsec/1e6;
}
int collect(int pid,int duration,bool piped,const string& unit,bool passive=false) {
    const auto proc="/proc/"+std::to_string(pid);
    const auto start=identity(proc);
    if (!start) throw std::runtime_error("target unavailable");
    Symbols symbols;
    for (const auto& h:hooks) symbols.emplace(h.symbol,0);
    string api=library(proc);
    offsets(proc+"/exe",symbols);
    if (api!=proc+"/exe") offsets(api,symbols);
    for (const auto& pair:symbols) if (!pair.second)
        throw std::runtime_error("symbol unavailable: "+pair.first);
    if (identity(proc)!=start || (!unit.empty() && camera_worker(Files{},unit)!=pid))
        throw std::runtime_error("target changed");

    CameraGuard guard;
    camera::DetailDemand demand;
    unsigned guards=0,overlaps=0;
    auto safe=[&]{
        if (unit.empty()) return true;
        Options o;
        o.basic=o.camera_detail=true;
        set_target(o,"unit",unit);
        const auto row=camera::collect(o,demand);
        CameraChain chain;
        ++guards;
        if (camera_worker(Files{},unit,chain)!=pid)
            return guard.reject(chain.error.empty()?"worker-changed":chain.error);
        if (chain.children) ++overlaps;
        View c{row};
        if (!guard.allow(c)) return false;
        if (c["owner"].value()!=chain.supervisor || c["recorder"].value()!=chain.recorder)
            return guard.reject("chain-mismatch");
        return true;
    };
    if (!safe()) throw std::runtime_error("camera preflight: "+guard.reason);
    if (passive) {
        int checks=1;
        const auto end=Clock::now()+std::chrono::seconds(duration);
        while (!stopped && Clock::now()<end) {
            if (poll(nullptr,0,500)<0 && errno!=EINTR) throw std::runtime_error("poll");
            if (!safe()) throw std::runtime_error("passive safety stop: "+guard.reason);
            ++checks;
        }
        if (stopped) throw std::runtime_error("check interrupted");
        std::cout<<"ready (no trace), checks="<<checks<<" child_checks="<<overlaps<<std::endl;
        return 0;
    }
    Window window(pid);
    Session s;
    auto previous_cpu=cpu_ms();
    const auto started=Clock::now(),deadline=started+std::chrono::seconds(duration);
    auto health=started+std::chrono::milliseconds(500);
    auto checkpoint=[&]{
        pollfd lease{STDIN_FILENO,POLLIN,0};
        if (stopped || Clock::now()>=deadline || (piped && poll(&lease,1,0)!=0))
            throw std::runtime_error("timing cancelled during setup");
        if (Clock::now()>=health) {
            if (!safe()) throw std::runtime_error("camera changed during setup: "+guard.reason);
            health=Clock::now()+std::chrono::milliseconds(500);
        }
    };
    checkpoint();
    s.start();
    s.attach(window,proc,api,symbols,checkpoint);
    checkpoint();
    const auto t0=Clock::now();
    window.setup_ms=std::chrono::duration<double,std::milli>(t0-started).count();
    double current_cpu=cpu_ms();
    if (previous_cpu>=0 && current_cpu>=previous_cpu) window.setup_cpu_ms=current_cpu-previous_cpu;
    previous_cpu=current_cpu;
    auto last=t0,check=t0;
    string pending;
    pollfd fds[]={{s.stream,POLLIN,0},{piped?0:-1,POLLIN,0}};
    while (!stopped) {
        if (poll(fds,2,50)<0 && errno!=EINTR) throw std::runtime_error("poll");
        if (fds[1].revents || stopped) break;
        if (fds[0].revents) {
            char buf[16384];
            auto n=read(s.stream,buf,sizeof buf);
            if (n<=0 && errno!=EAGAIN && errno!=EINTR) throw std::runtime_error("trace ended");
            if (n>0) pending.append(buf,n);
            size_t pos=0,end;
            while ((end=pending.find('\n',pos))!=string::npos) {
                window.read(pending.substr(pos,end-pos));
                pos=end+1;
            }
            pending.erase(0,pos);
            if (pending.size()>65536) throw std::runtime_error("trace line too long");
        }
        if (!unit.empty() && window.sum.loss) throw std::runtime_error("trace loss");
        auto now=Clock::now();
        if (now>=health) {
            if (!safe()) throw std::runtime_error("camera safety stop: "+guard.reason);
            health=now+std::chrono::milliseconds(500);
        }
        if (now>=check) {
            if (identity(proc)!=start) throw std::runtime_error("worker identity changed");
            check=now+std::chrono::milliseconds(200);
        }
        const auto ms=std::chrono::duration<double,std::milli>(now-last).count();
        if (ms>=1000 || now>=deadline) {
            const auto left=std::chrono::duration<double>(deadline-now).count();
            current_cpu=cpu_ms();
            window.helper_cpu_pct=previous_cpu>=0 && current_cpu>=previous_cpu && ms>0 ?
                Reading(100.*(current_cpu-previous_cpu)/ms) : Reading();
            previous_cpu=current_cpu;
            window.guards=guards;
            window.overlaps=overlaps;
            std::cout<<window.report(ms,static_cast<unsigned>(std::max(0.,std::ceil(left))))<<std::endl;
            last=now;
            if (now>=deadline || !std::cout) break;
        }
    }
    if (!s.finish()) throw std::runtime_error("inspect tracefs group "+s.group);
    return 0;
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==2 && (std::string(argv[1])=="--version" || std::string(argv[1])=="-V")) {
        std::cout<<"edgescope-timing "<<edge::version<<"\n"; return 0;
    }
    if ((argc==3 || (argc==5 && std::string(argv[3])=="--seconds")) &&
        std::string(argv[1])=="--check-camera") {
        int pid=edge::camera_worker(edge::Files{},argv[2]);
        if (!pid) throw std::runtime_error("no unique camera worker");
        return collect(pid,argc==3?0:edge::parse_int(argv[4],1,60),false,argv[2],true);
    }
    if ((argc!=5 && argc!=6) || (std::string(argv[1])!="--pid" &&
        std::string(argv[1])!="--camera-unit") ||
        std::string(argv[3])!="--seconds" || (argc==6 && std::string(argv[5])!="--pipe"))
        throw std::invalid_argument("edgescope-timing (--pid PID | --camera-unit UNIT) --seconds 1..60 [--pipe]");
    for (int signo:{SIGTERM,SIGINT,SIGHUP,SIGPIPE}) std::signal(signo,halt);
    edge::ActiveLease activeLease;
    const int duration=edge::parse_int(argv[4],1,60);
    if (std::string(argv[1])=="--pid")
        return collect(edge::parse_int(argv[2],1,2147483647),duration,argc==6,{});
    const int worker=edge::camera_worker(edge::Files{},argv[2]);
    if (!worker) throw std::runtime_error("no unique camera worker");
    return collect(worker,duration,argc==6,argv[2]);
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
#include "active.hpp"
