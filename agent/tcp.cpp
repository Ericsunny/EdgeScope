#include "tcp.hpp"
#include "system.hpp"
#include <arpa/inet.h>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <linux/inet_diag.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/tcp.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

namespace edge::tcp {
using std::to_string;
Info decode(const void* bytes,size_t size) {
    Info out;
    tcp_info t{};
    std::memcpy(&t,bytes,std::min(size,sizeof t));
#define COVERED(field) (size>=offsetof(tcp_info,field)+sizeof(t.field))
    if (COVERED(tcpi_rtt)) out.rtt=t.tcpi_rtt/1000.;
    if (COVERED(tcpi_snd_cwnd)) out.cwnd=t.tcpi_snd_cwnd;
    if (COVERED(tcpi_total_retrans)) out.retrans=t.tcpi_total_retrans;
    if (COVERED(tcpi_notsent_bytes)) out.notsent=t.tcpi_notsent_bytes;
    if (COVERED(tcpi_rwnd_limited)) out.limited=t.tcpi_rwnd_limited;
#undef COVERED
    out.state=out.limited?"ok":"short";
    return out;
}

void Tracker::append(Object& row,const string& identity,const Info& i,int64_t ms,int interval) {
    const auto key=identity+"/"+i.cookie+"/"+i.state;
    auto it=previous.find(key);
    const Point* p=it==previous.end()?nullptr:&it->second;
    if (p && (ms<=p->ms || ms-p->ms>interval*3/2 ||
              i.retrans<p->info.retrans || i.limited<p->info.limited)) p=nullptr;
    unsigned id=p?p->id:++issued;
    current[key]={id,ms,i};
    row.add("id",to_string(id));
    row.add("state",quote(i.state));
    row.add("source",quote(i.state=="ok" || i.state=="short"?"proc+inet_diag":"proc"));
    row.add("rtt_ms",number(i.rtt));
    row.add("cwnd_segments",number(i.cwnd));
    row.add("notsent_bytes",number(i.notsent));
    row.add("retrans_total",i.retrans?to_string(*i.retrans):"null");
    row.add("rwnd_limited_us",i.limited?to_string(*i.limited):"null");
    // Never bridge a lost sample or a socket for which no cookie was returned.
    if (i.cookie.empty()) p=nullptr;
    Reading delta,limited;
    if (p && i.retrans && p->info.retrans) delta=*i.retrans-*p->info.retrans;
    if (p && i.limited && p->info.limited) limited=*i.limited-*p->info.limited;
    row.add("interval_ms",p?to_string(ms-p->ms):"null");
    row.add("retrans_delta",number(delta));
    row.add("retrans_s",delta?number(*delta*1000/(ms-p->ms)):"null");
    row.add("rwnd_delta_us",number(limited));
}

namespace {
using Clock=std::chrono::steady_clock;
uint64_t netns(const string& path) {
    struct stat st{};
    return stat((path+"/ns/net").c_str(),&st)?0:st.st_ino;
}
bool stable(const string& path,uint64_t start,uint64_t ns) {
    Task t;
    return ns && netns(path)==ns && task_stat(Files{}.read(path+"/stat"),t) &&
           t.state!="Z" && t.start==start;
}
string socket_link(const string& path) {
    char buffer[64];
    errno=0;
    auto n=readlink(path.c_str(),buffer,sizeof buffer);
    if (n<=9 || size_t(n)>=sizeof buffer || buffer[n-1]!=']' || std::memcmp(buffer,"socket:[",8)) return {};
    string key(buffer+8,n-9);
    return digits(key) && key!="0"?key:"";
}
bool hex(string_view part,uint32_t& out) {
    const auto end=part.data()+part.size();
    auto r=std::from_chars(part.data(),end,out,16);
    return r.ec==std::errc{} && r.ptr==end;
}
// proc encodes each address word in host byte order, including tcp6.
bool endpoint(string_view text,int family,__be32* addr,__be16& port) {
    size_t len=family==AF_INET?8:32;
    uint32_t value;
    if (text.size()!=len+5 || text[len]!=':' || !hex(text.substr(len+1),value)) return false;
    port=htons(value);
    for (size_t i=0;i<len;i+=8) {
        if (!hex(text.substr(i,8),value)) return false;
        addr[i/8]=value;
    }
    return true;
}
string error_state(int e) {
    if (e==EPERM || e==EACCES) return "denied";
    // An exact lookup and an unregistered family both return ENOENT on
    // Linux 4.19. Cache only the missing-handler case, for this lease only.
    if (e==ENOENT && access("/sys/module/inet_diag",F_OK)<0 && errno==ENOENT &&
        access("/sys/module/tcp_diag",F_OK)<0 && errno==ENOENT) return "unsupported";
    if (e==ENOENT) return "no_match";
    if (e==ESTALE) return "changed";
    if (e==EAFNOSUPPORT || e==EPROTONOSUPPORT || e==EOPNOTSUPP || e==EINVAL) return "unsupported";
    return "unavailable";
}
struct Diag {
    int fd=-1;
    unsigned seq=0;
    string disabled;
    Clock::time_point until;
    explicit Diag(Clock::time_point deadline):until(deadline){}
    ~Diag(){ if (fd>=0) close(fd); }
    // Only exact queries for already matched, established sockets. No dump.
    Info lookup(int family,const string& src,const string& dst,const string& inode) {
        auto fail=[](string why){ Info r; r.state=why; return r; };
        if (!disabled.empty()) return fail(disabled);
        if (fd<0) {
            fd=socket(AF_NETLINK,SOCK_RAW|SOCK_CLOEXEC|SOCK_NONBLOCK,NETLINK_SOCK_DIAG);
            if (fd<0) return fail(disabled=error_state(errno));
        }
        struct Request { nlmsghdr h; inet_diag_req_v2 q; } req{};
        req.h.nlmsg_len=NLMSG_LENGTH(sizeof req.q);
        req.h.nlmsg_type=SOCK_DIAG_BY_FAMILY;
        req.h.nlmsg_flags=NLM_F_REQUEST;
        req.h.nlmsg_seq=++seq;
        auto& q=req.q;
        q.sdiag_family=family;
        q.sdiag_protocol=IPPROTO_TCP;
        q.idiag_ext=1<<(INET_DIAG_INFO-1);
        q.idiag_states=1<<1;
        q.id.idiag_cookie[0]=q.id.idiag_cookie[1]=INET_DIAG_NOCOOKIE;
        if (!endpoint(src,family,q.id.idiag_src,q.id.idiag_sport) ||
            !endpoint(dst,family,q.id.idiag_dst,q.id.idiag_dport)) return fail("invalid");
        sockaddr_nl kernel{};
        kernel.nl_family=AF_NETLINK;
        if (sendto(fd,&req,req.h.nlmsg_len,0,reinterpret_cast<sockaddr*>(&kernel),sizeof kernel)<0)
            return fail(error_state(errno));
        auto left=std::chrono::duration_cast<std::chrono::milliseconds>(until-Clock::now()).count();
        pollfd p{fd,POLLIN,0};
        if (left<=0 || poll(&p,1,std::min<long>(left,8))<=0) return fail(disabled="timeout");
        alignas(nlmsghdr) char data[8192];
        socklen_t len=sizeof kernel;
        int n=recvfrom(fd,data,sizeof data,MSG_TRUNC,reinterpret_cast<sockaddr*>(&kernel),&len);
        auto* h=reinterpret_cast<nlmsghdr*>(data);
        if (n<0 || n>int(sizeof data) || kernel.nl_pid!=0 || !NLMSG_OK(h,n) ||
            h->nlmsg_seq!=seq) return fail("invalid");
        if (h->nlmsg_type==NLMSG_ERROR && h->nlmsg_len>=NLMSG_LENGTH(sizeof(nlmsgerr)))
            return fail(error_state(-static_cast<nlmsgerr*>(NLMSG_DATA(h))->error));
        if (h->nlmsg_type!=SOCK_DIAG_BY_FAMILY || h->nlmsg_len<NLMSG_LENGTH(sizeof(inet_diag_msg)))
            return fail("invalid");
        auto* m=static_cast<inet_diag_msg*>(NLMSG_DATA(h));
        if (m->idiag_state!=1 || m->idiag_family!=family || inode!=to_string(m->idiag_inode))
            return fail("changed");
        int bytes=h->nlmsg_len-NLMSG_LENGTH(sizeof *m);
        for (auto* a=reinterpret_cast<rtattr*>(m+1);RTA_OK(a,bytes);a=RTA_NEXT(a,bytes)) {
            if (a->rta_type!=INET_DIAG_INFO) continue;
            auto r=decode(RTA_DATA(a),RTA_PAYLOAD(a));
            const auto* c=m->id.idiag_cookie;
            if (c[0]!=INET_DIAG_NOCOOKIE || c[1]!=INET_DIAG_NOCOOKIE)
                r.cookie=to_string(c[0])+"."+to_string(c[1]);
            return r;
        }
        return fail("unsupported");
    }
};
struct Owner { int pid,fd; uint64_t start; string path; };
} // namespace

string Sampler::sample(const std::vector<std::pair<int,uint64_t>>& targets,int64_t ms,int interval) {
    const auto deadline=Clock::now()+std::chrono::milliseconds(budget_ms);
    Diag diag(deadline);
    auto ns=netns("/proc/self");
    Array rows;
    string status=targets.empty()?"no_target":"ok";
    std::map<string,Owner> sockets;
    size_t budget=512;
    for (auto [pid,start]:targets) {
        auto path="/proc/"+to_string(pid);
        if (Clock::now()>=deadline || !budget) {status="limited"; break;}
        if (!stable(path,start,ns)) {status="namespace_or_changed"; continue;}
        bool clipped=false;
        auto fds=Files{}.list(path+"/fd",&clipped,budget);
        budget-=fds.size();
        if (clipped) status="limited";
        if (fds.empty() && access((path+"/fd").c_str(),R_OK)) status="denied";
        for (auto& fd:fds) {
            if (!digits(fd)) continue;
            auto inode=socket_link(path+"/fd/"+fd);
            if (inode.empty() && (errno==EACCES || errno==EPERM)) status="denied";
            if (!inode.empty()) sockets.emplace(inode,Owner{pid,parse_int(fd,0,INT32_MAX),start,path});
        }
    }
    unsigned count=0;
    for (int family:{AF_INET,AF_INET6}) {
        if (sockets.empty() || count>=32) break;
        std::ifstream in(family==AF_INET?"/proc/self/net/tcp":"/proc/self/net/tcp6");
        if (!in) { if (errno!=ENOENT || family==AF_INET) status="unavailable"; continue; }
        string line;
        unsigned lines=0;
        while (std::getline(in,line)) {
            if (++lines>8192 || count>=32 || Clock::now()>=deadline) {status="limited"; break;}
            string skip,src,dst,state,both,inode;
            std::istringstream fields(line);
            if (!(fields>>skip>>src>>dst>>state>>both>>skip>>skip>>skip>>skip>>inode) || state!="01") continue;
            auto it=sockets.find(inode);
            if (it==sockets.end()) continue;
            const auto& owner=it->second;
            uint32_t send;
            if (!hex(string_view(both).substr(0,both.find(':')),send)) {status="invalid"; continue;}
            Info info=unsupported?Info{}:diag.lookup(family,src,dst,inode);
            if (!stable(owner.path,owner.start,ns) ||
                socket_link(owner.path+"/fd/"+to_string(owner.fd))!=inode) {status="changed"; continue;}
            if (info.state=="unsupported") unsupported=true;
            string key=to_string(ns)+"/"+to_string(owner.pid)+"/"+to_string(owner.start)+"/"+
                       to_string(owner.fd)+"/"+inode;
            Object row;
            auto peer=links.peers.find({owner.pid,owner.fd});
            if (peer!=links.peers.end() && peer->second.socket=="socket:["+inode+"]") {
                const auto& c=peer->second;
                key+="/"+to_string(c.stream)+"/"+to_string(c.play);
                row.add("client_index",to_string(c.index));
            }
            row.add("family",quote(family==AF_INET?"IPv4":"IPv6"));
            row.add("send_bytes",to_string(send));
            tracker.append(row,key,info,ms,interval);
            rows.add(row.str());
            ++count;
            sockets.erase(it);
            if (sockets.empty()) break;
        }
        if (in.bad()) status="unavailable";
    }
    tracker.finish();
    links.peers.clear();
    Object result;
    result.add("schema",quote("edgescope-tcp/1"));
    result.add("mono_ms",to_string(ms));
    result.add("status",quote(status));
    result.add("items",rows.str());
    return result.str();
}
} // namespace edge::tcp
