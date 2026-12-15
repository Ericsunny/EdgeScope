#include "diagnostics.hpp"
#include "system.hpp"
#include <sys/stat.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>

namespace edge::diagnostics {
namespace {
using std::to_string;
string link(const string& path) {
    char dst[128];
    auto n=readlink(path.c_str(),dst,sizeof dst);
    return n>0 && size_t(n)<sizeof dst?string(dst,n):"";
}
struct Handle {
    int fd;
    explicit Handle(int value):fd(value){}
    Handle(const Handle&)=delete;
    ~Handle(){if (fd>=0) close(fd);}
};
template<class T>
bool snapshot(const string& path,const string& name,T& data) {
    // Pin and verify the actual object before opening for reading. An FD
    // recycled for a V4L2 node must never cause a device open.
    Handle pin(open(path.c_str(),O_PATH|O_CLOEXEC));
    if (pin.fd<0) return false;
    string ref="/proc/self/fd/"+to_string(pin.fd);
    struct stat st{};
    if (link(ref)!=name || fstat(pin.fd,&st) || !S_ISREG(st.st_mode) ||
        st.st_size!=sizeof(T) || st.st_uid!=geteuid()) return false;
    Handle file(open(ref.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK));
    if (file.fd<0) return false;
    for (int i=0;i<4;++i) {
        uint64_t before=0,after=0;
        if (pread(file.fd,&before,8,0)!=8 || (before&1)) continue;
        if (pread(file.fd,&data,sizeof data,0)==sizeof data &&
            pread(file.fd,&after,8,0)==8 && before==after && data.seq==before &&
            data.version==1) return true;
    }
    return false;
}
uint64_t now() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC,&t);
    return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
}
uint64_t birth(const string& proc,int owner) {
    string line=Files{}.read(proc+"/stat");
    Task task;
    if (!task_stat(line,task) || task.state=="Z") return 0;
    std::istringstream fields(line.substr(line.rfind(')')+1));
    char state;
    int parent;
    return fields>>state>>parent && parent==owner?task.start:0;
}
string observer(const Writer& w,const string& proc,uint64_t t) {
    Observer k{};
    if (w.saved==1) k=w.last;
    else if (w.observer>=0 && w.tid) {
        std::ifstream info(proc+"/fdinfo/"+to_string(w.observer));
        string line;
        while (std::getline(info,line)) {
            std::istringstream row(line);
            string mark;
            if (row>>mark && mark=="rkcam_memmon_v1:") {
                if (!(row>>k.tid>>k.count>>k.total>>k.maximum>>k.pages>>k.start>>k.unpaired
                       >>k.decisions>>k.positive>>k.requested>>k.first>>k.initial>>k.memcg)) return "null";
                break;
            }
        }
    }
    if (!w.tid || w.tid!=k.tid) return "null";
    Object x;
    x.add("count",to_string(k.count));
    x.add("reclaim_ms",number(k.total/1e6));
    x.add("max_ms",number(k.maximum/1e6));
    x.add("active_ms",k.start && t>=k.start?number((t-k.start)/1e6):"null");
    x.add("pages",to_string(k.pages));
    x.add("decisions",to_string(k.decisions));
    x.add("positive",to_string(k.positive));
    x.add("requested_ms",to_string(k.requested));
    x.add("unpaired",to_string(k.unpaired));
    x.add("memcg",to_string(k.memcg));
    x.add("first_reclaim_age_ms",k.first && t>=k.first?number((t-k.first)/1e6):"null");
    x.add("first_positive_age_ms",k.initial && t>=k.initial?number((t-k.initial)/1e6):"null");
    x.add("saved",w.saved?"true":"false");
    return x.str();
}
string writer(const string& proc,const string& path,const string& name) {
    Writer w{};
    if (!snapshot(path,name,w) || w.phase>4 || (w.phase && !w.generation)) return "null";
    const auto t=now();
    auto age=[&](uint64_t n){return n && t>=n?number((t-n)/1e6):"null";};
    Object o;
    o.add("generation",quote(to_string(w.generation)));
    for (auto pair:{std::pair<const char*,uint64_t>{"phase",w.phase},{"tid",w.tid},
        {"waiting",w.waiting},{"bytes",w.bytes},{"peak",w.peak},{"in",w.in},
        {"done",w.done},{"errors",w.errors},{"rejected",w.rejected},
        {"byte_limit",w.byte_limit},{"packet_limit",w.packet_limit}})
        o.add(pair.first,to_string(pair.second));
    o.add("oldest_ms",w.waiting?age(w.oldest):"null");
    o.add("consume_ms",age(w.consume));
    o.add("io_ms",age(w.io));
    o.add("max_io_ms",w.phase?number(w.max_io/1e6):"null");
    o.add("max_wait_ms",w.phase?number(w.max_wait/1e6):"null");
    string stats=observer(w,proc,t);
    Writer check{};
    if (stats!="null" && (!snapshot(path,name,check) || check.generation!=w.generation ||
        check.tid!=w.tid || check.observer!=w.observer || check.saved!=w.saved)) stats="null";
    o.add("observer",stats);
    return o.str();
}
string preview(const string& proc,const string& path,const string& name,int pid,Links* links) {
    Preview v{};
    if (!snapshot(path,name,v) || v.count>10 || !v.sample || now()-v.sample>=2000000000) return "null";
    Queues tx;
    std::vector<string> sockets;
    for (size_t i=0;i<v.count;++i) {
        auto& c=v.rows[i];
        if (c.fd<0 || (c.play!=0 && c.play!=1)) return "null";
        sockets.push_back(link(proc+"/fd/"+to_string(c.fd)));
    }
    if (v.count) for (const char* file:{"/net/tcp","/net/tcp6"}) {
        std::ifstream in(proc+file);
        queues(in,tx);
    }
    Preview check{};
    if (v.count && (!snapshot(path,name,check) || check.count>10)) return "null";
    Array rows;
    for (size_t i=0;i<v.count;++i) {
        const auto& c=v.rows[i];
        const auto& key=sockets[i];
        bool same=false;
        for (size_t k=0;k<check.count;++k)
            if (check.rows[k].fd==c.fd && check.rows[k].stream==c.stream &&
                check.rows[k].play==c.play) same=true;
        same=same && key.compare(0,8,"socket:[")==0 && key==link(proc+"/fd/"+to_string(c.fd));
        if (links && same) links->peers[{pid,c.fd}]={key,c.stream,c.play,i};
        Object item;
        item.add("fd",to_string(c.fd));
        item.add("mode",quote(!same?"changed":c.play?"PLAY":"SETUP"));
        item.add("send_bytes",same && tx.count(key)?to_string(tx.at(key)):"null");
        if (same && c.play) {
            item.add("outside",c.outside?"true":"false");
            item.add("frames",c.outside?"null":to_string(c.frames));
            item.add("lag_ms",c.outside?"null":number(c.ticks/90.));
            item.add("skip",to_string(c.skipped));
            item.add("evict",to_string(c.evicted));
        }
        rows.add(item.str());
    }
    return rows.str();
}
} // namespace

void queues(std::istream& input,Queues& tx) {
    string row;
    for (int n=0;n<8192 && std::getline(input,row);++n) {
        std::istringstream fields(row);
        string skip,state,both,inode;
        if (!(fields>>skip>>skip>>skip>>state>>both>>skip>>skip>>skip>>skip>>inode)
             || state!="01" || !digits(inode) || inode=="0") continue;
        auto colon=both.find(':');
        if (!colon || colon==string::npos) continue;
        uint64_t value=0;
        auto r=std::from_chars(both.data(),both.data()+colon,value,16);
        if (r.ec==std::errc{} && r.ptr==both.data()+colon) tx["socket:["+inode+"]"]=value;
    }
}

string collect(int recorder,int owner,Links* links) {
    const string proc="/proc/"+std::to_string(recorder);
    auto start=birth(proc,owner);
    if (!start) return "null";
    const string a="/memfd:rkcam-preview-v1 (deleted)",b="/memfd:rkcam-evw-v1 (deleted)";
    string clients="null",write="null";
    // A partial walk cannot establish which memfd was the producer's.
    bool clipped=false;
    auto names=Files{}.list(proc+"/fd",&clipped,512);
    if (clipped) return "null";
    for (const auto& fd:names) {
        if (!digits(fd)) continue;
        auto path=proc+"/fd/"+fd;
        auto name=link(path);
        if (name==a) clients=preview(proc,path,a,recorder,links);
        if (name==b) write=writer(proc,path,b);
    }
    if (links && clients=="null") links->peers.clear();
    if (birth(proc,owner)!=start) {
        if (links) links->peers.clear();
        return "null";
    }
    Object out;
    out.add("clients",clients);
    out.add("writer",write);
    return out.str();
}
} // namespace edge::diagnostics
