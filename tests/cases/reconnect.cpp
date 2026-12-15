#include "diagnostics.hpp"
#include "view.hpp"
#ifdef EDGESCOPE_TCP
#include "tcp.hpp"
#include "system.hpp"
#endif
#include <arpa/inet.h>
#include <cassert>
#include <chrono>
#include <sys/mman.h>

// One fixture, also linkable against P35. The same server FD must be reused.
int main() {
    using namespace edge;
    auto now=[] { return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count(); };
    int file=memfd_create("rkcam-preview-v1",MFD_CLOEXEC);
    int listener=socket(AF_INET,SOCK_STREAM,0);
    sockaddr_in a{};
    a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    auto addr=reinterpret_cast<sockaddr*>(&a);
    socklen_t len=sizeof a;
    assert(file>=0 && listener>=0 && !bind(listener,addr,len) && !listen(listener,1));
    assert(!getsockname(listener,addr,&len));
    diagnostics::Preview p{};
    p.version=1;
#ifdef EDGESCOPE_TCP
    tcp::Sampler sampler;
    Task task;
    assert(task_stat(Files{}.read("/proc/self/stat"),task));
    double old=0;
#endif
    auto emit=[&](const char* phase) {
        p.sample=now();
        assert(pwrite(file,&p,sizeof p,0)==sizeof p);
        Object record;
        record.add("phase",quote(phase));
        record.add("mono_ms",std::to_string(p.sample/1000000));
#ifdef EDGESCOPE_TCP
        record.add("diagnostics",diagnostics::collect(getpid(),getppid(),&sampler.links));
        record.add("tcp",sampler.sample({{task.id,task.start}},p.sample/1000000,1000));
#else
        record.add("diagnostics",diagnostics::collect(getpid(),getppid()));
#endif
        std::cout<<record.str()<<std::endl;
        return record.str();
    };
    int previous=-1;
    for (unsigned gen=1;gen<=2;gen++) {
        int peer=socket(AF_INET,SOCK_STREAM,0);
        assert(peer>=0 && !connect(peer,addr,len));
        int fd=accept(listener,nullptr,nullptr);
        assert(fd>=0 && (previous<0 || previous==fd));
        previous=fd;
        p.count=1;
        p.rows[0]={fd,1,0,gen,gen==1?7u:0u,0,1,3000};
        auto sample=emit("play");
        auto r=View{sample};
        assert(r["diagnostics"]["clients"].items().at(0)["skip"].value()==(gen==1?7:0));
#ifdef EDGESCOPE_TCP
        unsigned linked=0;
        for (auto row:r["tcp"]["items"].items()) if (row["client_index"].present()) {
            assert(row["id"].value()!=old && !row["retrans_delta"].present());
            old=row["id"].value();
            ++linked;
        }
        assert(linked==1);
#endif
        close(fd);
        close(peer);
        auto changed=emit("closed");
        assert(View{changed}["diagnostics"]["clients"].items().at(0)["mode"].text()=="changed");
        assert(View{changed}["tcp"]["items"].items().empty());
        p.count=0;
        assert(View{emit("retired")}["diagnostics"]["clients"].raw=="[]");
    }
    close(listener);
    close(file);
}
