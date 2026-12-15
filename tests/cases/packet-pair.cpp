// A private player fixture. Use an isolated Linux network namespace with only lo.
// Pass a fixed H.264 access unit to drive the same byte stream in every run.
#include "active.hpp"
#include "../../packet/model.hpp"
#include <arpa/inet.h>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <thread>

using namespace edge;
using Clock=std::chrono::steady_clock;
namespace {
struct Pair {
    int listener=-1,client=-1,server=-1;
    sockaddr_in addr{};
    Pair() {
        listener=socket(AF_INET,SOCK_STREAM,0);
        client=socket(AF_INET,SOCK_STREAM,0);
        addr.sin_family=AF_INET;
        addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        auto* ptr=reinterpret_cast<sockaddr*>(&addr);
        socklen_t size=sizeof addr;
        int mss=1200,rx=16384;
        assert(!setsockopt(client,IPPROTO_TCP,TCP_MAXSEG,&mss,sizeof mss));
        assert(!setsockopt(client,SOL_SOCKET,SO_RCVBUF,&rx,sizeof rx));
        assert(!bind(client,ptr,size) && !bind(listener,ptr,size));
        assert(!listen(listener,1) && !getsockname(listener,ptr,&size));
    }
    void establish() {
        assert(!connect(client,reinterpret_cast<sockaddr*>(&addr),sizeof addr));
        server=accept(listener,nullptr,nullptr);
        int fast=1;
        assert(server>=0 && !setsockopt(server,IPPROTO_TCP,TCP_NODELAY,&fast,sizeof fast));
        assert(!fcntl(server,F_SETFD,FD_CLOEXEC));
    }
    ~Pair() { close(listener);close(client);if(server>=0)close(server); }
};
void transfer(int fd,const string& data) {
    size_t offset=0;
    while (offset<data.size()) {
        auto n=send(fd,data.data()+offset,data.size()-offset,MSG_NOSIGNAL);
        assert(n>0);
        offset+=n;
    }
}
void verify(int fd,const string& data) {
    string buf(data.size(),0);
    auto n=recv(fd,buf.data(),buf.size(),MSG_WAITALL);
    assert(n==ssize_t(data.size()) && buf==data);
}
}
int main(int argc,char** argv) {
    assert(argc==3);
    const string mode=argv[1];
    std::ifstream src(argv[2],std::ios::binary);
    string media((std::istreambuf_iterator<char>(src)),{});
    assert(media.size()>16384 && media.size()<=1048576);
    Pair pair;
    const bool existing=mode=="idle" || mode=="late" || mode=="cancel" || mode=="disconnect";
    if (existing) pair.establish();
    int input[2],output[2];
    assert(!pipe(input) && !pipe(output));
    auto begin=Clock::now();
    int pid=fork();
    assert(pid>=0);
    if (!pid) {
        assert(dup2(input[0],STDIN_FILENO)>=0 && dup2(output[1],STDOUT_FILENO)>=0);
        close(input[0]);close(input[1]);close(output[0]);close(output[1]);
        string a=std::to_string(pair.client),b=std::to_string(pair.listener);
        const char* limit=mode=="idle"?"1":"6";
        if (existing) {
            close(pair.listener);
            execl("build/edgescope-capture","edgescope-capture","--socket-fd",a.c_str(),
                  "--interface","lo","--seconds",limit,nullptr);
        } else {
            execl("build/edgescope-capture","edgescope-capture","--socket-fd",a.c_str(),
                  "--loopback-listener",b.c_str(),"--interface","lo","--seconds",limit,
                  "--max-records",mode=="records"?"4":"50000",
                  "--max-bytes",mode=="bytes"?"1024":"16777216",nullptr);
        }
        _exit(127);
    }
    close(input[0]);close(output[1]);
    auto* stream=fdopen(output[0],"r");
    assert(stream);
    char buf[2048];
    auto header=fgets(buf,sizeof buf,stream);
    if (mode=="denied") {
        int code;
        assert(!header && waitpid(pid,&code,0)==pid && WIFEXITED(code) && WEXITSTATUS(code)==2);
        std::cerr<<"PASS unavailable without privileges\n";
        return 0;
    }
    assert(header && string(buf).find("edgescope-packets/1")!=string::npos);
    std::cout<<header;
    bool busy=false;
    try {ActiveLease lease;} catch (const std::runtime_error&) {busy=true;}
    assert(busy);
    int count=0;
    string tail;
    uint64_t bytesObserved=0;
    if (mode=="reader") fclose(stream);
    std::thread drain([&] {
        if (mode=="reader") return;
        char line[2048];
        while (fgets(line,sizeof line,stream)) {
            std::cout<<line;
            string s(line);
            s.pop_back();
            if (View{s}["end"].present()) {tail=s;break;}
            auto r=packet::parse(s);
            if (r.dir==1) bytesObserved+=r.len;
            ++count;
        }
        fclose(stream);
    });
    int peak=0;
    int64_t received=0;
    double elapsed=0;
    unsigned retrans=0;
    if (mode=="cancel") assert(write(input[1],"x",1)==1);
    else if (mode=="disconnect") {close(input[1]);input[1]=-1;}
    else if (mode=="idle") {
        Pair another;
        another.establish();
        transfer(another.server,media);verify(another.client,media);
    } else if (mode!="reader") {
        if (!existing) pair.establish();
        const auto start=Clock::now();
        std::thread sender([&] {
            for (unsigned k=0;k<30;k++) {
                std::this_thread::sleep_until(start+std::chrono::microseconds(33333*k));
                transfer(pair.server,media);
                int q;
                assert(!ioctl(pair.server,TIOCOUTQ,&q));
                peak=std::max(peak,q);
            }
        });
        for (int k=0;k<30;k++) {
            if (mode=="slow") std::this_thread::sleep_for(std::chrono::milliseconds(66));
            verify(pair.client,media);
            received+=media.size();
        }
        elapsed=std::chrono::duration<double>(Clock::now()-start).count();
        sender.join();
        tcp_info t{};
        socklen_t n=sizeof t;
        assert(!getsockopt(pair.server,IPPROTO_TCP,TCP_INFO,&t,&n));
        retrans=t.tcpi_total_retrans;
        shutdown(pair.server,SHUT_WR);
        shutdown(pair.client,SHUT_WR);
    }
    int code;
    rusage u{};
    assert(wait4(pid,&code,0,&u)==pid && WIFEXITED(code));
    auto ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
    drain.join();
    if(input[1]>=0) close(input[1]);
    ActiveLease released;
    if (mode=="reader") {
        assert(WEXITSTATUS(code)==1 && ms<2000);
        std::cerr<<"PASS reader closed ms="<<ms<<'\n';return 0;
    }
    auto v=View{tail};
    auto reason=v["end"].text();
    std::cerr<<"mode="<<mode<<" cause="<<reason<<" records="<<count<<" ms="<<ms
             <<" cpu_ms="<<(u.ru_utime.tv_sec+u.ru_stime.tv_sec)*1000+
                (u.ru_utime.tv_usec+u.ru_stime.tv_usec)/1000.
             <<" hwm_kib="<<u.ru_maxrss<<" read_bytes="<<received
             <<" read_Bps="<<(elapsed?received/elapsed:0)<<" outq_peak="<<peak
             <<" observed_bytes="<<bytesObserved<<" tcp_retrans="<<retrans<<'\n';
    assert(!WEXITSTATUS(code) && v["count"].value()==count);
    if (mode=="idle") assert(reason=="time" && count==0 && ms<3000);
    else if (mode=="cancel" || mode=="disconnect" || mode=="bytes" || mode=="records") {
        assert(reason==mode && ms<2000);
        if (mode=="records") assert(count==4);
        if (mode=="bytes") assert(v["wire_bytes"].value()<=1024);
    } else assert(reason=="closed" && received==int64_t(media.size())*30);
}
