#include "share.hpp"
#include "view.hpp"
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace edge {
namespace {
constexpr size_t limit=128*1024;
bool trusted(int fd) {
    ucred peer{};
    socklen_t size=sizeof(peer);
    return getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&size)==0 && size==sizeof(peer) &&
        peer.uid==geteuid() && peer.gid==getegid();
}
void detach(int keep) {
    if (setsid()<0) _exit(2);
    auto d=opendir("/proc/self/fd");
    if (!d) _exit(2);
    while (auto ent=readdir(d)) {
        int fd=std::atoi(ent->d_name);
        if (fd>2 && fd!=keep && fd!=dirfd(d)) close(fd);
    }
    closedir(d);
    int fd=open("/dev/null",O_RDWR);
    if (fd<0) _exit(2);
    for (int i=0;i<3;++i) if (dup2(fd,i)<0) _exit(2);
    if (fd>2) close(fd);
}
// A binary revision, uid/gid, target and sampling contract form one scope.
// Only basic streams are eligible. A timed subscription owns its own lease.
int connect_or_start(const Options& o,Producer produce) {
    struct stat st{};
    if (stat("/proc/self/exe",&st)) throw std::runtime_error("no collector identity");
    string key=std::to_string(st.st_dev)+"/"+std::to_string(st.st_ino)+"/"+
        std::to_string(o.interval)+"/"+(o.camera?"camera/":"system/")+o.selector+"/"+o.target;
    sockaddr_un address{};
    address.sun_family=AF_UNIX;
    int n=std::snprintf(address.sun_path+1,sizeof(address.sun_path)-1,"edgescope.%u.%u.%zx",
        unsigned(geteuid()),unsigned(getegid()),std::hash<string>{}(key));
    auto len=offsetof(sockaddr_un,sun_path)+1+n;
    auto addr=reinterpret_cast<sockaddr*>(&address);
    for (int i=0;i<10;++i) {
        int sock=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
        if (sock<0) break;
        if (!connect(sock,addr,len)) {
            if (trusted(sock)) return sock;
            close(sock);
            throw std::runtime_error("unexpected collector credentials");
        }
        const int why=errno;
        close(sock);
        if (why!=ECONNREFUSED && why!=ENOENT) break;
        int server=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
        if (server<0) break;
        if (bind(server,addr,len)) {
            const int error=errno;
            close(server);
            if (error!=EADDRINUSE) break;
            usleep(10000);
            continue;
        }
        sock=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
        if (server<=2 || sock<0 || listen(server,16) || connect(sock,addr,len) || !trusted(sock))
            throw std::runtime_error("cannot establish local subscription");
        std::signal(SIGCHLD,SIG_IGN);
        auto child=fork();
        if (child<0) throw std::runtime_error("collector fork failed");
        if (!child) {
            detach(server);
            Options basic=o;
            basic.watch=basic.compact=basic.pipe=false;
            basic.count=0;
            Hub hub(server);
            _exit(produce(basic,&hub));
        }
        close(server);
        return sock;
    }
    throw std::runtime_error("shared collector unavailable or busy");
}
} // namespace

bool Hub::alive() {
    peers.erase(std::remove_if(peers.begin(),peers.end(),[](int fd){
        pollfd p{fd,POLLIN,0};
        if (poll(&p,1,0)<=0) return false;
        close(fd);
        return true;
    }),peers.end());
    for (int i=0;i<16;++i) {
        int fd=accept4(listener,nullptr,nullptr,SOCK_NONBLOCK|SOCK_CLOEXEC);
        if (fd<0) break;
        if (peers.size()>=16 || !trusted(fd)) close(fd);
        else peers.push_back(fd);
    }
    return !peers.empty();
}

void Hub::publish(const string& line) {
    if (line.size()>limit) throw std::runtime_error("snapshot exceeds shared packet limit");
    for (int fd:peers) {
        const auto n=send(fd,line.data(),line.size(),MSG_NOSIGNAL|MSG_DONTWAIT);
        if (n<0 && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR) shutdown(fd,SHUT_RDWR);
    }
}

int subscribe(const Options& o,Producer produce,volatile std::sig_atomic_t& stopping) {
    int fd=connect_or_start(o,produce);
    Panel panel;
    panel.zh=o.chinese;
    Screen screen;
    std::vector<char> buf(limit);
    int count=0;
    while (!stopping) {
        pollfd p[]={{fd,POLLIN,0},{o.pipe?STDIN_FILENO:-1,POLLIN,0}};
        if (poll(p,2,o.interval+5000)<0) {
            if (errno==EINTR) continue;
            throw std::runtime_error("subscription poll failed");
        }
        if (p[1].revents) break;
        string line;
        for (;;) {
            auto n=recv(fd,buf.data(),buf.size(),MSG_DONTWAIT|MSG_TRUNC);
            if (n<=0) break;
            if (size_t(n)>limit) throw std::runtime_error("oversize snapshot");
            line.assign(buf.data(),size_t(n)); // consume only the newest complete packet
        }
        if (line.empty()) throw std::runtime_error("shared stream closed, stalled or full");
        if (o.watch) screen.draw(panel.lines({line}));
        else std::cout<<line<<'\n'<<std::flush;
        if (!std::cout || (o.count && ++count>=o.count)) break;
    }
    close(fd);
    return 0;
}
} // namespace edge
