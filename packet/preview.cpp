// Optional diagnostic client for the project's own RTSP/TCP /live service.
// Read and discard media. The packet helper is only started by --capture.
#include "core.hpp"
#include "../timeline/player.hpp"
#include <memory>
#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using namespace edge;
using Clock=std::chrono::steady_clock;
volatile sig_atomic_t stop=0;
void halt(int) {stop=1;}
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
struct Session {
    int fd=-1,control=-1,stream=-1;
    pid_t child=-1;
    bool done=false;
    std::unique_ptr<timeline::Player> player;
    ~Session() {
        if (control>=0) close(control);
        if (stream>=0) close(stream);
        if (fd>=0) close(fd);
        if (child>0) {
            int status;
            while (waitpid(child,&status,0)<0 && errno==EINTR) {}
        }
    }
    void connectTo(const string& host) {
        sockaddr_in addr{};
        addr.sin_port=htons(8554);addr.sin_family=AF_INET;
        require(inet_pton(AF_INET,host.c_str(),&addr.sin_addr)==1 && addr.sin_addr.s_addr,
                "expected the test camera IPv4 address");
        fd=socket(AF_INET,SOCK_STREAM,0);
        timeval timeout{2,0};
        require(fd>=0 && !setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout) &&
                !connect(fd,reinterpret_cast<sockaddr*>(&addr),sizeof addr),"camera unavailable");
    }
    bool forward(int timeout) {
        pollfd p{stream,POLLIN,0};
        if (poll(&p,1,timeout)<=0) return false;
        char block[4096];
        auto n=read(stream,block,sizeof block);
        if (n<=0) {done=true;return false;}
        pollfd writer{STDOUT_FILENO,POLLOUT,0};
        require(poll(&writer,1,100)>0 && write(STDOUT_FILENO,block,n)==n,"output closed");
        return true;
    }
    void arm(const string& dev,const string& duration) {
        int in[2],out[2];
        require(!pipe2(in,O_CLOEXEC) && !pipe2(out,O_CLOEXEC),"pipe unavailable");
        const auto sock=std::to_string(fd);
        char self[4096];
        auto size=readlink("/proc/self/exe",self,sizeof self);
        require(size>0 && size<ssize_t(sizeof self),"client path");
        string path(self,size);
        path=path.substr(0,path.rfind('/')+1)+"edgescope-capture";
        child=fork();
        require(child>=0,"cannot start capture");
        if (!child) {
            if (dup2(in[0],0)<0 || dup2(out[1],1)<0) _exit(126);
            execl(path.c_str(),"edgescope-capture","--socket-fd",sock.c_str(),
                  "--interface",dev.c_str(),"--seconds",duration.c_str(),nullptr);
            _exit(127);
        }
        close(in[0]);close(out[1]);control=in[1];stream=out[0];
        require(forward(1500),"capture did not start");
    }
    void request(const string& msg,Clock::time_point end) {
        require(send(fd,msg.data(),msg.size(),MSG_NOSIGNAL)==ssize_t(msg.size()),"RTSP request");
        string reply;
        while (reply.size()<2048 && !stop && Clock::now()<end) {
            pollfd p{fd,POLLIN,0};
            if (poll(&p,1,25)<=0) continue;
            char c;
            require(recv(fd,&c,1,0)==1,"RTSP disconnected");
            reply+=c;
            if (reply.find("\r\n\r\n")!=string::npos) {
                require(reply.find("RTSP/1.0 200")==0,"RTSP refused");
                if(player)player->response(reply);
                return;
            }
        }
        throw std::runtime_error("RTSP header incomplete");
    }
    void run(int seconds) {
        auto end=Clock::now()+std::chrono::seconds(seconds);
        request("SETUP /live/trackID=0 RTSP/1.0\r\nCSeq: 1\r\n"
                "Transport: RTP/AVP/TCP;unicast;interleaved=2-3\r\n\r\n",end);
        request("PLAY /live RTSP/1.0\r\nCSeq: 2\r\n\r\n",end);
        if(player)player->begin();
        uint64_t bytes=0;
        while(!stop && !done && Clock::now()<end) {
            pollfd p[]={{fd,POLLIN,0},{stream,POLLIN,0}};
            if (poll(p,2,25)<=0) continue;
            if (p[1].revents) forward(0);
            if (p[0].revents) {
                char media[32768];
                auto n=recv(fd,media,sizeof media,0);
                if (n<=0) break;
                if(player)player->readBlock(media,n);
                bytes+=n;
            }
        }
        if (child>0) {
            if (stop || Clock::now()<end) {close(control);control=-1;}
            auto limit=Clock::now()+std::chrono::milliseconds(1200);
            while (!done && Clock::now()<limit) forward(25);
            int code;
            require(done && waitpid(child,&code,0)==child,"capture cleanup");
            child=-1;
            require(WIFEXITED(code) && !WEXITSTATUS(code),"capture failed");
        }
        if(player)player->finish();
        std::cerr<<"RTSP interleaved bytes read="<<bytes<<'\n';
        require(bytes>0 || stop,"no media received");
    }
};
}
int main(int argc,char** argv) try {
    for (int sig:{SIGTERM,SIGINT,SIGPIPE,SIGHUP}) std::signal(sig,halt);
    if (argc<2 || argc>6)
        throw std::invalid_argument("usage: edgescope-preview-check CAMERA_IPV4 [--seconds 1..30] [--capture INTERFACE | --timeline]");
    string dev,duration="10";
    bool timelineMode=false;
    for (int i=2;i<argc;) {
        string k=argv[i++];
        if(k=="--timeline"&&!timelineMode){timelineMode=true;continue;}
        if(i==argc)throw std::invalid_argument("missing option value");
        string v=argv[i++];
        if (k=="--seconds") duration=v;
        else if (k=="--capture" && dev.empty() && !v.empty() && v.rfind("--",0)!=0) dev=v;
        else throw std::invalid_argument("unknown option");
    }
    int seconds=parse_int(duration,1,30);
    Session s;
    if(timelineMode){
        require(dev.empty(),"run capture and timeline separately");
        s.player=std::make_unique<timeline::Player>();
    }
    s.connectTo(argv[1]);
    if (!dev.empty()) s.arm(dev,duration);
    s.run(seconds);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<"edgescope-preview-check: "<<e.what()<<'\n';
    return 2;
}
