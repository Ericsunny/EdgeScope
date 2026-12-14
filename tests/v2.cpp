#include "camera.hpp"
#include "view.hpp"
#include <cassert>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

using namespace edge;
using namespace edge::camera;

namespace {
struct Packet {
    Snapshot data;
    size_t bytes=v2_bytes;
};

// Freeze the complete field list, order and token types of a normal S21
// sample. Only frame/result_age are objects, and reject is the sole array.
void contract(View v,string_view fields) {
    assert(!v.raw.empty() && v.raw.front()=='{');
    size_t pos=1;
    std::istringstream names{string(fields)};
    for (string name;names>>name;) {
        if (pos!=1) assert(v.raw.at(pos++)==',');
        const auto key=quote(name)+":";
        assert(v.raw.substr(pos,key.size())==key);
        pos+=key.size();
        const auto end=View::end(v.raw,pos);
        const auto value=v.raw.substr(pos,end-pos);
        if (name=="frame" || name=="result_age") assert(value.at(0)=='{');
        else if (name=="reject") assert(value.at(0)=='[');
        else if (!(name=="max_temp_mc" && value=="null"))
            assert(digits(value.substr(value.at(0)=='-'?1:0)));
        pos=end;
    }
    assert(v.raw.substr(pos)=="}");
}

// A real peer with its own abstract address. No camera devices, installed
// monitor, live supervisor or service-management privileges are needed.
string run(const char* bin,int listener,std::initializer_list<Packet> replies,
           int status,bool direct=false) {
    int channel[2];
    assert(pipe(channel)==0);
    auto owner=std::to_string(getpid()),count=std::to_string(replies.size());
    auto pid=fork();
    assert(pid>=0);
    if (!pid) {
        close(channel[0]);
        if (dup2(channel[1],STDOUT_FILENO)<0) _exit(125);
        close(channel[1]);
        alarm(6);
        const char* args[]={bin,"camera","--supervisor",owner.c_str(),"--count",count.c_str(),
                            "--interval","1",nullptr};
        if (direct) args[1]=bin;
        execv(bin,const_cast<char* const*>(args+(direct?1:0)));
        _exit(126);
    }
    close(channel[1]);
    for (const auto& reply:replies) {
        pollfd incoming{listener,POLLIN,0};
        assert(poll(&incoming,1,4000)==1);
        int fd=accept(listener,nullptr,nullptr);
        assert(fd>=0);
        assert(send(fd,&reply.data,reply.bytes,MSG_NOSIGNAL)==ssize_t(reply.bytes));
        close(fd);
    }
    string output;
    char bytes[4096];
    ssize_t n;
    while ((n=read(channel[0],bytes,sizeof bytes))>0) output.append(bytes,n);
    close(channel[0]);
    int code;
    assert(n==0 && waitpid(pid,&code,0)==pid && WIFEXITED(code) && WEXITSTATUS(code)==status);
    return output;
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    const int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);
    sockaddr_un a{};
    a.sun_family=AF_UNIX;
    auto n=std::snprintf(a.sun_path+1,sizeof a.sun_path-1,
                         "entrance.status.v2.%u.%d",unsigned(geteuid()),getpid());
    assert(n>0 && fd>=0);
    assert(!bind(fd,reinterpret_cast<sockaddr*>(&a),offsetof(sockaddr_un,sun_path)+1+n));
    assert(!listen(fd,4));
    timespec t{};
    assert(!clock_gettime(CLOCK_MONOTONIC,&t));
    Snapshot s{};
    s.version=2; s.length=v2_bytes;
    s.owner=getpid(); s.recorder=getpid(); s.instance=UINT64_MAX;
    s.now_ns=uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
    auto& f=s.frame;
    f.version=2; f.size=sizeof f; f.serial=8; f.instance=s.instance;
    f.phase=2; f.health=f.epoch=f.generation=1;
    f.completed=26; f.received=21; f.accepted=15;
    f.sent_ns=s.now_ns; f.complete_ns=f.valid_ns=s.now_ns-100;
    f.result_source_ns=f.valid_ns-50000000; f.result_ready_ns=f.valid_ns-1;
    f.reject[1]=6;
    auto line=run(argv[1],fd,{{s}},0);
    assert(std::count(line.begin(),line.end(),'\n')==1 && line.back()=='\n');
    View v{string_view(line).substr(0,line.size()-1)};
    contract(v,"schema_version owner recorder instance now_ns pending pending_bytes oldest_s "
               "conflicts queued peak delivered errors retries closing admission scanning "
               "rss_kib fds max_temp_mc frame");
    contract(v["frame"],"serial sent_ns completed dq_ns complete_ns phase epoch driver_seq "
        "recovery_count gaps writer_progress queue_bytes queue_peak sealed failed busy generation "
        "health streak received accepted positive valid_ns stale result_age event segment trigger_seq "
        "admission free_mb preroll_ready admitted opened refused first_us last_us seal_ns preview_stop_ns "
        "skipped lag_packets volume_sample_ms preview_ns writer_ns clients preview_alloc_failures "
        "trigger_kind volume_state encoder_failures return_failures packet_alloc_failures reject");
    contract(v["frame"]["result_age"],"source_ns ready_ns accept_ns src_to_ready_ns "
        "src_to_accept_ns ready_to_accept_ns");
    assert(v["schema_version"].raw=="2" && v["instance"].raw=="18446744073709551615");
    assert(v["frame"]["result_age"]["ready_to_accept_ns"].raw=="1");
    assert(v["frame"]["reject"].raw=="[0,6,0,0,0,0]" && v["frame"]["stale"].raw=="6");
    assert(v["fds"].value()>0 && v["rss_kib"].value()>=0);
    auto start=s;
    start.frame={};
    auto closing=s;
    closing.closing=1; closing.recorder=-1;
    auto stream=run(argv[1],fd,{{start},{closing}},0,true);
    auto at=stream.find('\n');
    assert(std::count(stream.begin(),stream.end(),'\n')==2);
    assert(View{stream}["frame"]["serial"].raw=="0");
    View end{string_view(stream).substr(at+1)};
    assert(end["recorder"].raw=="-1" && end["fds"].raw=="-1" && end["closing"].raw=="1");
    assert(end["frame"]["result_age"].raw=="null");

    auto changed=s;
    changed.instance=changed.frame.instance=42;
    auto partial=run(argv[1],fd,{{s},{changed}},1);
    assert(std::count(partial.begin(),partial.end(),'\n')==1);
    assert(run(argv[1],fd,{{s,v2_bytes-1}},1).empty());
    assert(run(argv[1],fd,{{s,v2_bytes+1}},1).empty());
    auto invalid=s; invalid.owner++;
    assert(run(argv[1],fd,{{invalid}},1).empty());
    invalid=s; invalid.frame.instance=2;
    assert(run(argv[1],fd,{{invalid}},1).empty());
    invalid=s; ++invalid.frame.sent_ns;
    assert(run(argv[1],fd,{{invalid}},1).empty());
    invalid=s; invalid.frame.size=0;
    assert(run(argv[1],fd,{{invalid}},1).empty());
    invalid=s; invalid.version=3;
    assert(run(argv[1],fd,{{invalid}},1).empty());
    close(fd);
    std::cout<<"PASS v2 CLI, numeric JSON, lifetime, startup, closing and rejected packets\n";
}
