#include "camera.hpp"
#include "diagnostics.hpp"
#include "system.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>

namespace edge::camera {
namespace {
uint64_t mono(){
    timespec t{};
    if (clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
}
string stamp(uint64_t n){return quote(std::to_string(n));}
bool current_result(const Frame& f,uint64_t now){
    return f.phase==2 && f.epoch && f.generation && f.health==1 && f.accepted &&
        f.result_source_ns && f.result_source_ns<=f.result_ready_ns && f.result_ready_ns<=f.valid_ns &&
        f.valid_ns<=f.sent_ns && f.sent_ns<=now && now-f.valid_ns<=2000000000 &&
        f.valid_ns-f.result_source_ns<=200000000;
}
}

int find_owner(const Options& opt,const Files& fs){
    if (opt.selector=="pid") return parse_int(opt.target,1,2147483647);
    if (opt.selector!="unit") return 0;
    for (const char* root:{"/sys/fs/cgroup/system.slice/","/sys/fs/cgroup/systemd/system.slice/"}){
        bool clipped=false;
        std::istringstream group(fs.read(root+opt.target+"/cgroup.procs",65536,&clipped));
        if (clipped) return 0;
        unsigned inspected=0;
        int id=0,found=0;
        // A scanner fork inherits the supervisor comm until exit. Only
        // disambiguate a direct child. Socket peer and instance checks still apply.
        auto parent=[&](int pid) {
            std::istringstream status(fs.read("/proc/"+std::to_string(pid)+"/status"));
            string line;
            while (std::getline(status,line)) {
                if (line.compare(0,5,"PPid:")) continue;
                std::istringstream value(line.substr(5));
                int ppid=0;
                if (value>>ppid) return ppid;
            }
            return 0;
        };
        while (group>>id) {
            if (++inspected>4096) return 0;
            if (id<1 || trim(fs.read("/proc/"+std::to_string(id)+"/comm"))!="camera_service") continue;
            if (found && id!=found) {
                if (parent(id)==found) continue;
                if (parent(found)!=id) return 0;
            }
            found=id;
        }
        if (found) return found;
    }
    return 0;
}

bool valid(const Snapshot& s,int owner,uint64_t now){
    const auto& f=s.frame;
    const bool layout = (s.version==2 && s.length==v2_bytes && f.size==sizeof f) ||
        (s.version==3 && s.length==v3_bytes && f.size==448 && s.blocked_since_ns<=s.now_ns) ||
        (s.version==4 && s.length==sizeof s && f.size==448 && s.blocked_since_ns<=s.now_ns &&
         s.audited_ns<=s.now_ns);
    return layout && owner>0 && s.owner==owner && s.recorder>0 &&
        s.instance && !s.closing && s.now_ns && s.now_ns<=now &&
        now-s.now_ns<=2000000000 && f.version==(s.version==4 ? 3 : s.version) &&
        f.instance==s.instance && f.serial && f.sent_ns && f.sent_ns<=s.now_ns &&
        f.complete_ns<=f.sent_ns && f.phase>=1 && f.phase<=4 && f.accepted<=f.received;
}

bool receive(int fd,int owner,Snapshot& s){
    ucred peer{};
    socklen_t len=sizeof peer;
    if (getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&len) || len!=sizeof peer ||
        peer.pid!=owner || peer.uid!=geteuid()) return false;
    pollfd readable{fd,POLLIN,0};
    if (poll(&readable,1,150)<=0 || !(readable.revents&POLLIN)) return false;
    s={};
    auto n=recv(fd,&s,sizeof s,MSG_TRUNC|MSG_DONTWAIT);
    return n>0 && n==s.length && valid(s,owner,mono());
}

bool DetailDemand::sample(const Snapshot& s,bool force,bool adaptive){
    if (!adaptive) return force;
    const auto& f=s.frame;
    // Include one observation for a short event entirely between two samples.
    bool changed=instance==s.instance && recorder==s.recorder &&
        (opened!=f.opened || sealed!=f.sealed || failed!=f.failed || refused!=f.refused);
    instance=s.instance;
    recorder=s.recorder;
    opened=f.opened;
    sealed=f.sealed;
    failed=f.failed;
    refused=f.refused;
    return force || changed || f.clients || f.event || f.busy || f.queue_bytes ||
           s.throttled || ((s.admission | f.admission) & 2);
}

string encode(const Snapshot& s,uint64_t now,bool detail){
    Object root,f,age;
    const auto& p=s.frame;
    root.add("schema_version",std::to_string(s.version));
    if (s.version==4) {
        root.add("audited_ns",stamp(s.audited_ns));
        root.add("invalid_receipts",std::to_string(s.invalid_receipts));
        root.add("invalid_media",std::to_string(s.invalid_media));
        root.add("failed_receipts",std::to_string(s.failed_receipts));
        root.add("holds",std::to_string(s.holds));
    }
    if (s.version>=3) {
        root.add("blocked_ms",std::to_string(s.blocked_since_ns?(s.now_ns-s.blocked_since_ns)/1000000:0));
        root.add("orphans",std::to_string(s.orphans));
        root.add("orphan_bytes",std::to_string(s.orphan_bytes));
        root.add("orphan_oldest_s",std::to_string(s.orphan_oldest_s));
        f.add("cooldown",s.cooldown_until_ns>s.now_ns?"1":"0");
        f.add("throttled",std::to_string(s.throttled));
        string counts="[";
        for (auto n:s.open_reject) {
            if (counts.size()>1) counts+=",";
            counts+=std::to_string(n);
        }
        f.add("open_reject",counts+"]");
    }
    root.add("instance",stamp(s.instance));
    root.add("now_ns",stamp(s.now_ns));
#define ROOT(k) root.add(#k,std::to_string(s.k))
    ROOT(owner); ROOT(recorder); ROOT(pending); ROOT(pending_bytes); ROOT(oldest_s);
    ROOT(conflicts); ROOT(queued); ROOT(peak); ROOT(delivered); ROOT(errors);
    ROOT(retries); ROOT(closing); ROOT(admission); ROOT(scanning);
#undef ROOT
#define FIELD(k) f.add(#k,std::to_string(p.k))
    FIELD(serial); FIELD(completed); FIELD(phase); FIELD(epoch); FIELD(driver_seq); FIELD(recovery_count);
    FIELD(gaps); FIELD(writer_progress); FIELD(queue_bytes); FIELD(queue_peak); FIELD(sealed); FIELD(failed);
    FIELD(busy); FIELD(generation); FIELD(health); FIELD(streak); FIELD(received); FIELD(accepted); FIELD(positive);
    FIELD(event); FIELD(segment); FIELD(trigger_seq); FIELD(admission); FIELD(free_mb); FIELD(preroll_ready);
    FIELD(admitted); FIELD(opened); FIELD(refused); FIELD(first_us); FIELD(last_us);
    FIELD(skipped); FIELD(lag_packets); FIELD(volume_sample_ms); FIELD(clients); FIELD(preview_alloc_failures);
    FIELD(trigger_kind); FIELD(volume_state); FIELD(encoder_failures); FIELD(return_failures); FIELD(packet_alloc_failures);
#undef FIELD
    f.add("sent_ns",stamp(p.sent_ns));
    f.add("complete_ns",stamp(p.complete_ns));
    f.add("dq_ns",stamp(p.dq_ns));
    f.add("valid_ns",stamp(p.valid_ns));
    f.add("preview_ns",stamp(p.preview_ns));
    f.add("writer_ns",stamp(p.writer_ns));
    f.add("seal_ns",stamp(p.seal_ns));
    f.add("preview_stop_ns",stamp(p.preview_stop_ns));
    f.add("stale",std::to_string(p.reject[1]));
    Array rejected;
    for (auto n:p.reject) rejected.add(std::to_string(n));
    f.add("reject",rejected.str());
    if (current_result(p,now)) {
        age.add("source_ns",stamp(p.result_source_ns));
        age.add("ready_ns",stamp(p.result_ready_ns));
        age.add("accept_ns",stamp(p.valid_ns));
        age.add("src_to_ready_ns",stamp(p.result_ready_ns-p.result_source_ns));
        age.add("ready_to_accept_ns",stamp(p.valid_ns-p.result_ready_ns));
        age.add("src_to_accept_ns",stamp(p.valid_ns-p.result_source_ns));
        f.add("result_age",age.str());
    } else f.add("result_age","null");
    root.add("frame",f.str());
    root.add("diagnostics",detail ? diagnostics::collect(s.recorder,s.owner) : "null");
    return root.str();
}

string collect(const Options& opt,DetailDemand& demand){
    const string missing="{\"unavailable\":true}";
    const int id=find_owner(opt,Files{});
    if (!id) return missing;
    for (int version:{4,3,2}) {
        sockaddr_un addr{};
        addr.sun_family=AF_UNIX;
        const int n=std::snprintf(addr.sun_path+1,sizeof(addr.sun_path)-1,
            "entrance.status.v%d.%u.%d",version,unsigned(geteuid()),id);
        if (n<1 || size_t(n)>=sizeof(addr.sun_path)-1) return missing;
        const int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
        if (fd<0) return missing;
        Snapshot s{};
        const int rc=connect(fd,reinterpret_cast<sockaddr*>(&addr),offsetof(sockaddr_un,sun_path)+1+n);
        const int error=errno;
        const bool ok=!rc && receive(fd,id,s) && s.version==unsigned(version);
        close(fd);
        if (ok) return encode(s,mono(),demand.sample(s,opt.camera_detail,!opt.basic));
        if (!rc || (error!=ECONNREFUSED && error!=ENOENT)) break;
    }
    return missing;
}
} // namespace edge::camera
