// A per-task perf ring owns the subscription. No global tracefs configuration.
#include "active.hpp"
#include "version.hpp"
#include "system.hpp"
#include "pmu.hpp"
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <linux/perf_event.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <system_error>
#include <unistd.h>

namespace {
using namespace edge;
using namespace std::chrono;
using Clock = steady_clock;
volatile sig_atomic_t halted = 0;
void stop(int) { halted = 1; }
void error(const char* action) {
    throw std::system_error(errno, std::generic_category(), action);
}

struct Identity {
    int pid, tid;
    uint64_t start;
    string path;
    bool current() const {
        Task t;
        return task_stat(Files{}.read(path+"/stat"),t) && t.id==tid &&
               t.start==start && t.state!="Z" && t.state!="X";
    }
};

std::vector<Identity> select_tasks(const string& type, int id) {
    Files fs;
    const string base="/proc/"+std::to_string(id);
    int pid=0;
    std::istringstream status(fs.read(base+"/status"));
    string line;
    while (std::getline(status,line))
        if (!line.compare(0,5,"Tgid:")) pid=parse_int(trim(line.substr(5)),1,2147483647);
    if (!pid || (type=="--pid" && pid!=id) || pid==getpid())
        throw std::runtime_error("invalid or absent target");
    string root="/proc/"+std::to_string(pid)+"/task/";
    auto names=type=="--pid" ? fs.list(root) : std::vector<string>{std::to_string(id)};
    std::vector<Identity> tasks;
    for (const auto& name:names) {
        Task t;
        if (!digits(name) || !task_stat(fs.read(root+name+"/stat"),t)) continue;
        tasks.push_back({pid,t.id,t.start,root+name});
    }
    if (tasks.empty() || tasks.size()>64) throw std::runtime_error("expected 1..64 target threads");
    return tasks;
}

struct Counters {
    Identity task;
    int leader=-1, member=-1;
    explicit Counters(Identity id):task(std::move(id)) {}
    Counters(const Counters&)=delete;
    ~Counters(){
        if(member>=0) close(member);
        if(leader>=0) close(leader);
    }
    int attach(uint64_t config) const {
        perf_event_attr a{};
        a.size=sizeof a;
        a.type=PERF_TYPE_HARDWARE;
        a.config=config;
        a.exclude_kernel=a.exclude_hv=1;
        a.disabled=leader<0;
        a.read_format=PERF_FORMAT_GROUP|PERF_FORMAT_TOTAL_TIME_ENABLED|PERF_FORMAT_TOTAL_TIME_RUNNING;
        auto fd=syscall(SYS_perf_event_open,&a,task.tid,-1,leader,PERF_FLAG_FD_CLOEXEC);
        if(fd<0) error("PMU unavailable");
        return int(fd);
    }
    void setup(){
        leader=attach(PERF_COUNT_HW_CPU_CYCLES);
        member=attach(PERF_COUNT_HW_INSTRUCTIONS);
        if(!task.current()) throw std::runtime_error("PMU task changed");
    }
    void toggle(bool on){
        if(ioctl(leader,on?PERF_EVENT_IOC_ENABLE:PERF_EVENT_IOC_DISABLE,PERF_IOC_FLAG_GROUP))
            error("PMU group control");
    }
    string result(){
        GroupCount g{};
        if(!task.current() || read(leader,&g,sizeof g)!=ssize_t(sizeof g))
            throw std::runtime_error("PMU target exited or short group read");
        Object row;
        row.add("schema",quote("edgescope/pmu/1"));
        row.add("pid",std::to_string(task.pid));
        row.add("tid",std::to_string(task.tid));
        row.add("start_ticks",quote(std::to_string(task.start)));
        row.add("user",g.report());
        return row.str();
    }
};

int pmu(const string& type,int id,int ms){
    std::vector<std::unique_ptr<Counters>> groups;
    for(auto& task:select_tasks(type,id)){
        groups.push_back(std::make_unique<Counters>(task));
        groups.back()->setup();
    }
    for(auto& group:groups) group->toggle(true);
    if(poll(nullptr,0,ms)<0 && errno!=EINTR)error("PMU wait");
    for(auto& group:groups) group->toggle(false);
    if(halted) return 1;
    string result;
    for(auto& group:groups) result+=group->result()+"\n";
    std::cout<<result;
    return std::cout?0:1;
}

struct Event {
    uint32_t pid, tid;
    uint64_t time;
    uint32_t cpu, reserved;
};
static_assert(sizeof(Event)==24,"sample_id_all layout");

struct Ring {
    Identity task;
    int fd=-1;
    perf_event_mmap_page* meta=nullptr;
    size_t bytes=0;
    uint64_t count=0, lost=0;
    explicit Ring(Identity id): task(std::move(id)) {}
    Ring(const Ring&)=delete;
    Ring& operator=(const Ring&)=delete;
    ~Ring() {
        if (meta) munmap(meta,bytes);
        if (fd>=0) close(fd);
    }
    void attach() {
        if (!task.current()) throw std::runtime_error("target changed before attach");
        perf_event_attr attr{};
        attr.size=sizeof(attr);
        attr.type=PERF_TYPE_SOFTWARE;
        attr.config=PERF_COUNT_SW_DUMMY;
        attr.context_switch=attr.disabled=attr.sample_id_all=attr.use_clockid=1;
        attr.clockid=CLOCK_MONOTONIC;
        attr.sample_type=PERF_SAMPLE_TID|PERF_SAMPLE_TIME|PERF_SAMPLE_CPU;
        attr.watermark=1;
        attr.wakeup_watermark=1;
        fd=syscall(SYS_perf_event_open,&attr,task.tid,-1,-1,PERF_FLAG_FD_CLOEXEC);
        if (fd<0) error("perf_event_open (check task access and perf permissions)");
        long page=sysconf(_SC_PAGESIZE);
        if (page<=0) throw std::runtime_error("invalid page size");
        bytes=5*size_t(page);
        void* ptr=mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if (ptr==MAP_FAILED) error("map perf buffer");
        meta=static_cast<perf_event_mmap_page*>(ptr);
        if (meta->data_size!=4*size_t(page) || meta->data_offset!=size_t(page))
            throw std::runtime_error("unsupported perf ring layout");
        if (!task.current()) throw std::runtime_error("target changed during attach");
    }
    void copy(uint64_t pos,void* out,size_t n) const {
        const char* data=reinterpret_cast<const char*>(meta)+meta->data_offset;
        size_t size=meta->data_size, offset=pos%size, first=std::min(n,size-offset);
        std::memcpy(out,data+offset,first);
        if (first<n) std::memcpy(static_cast<char*>(out)+first,data,n-first);
    }
    void drain() {
        // The kernel publishes complete records before advancing data_head.
        uint64_t head=__atomic_load_n(&meta->data_head,__ATOMIC_ACQUIRE);
        uint64_t tail=meta->data_tail;
        if (head-tail>meta->data_size) throw std::runtime_error("perf ring overrun");
        while (tail<head) {
            perf_event_header h{};
            copy(tail,&h,sizeof(h));
            if (h.size<sizeof(h) || h.size>head-tail) throw std::runtime_error("invalid perf record");
            if (h.type==PERF_RECORD_LOST && h.size>=sizeof(h)+16) {
                uint64_t n=0;
                copy(tail+sizeof(h)+8,&n,8);
                lost+=n;
            } else if (h.type==PERF_RECORD_SWITCH) {
                if (h.size!=sizeof(h)+sizeof(Event)) throw std::runtime_error("bad switch payload");
                Event e{};
                copy(tail+sizeof(h),&e,sizeof(e));
                if (int(e.pid)!=task.pid || int(e.tid)!=task.tid)
                    throw std::runtime_error("unexpected task identity");
                const bool out=h.misc&PERF_RECORD_MISC_SWITCH_OUT;
                std::cout<<"{\"schema\":\"edgescope/switch/1\",\"pid\":"<<e.pid
                         <<",\"tid\":"<<e.tid<<",\"start_ticks\":\""<<task.start
                         <<"\",\"mono_ns\":\""<<e.time<<"\",\"cpu\":"<<e.cpu
                         <<",\"direction\":\""<<(out?"out":"in")<<"\",\"preempted\":"
                         <<((h.misc&(1u<<14))?"true":"false")<<",\"lost\":"<<lost<<"}\n";
                ++count;
            }
            tail+=h.size;
        }
        __atomic_store_n(&meta->data_tail,tail,__ATOMIC_RELEASE);
    }
};

int trace(const string& type,int id,int ms) {
    std::vector<std::unique_ptr<Ring>> rings;
    std::vector<pollfd> polls;
    for (auto& task:select_tasks(type,id)) {
        rings.emplace_back(std::make_unique<Ring>(task));
        auto& r=*rings.back();
        r.attach();
        polls.push_back({r.fd,POLLIN,0});
    }
    const auto deadline=Clock::now()+milliseconds(ms);
    for (auto& r:rings)
        if (ioctl(r->fd,PERF_EVENT_IOC_ENABLE,0)<0) error("enable perf");
    string reason="timeout";
    while (!halted && std::cout) {
        auto left=ceil<milliseconds>(deadline-Clock::now()).count();
        if (left<=0) break;
        int rc=poll(polls.data(),polls.size(),int(std::min<int64_t>(left,100)));
        if (rc<0 && errno==EINTR) continue;
        if (rc<0) error("poll perf");
        bool active=false;
        for (size_t i=0;i<rings.size();++i) {
            auto& p=polls[i];
            if (p.fd<0) continue;
            if (p.revents&(POLLNVAL|POLLERR)) throw std::runtime_error("perf poll error");
            if (p.revents) rings[i]->drain();
            if ((p.revents&POLLHUP) || (!rc && !rings[i]->task.current())) p.fd=-1;
            else active=true;
        }
        std::cout.flush();
        if (!active) {reason="target_exit";break;}
    }
    uint64_t n=0, lost=0;
    for (auto& r:rings) {
        if (ioctl(r->fd,PERF_EVENT_IOC_DISABLE,0)<0 && errno!=ESRCH) error("disable perf");
        r->drain();
        n+=r->count;
        lost+=r->lost;
    }
    if (halted) reason="signal";
    std::cout<<"{\"schema\":\"edgescope/trace-end/1\",\"reason\":\""<<reason
             <<"\",\"threads\":"<<rings.size()<<",\"events\":"<<n<<",\"lost\":"<<lost<<"}\n";
    std::cout.flush();
    return !std::cout || lost ? 1 : 0;
}
}

int main(int argc,char** argv) {
    std::signal(SIGINT,stop);
    std::signal(SIGTERM,stop);
    try {
        if (argc==2 && (string(argv[1])=="--version" || string(argv[1])=="-V")) {
            std::cout<<"edgescope-trace "<<edge::version<<"\n"; return 0;
        }
        if (argc!=5 || (string(argv[1])!="--pid" && string(argv[1])!="--tid") ||
            (string(argv[3])!="--trace-ms" && string(argv[3])!="--pmu-ms"))
            throw std::invalid_argument("usage: edgescope-trace --pid PID|--tid TID --trace-ms|--pmu-ms 100..60000");
        edge::ActiveLease activeLease;
        const auto action=string(argv[3])=="--pmu-ms"?pmu:trace;
        return action(argv[1],parse_int(argv[2],1,2147483647),parse_int(argv[4],100,60000));
    } catch (const std::exception& e) {
        std::cerr<<"edgescope-trace: "<<e.what()<<"\n";
        return 2;
    }
}
