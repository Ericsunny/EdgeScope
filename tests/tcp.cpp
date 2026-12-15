#include "tcp.hpp"
#include "system.hpp"
#include "view.hpp"
#include <arpa/inet.h>
#include <cassert>
#include <chrono>
#include <cstring>
#include <linux/tcp.h>
#include <sys/ioctl.h>

using namespace edge;
using namespace edge::tcp;
static void counters() {
    tcp_info t{};
    t.tcpi_total_retrans=12;
    auto shortRead=decode(&t,offsetof(tcp_info,tcpi_total_retrans)+3);
    assert(!shortRead.retrans && !shortRead.limited && shortRead.state=="short");
    assert(shortRead.rtt==0 && shortRead.cwnd==0);
    Info info=decode(&t,sizeof t);
    info.cookie="first";
    Tracker tracker;
    auto point=[&](int n,const string& key="owner"){
        Object o;
        tracker.append(o,key,info,n*2000,2000);
        tracker.finish();
        return o.str();
    };
    assert(!View{point(1)}["retrans_delta"].present());
    info.retrans=17;
    info.limited=34000;
    string s=point(2);
    assert(View{s}["retrans_delta"].value()==5 && View{s}["retrans_s"].value()==2.5);
    assert(View{s}["rwnd_delta_us"].value()==34000);
    assert(View{point(3)}["retrans_delta"].value()==0);
    info.retrans=0;
    assert(!View{point(4)}["retrans_delta"].present());
    info.cookie="replacement";
    assert(!View{point(5)}["retrans_delta"].present());
    assert(!View{point(6,"new-start")}["retrans_delta"].present());
    assert(!View{point(8,"new-start")}["retrans_delta"].present());
    tracker.finish();
    assert(!View{point(9,"new-start")}["retrans_delta"].present());
    info.state="denied";
    assert(!View{point(10,"new-start")}["retrans_delta"].present());
    info.cookie.clear();
    assert(!View{point(11)}["interval_ms"].present() && !View{point(12)}["interval_ms"].present());
}

static void compare(int family) {
    int listenfd=socket(family,SOCK_STREAM,0);
    if (listenfd<0 && family==AF_INET6) {std::cout<<"IPv6 unavailable\n"; return;}
    sockaddr_storage ss{};
    auto addr=reinterpret_cast<sockaddr*>(&ss);
    socklen_t size;
    if (family==AF_INET) {
        sockaddr_in v{};
        v.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        v.sin_family=family;
        size=sizeof v;
        std::memcpy(&ss,&v,size);
    } else {
        sockaddr_in6 v{};
        v.sin6_addr=in6addr_loopback;
        v.sin6_family=family;
        size=sizeof v;
        std::memcpy(&ss,&v,size);
    }
    int bound=bind(listenfd,addr,size);
    if (bound<0 && family==AF_INET6 && errno==EADDRNOTAVAIL) {
        close(listenfd);
        std::cout<<"IPv6 loopback unavailable\n";
        return;
    }
    assert(bound==0 && listenfd>=0 && !listen(listenfd,1) && !getsockname(listenfd,addr,&size));
    Task task;
    assert(task_stat(Files{}.read("/proc/self/stat"),task));
    Sampler sampler;
    // This test compares counters, not VM scheduling while building in parallel.
    sampler.budget_ms=400;
    int old=0;
    int tick=0;
    using Clock=std::chrono::steady_clock;
    for (int round=0;round<2;++round) {
        int peer=socket(family,SOCK_STREAM,0);
        assert(peer>=0 && !connect(peer,addr,size));
        int fd=accept(listenfd,nullptr,nullptr);
        assert(fd>=0 && (!round || fd==old));
        old=fd;
        char link[128]{};
        assert(readlink(("/proc/self/fd/"+std::to_string(fd)).c_str(),link,sizeof link-1)>0);
        unsigned id=0;
        for (int step=0;step<3;++step) {
            auto get=[&](){
                tcp_info t{};
                socklen_t n=sizeof t;
                assert(!getsockopt(fd,IPPROTO_TCP,TCP_INFO,&t,&n));
                return decode(&t,n);
            };
            sampler.links.peers[{task.id,fd}]={link,step==2?11u:10u,1,0};
            auto begin=Clock::now();
            auto a=get();
            auto text=sampler.sample({{task.id,task.start}},++tick*1000,1000);
            auto b=get();
            int bytes=-1;
            assert(!ioctl(fd,TIOCOUTQ,&bytes) && bytes==0);
            auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-begin).count();
            assert(text.find("127.0.")==string::npos && text.find("socket:")==string::npos);
            auto rows=View{text}["items"].items();
            if (rows.size()!=2) std::cerr<<text<<std::endl;
            assert(rows.size()==2);
            auto r=rows[0]["client_index"].present()?rows[0]:rows[1];
            assert(r["client_index"].value()==0 && r["send_bytes"].value()==bytes);
            if (r["state"].text()=="ok") {
                assert(a.retrans && a.retrans==b.retrans && *a.retrans==r["retrans_total"].value());
                assert(a.rtt==b.rtt && a.rtt==r["rtt_ms"].value() && a.cwnd==r["cwnd_segments"].value());
                assert(r["retrans_delta"].value()==(step==1?0:-1));
            } else assert(!r["retrans_delta"].present());
            unsigned next=r["id"].value();
            assert((step==1)==(next==id));
            id=next;
            std::cout<<"round="<<round<<" step="<<step<<" bracket_us="<<elapsed
                     <<" direct_rtt_ms="<<number(a.rtt)<<" direct_retrans="<<*a.retrans
                     <<" direct_cwnd="<<number(a.cwnd)<<" outq="<<bytes<<" "<<r.raw<<std::endl;
        }
        close(fd);
        close(peer);
        auto gone=sampler.sample({{task.id,task.start}},++tick*1000,1000);
        assert(View{gone}["items"].items().empty());
        assert(View{sampler.sample({{task.id,task.start+1}},0,1000)}["status"].text()=="namespace_or_changed");
    }
    sampler.budget_ms=0;
    assert(View{sampler.sample({{task.id,task.start}},0,1000)}["status"].text()=="limited");
    close(listenfd);
}
int main() {
    counters();
    compare(AF_INET);
    compare(AF_INET6);
    std::cout<<"PASS TCP identity, counters, direct socket comparison and cleanup\n";
}
