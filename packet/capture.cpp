#include "active.hpp"
#include "decode.hpp"
#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <memory>
#include <net/if.h>
#include <ifaddrs.h>
#include <netinet/tcp.h>
#include <pcap/pcap.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/stat.h>

namespace {
using namespace edge;
using namespace edge::packet;
using Clock=std::chrono::steady_clock;
volatile sig_atomic_t stop=0;
void halt(int) {stop=1;}
struct Options {
    int fd=-1,listener=-1,seconds=10;
    unsigned records=maxRecords,bytes=maxBytes;
    string dev;
};
Options options(int argc,char** argv) {
    Options o;
    for (int i=1;i<argc;i+=2) {
        if (i+1>=argc) throw std::invalid_argument("missing value");
        string k=argv[i],v=argv[i+1];
        if (k=="--socket-fd") o.fd=parse_int(v,3,INT32_MAX);
        else if (k=="--loopback-listener") o.listener=parse_int(v,3,INT32_MAX);
        else if (k=="--interface") o.dev=v;
        else if (k=="--seconds") o.seconds=parse_int(v,1,maxSeconds);
        else if (k=="--max-bytes") o.bytes=parse_int(v,1024,maxBytes);
        else if (k=="--max-records") o.records=parse_int(v,1,maxRecords);
        else throw std::invalid_argument("unknown option");
    }
    if (o.fd<0 || o.dev.empty() || o.dev=="any" || !if_nametoindex(o.dev.c_str()))
        throw std::invalid_argument("require inherited TCP socket and a single local interface");
    return o;
}
Endpoint endpoint(int fd,bool peer) {
    int protocol=0;
    socklen_t size=sizeof protocol;
    sockaddr_in a{};
    if (getsockopt(fd,SOL_SOCKET,SO_PROTOCOL,&protocol,&size) || protocol!=IPPROTO_TCP)
        throw std::runtime_error("requires TCP descriptor");
    size=sizeof a;
    auto p=reinterpret_cast<sockaddr*>(&a);
    if ((peer?getpeername(fd,p,&size):getsockname(fd,p,&size)) ||
        size!=sizeof a || a.sin_family!=AF_INET || !a.sin_addr.s_addr || !a.sin_port)
        throw std::runtime_error("requires bound IPv4 endpoints");
    return {ntohl(a.sin_addr.s_addr),ntohs(a.sin_port)};
}
string clause(const char* side,Endpoint e) {
    in_addr a{htonl(e.ip)};
    char buf[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET,&a,buf,sizeof buf)) throw std::runtime_error("invalid local endpoint");
    return string(side)+" host "+buf+" and "+side+" port "+std::to_string(e.port);
}
bool emit(string line) {
    line+='\n';
    return write(STDOUT_FILENO,line.data(),line.size())==ssize_t(line.size());
}
int run(Options o) {
    const auto start=Clock::now(),end=start+std::chrono::seconds(o.seconds);
    auto local=endpoint(o.fd,false),remote=endpoint(o.listener<0?o.fd:o.listener,o.listener<0);
    ifaddrs* list=nullptr;
    if (getifaddrs(&list)) throw std::runtime_error("interface lookup failed");
    bool localMatch=false;
    for (auto* item=list;item;item=item->ifa_next) {
        if (item->ifa_addr && item->ifa_addr->sa_family==AF_INET && o.dev==item->ifa_name &&
            reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr.s_addr==htonl(local.ip))
            localMatch=true;
    }
    freeifaddrs(list);
    if (!localMatch) throw std::runtime_error("interface does not own selected endpoint");
    tcp_info state{};
    socklen_t n=sizeof state;
    if (getsockopt(o.fd,IPPROTO_TCP,TCP_INFO,&state,&n)) throw std::runtime_error("socket state");
    if (o.listener>=0) {
        // Only the private fixture can arm before connect. It must hold both
        // the bound client and the actual listening socket on loopback.
        int accept=0;
        n=sizeof accept;
        if (state.tcpi_state!=TCP_CLOSE || o.dev!="lo" || local.ip!=INADDR_LOOPBACK ||
            remote.ip!=INADDR_LOOPBACK || local.port==remote.port ||
            getsockopt(o.listener,SOL_SOCKET,SO_ACCEPTCONN,&accept,&n) || !accept)
            throw std::runtime_error("invalid loopback pair");
    } else if (state.tcpi_state!=TCP_ESTABLISHED) throw std::runtime_error("not established");
    const string filter="ip and tcp and (("+clause("src",local)+" and "+clause("dst",remote)+
                        ") or ("+clause("src",remote)+" and "+clause("dst",local)+"))";
    ActiveLease lease;
    char err[PCAP_ERRBUF_SIZE]{};
    std::unique_ptr<pcap_t,decltype(&pcap_close)> handle(pcap_create(o.dev.c_str(),err),pcap_close);
    auto* pc=handle.get();
    if (!pc || pcap_set_promisc(pc,0) || pcap_set_snaplen(pc,134) ||
        pcap_set_timeout(pc,20) || pcap_set_buffer_size(pc,1024*1024) ||
        pcap_set_immediate_mode(pc,1)) throw std::runtime_error("pcap setup unavailable");
    int rc=pcap_activate(pc);
    if (rc) throw std::runtime_error(rc==PCAP_ERROR_PERM_DENIED?"capture denied":"pcap activation failed");
    if (pcap_datalink(pc)!=DLT_EN10MB) throw std::runtime_error("unsupported link");
    bpf_program program{};
    if (pcap_compile(pc,&program,filter.c_str(),1,PCAP_NETMASK_UNKNOWN))
        throw std::runtime_error("filter compilation failed");
    rc=pcap_setfilter(pc,&program);
    pcap_freecode(&program);
    if (rc || pcap_setnonblock(pc,1,err) || pcap_get_selectable_fd(pc)<0)
        throw std::runtime_error("filter or nonblocking capture unavailable");
    close(o.fd);
    if (o.listener>=0) close(o.listener);
    int flags=fcntl(STDOUT_FILENO,F_GETFL);
    if (flags<0 || fcntl(STDOUT_FILENO,F_SETFL,flags|O_NONBLOCK)<0)
        throw std::runtime_error("output unavailable");
    string header=R"({"schema":"edgescope-packets/1","side":"player","clock":"relative_us"})";
    unsigned count=0,wire=0,incomplete=0,output=header.size()+1;
    if (!emit(header)) throw std::runtime_error("output closed");
    int64_t origin=-1,last=-1;
    Decoder decoder(local,remote);
    string reason="time";
    pollfd watch[]={{STDIN_FILENO,POLLIN,0},{pcap_get_selectable_fd(pc),POLLIN,0},
                    {STDOUT_FILENO,0,0}};
    while (Clock::now()<end) {
        if (stop) {reason="cancel";break;}
        int ready=poll(watch,3,0);
        if (ready<0 && errno==EINTR) continue;
        if (ready<0 || watch[1].revents&(POLLNVAL|POLLHUP|POLLERR)) {
            std::cerr<<"pcap poll failed\n";reason="error";break;
        }
        if (watch[2].revents) {reason="disconnect";break;}
        if (watch[0].revents) {
            char c;
            reason=read(STDIN_FILENO,&c,1)==1?"cancel":"disconnect";break;
        }
        pcap_pkthdr* h=nullptr;
        const u_char* data=nullptr;
        int got=pcap_next_ex(pc,&h,&data);
        if (got<0) {std::cerr<<"pcap read failed\n";reason="error";break;}
        if (!got) {
            if (poll(watch,3,20)<0 && errno!=EINTR) {reason="error";break;}
            continue;
        }
        if (h->len>o.bytes-wire) {reason="bytes";break;}
        wire+=h->len;
        int64_t stamp=int64_t(h->ts.tv_sec)*1000000+h->ts.tv_usec;
        if (origin<0) origin=stamp;
        int64_t us=stamp-origin;
        if (last-us>maxSkewUs || us< -maxSkewUs || us>60000000) {
            std::cerr<<"timestamp inconsistency, prior_us="<<last<<" current_us="<<us<<'\n';
            reason="error";break;
        }
        last=std::max(last,us);
        Row row;
        auto result=decoder.decode(data,h->caplen,h->len,us,row);
        if (result==Result::changed || result==Result::foreign) {reason="changed";break;}
        if (result!=Result::ok) {
            if (++incomplete+count>=o.records) {reason="records";break;}
            continue;
        }
        if (o.listener<0 && (row.flags&syn)) {reason="changed";break;}
        auto line=row.encode();
        if (output+line.size()+1+384>o.bytes) {reason="bytes";break;}
        if (!emit(line)) {reason="disconnect";break;}
        output+=line.size()+1;
        ++count;
        if (row.flags&rst || (decoder.ended[0] && decoder.ended[1])) {reason="closed";break;}
        if (incomplete+count>=o.records) {reason="records";break;}
        if (wire==o.bytes) {reason="bytes";break;}
    }
    pcap_stat stats{};
    bool known=pcap_stats(pc,&stats)==0;
    handle.reset();
    Object tail;
    tail.add("end",quote(reason));
    tail.add("count",std::to_string(count));
    tail.add("wire_bytes",std::to_string(wire));
    tail.add("incomplete",std::to_string(incomplete));
    tail.add("drops",known?std::to_string(stats.ps_drop):"null");
    tail.add("if_drops",known && stats.ps_ifdrop?std::to_string(stats.ps_ifdrop):"null");
    tail.add("elapsed_ms",number(std::chrono::duration<double,std::milli>(Clock::now()-start).count()));
    bool ok=emit(tail.str());
    fcntl(STDOUT_FILENO,F_SETFL,flags);
    std::cerr<<"capture-end "<<reason<<" records="<<count<<'\n';
    return ok && reason!="error" && reason!="changed"?0:1;
}
} // namespace
int main(int argc,char** argv) try {
    for (int sig:{SIGINT,SIGTERM,SIGHUP,SIGPIPE}) std::signal(sig,halt);
    return run(options(argc,argv));
} catch (const std::exception& e) {
    std::cerr<<"edgescope-capture: "<<e.what()<<'\n';
    return 2;
}
