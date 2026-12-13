#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <ostream>
#include <sys/syscall.h>
#include <unistd.h>

namespace edge {
// One buffer per thread, dumped after join. Use the same numeric id for
// every acquisition of one mutex. Do not reuse it within a recording.
struct LockSpan { long tid; uint64_t id, request, acquired, releasing; };
template<size_t N> struct LockLog {
    std::array<LockSpan,N> data{};
    size_t size=0, lost=0;
    void record(LockSpan row) noexcept {
        if(size<N) data[size++]=row;
        else ++lost;
    }
    void write(std::ostream& out) const {
        for(size_t i=0;i<size;i++){
            const auto& x=data[i];
            out<<"{\"schema\":\"edgescope/lock/1\",\"tid\":"<<x.tid
               <<",\"lock\":\""<<x.id<<"\",\"request\":\""<<x.request
               <<"\",\"acquired\":\""<<x.acquired<<"\",\"release\":\""<<x.releasing<<"\"}\n";
        }
    }
};
template<size_t N> class TimedLock {
    std::mutex& mutex;
    LockLog<N>& log;
    LockSpan span;
    static uint64_t time() noexcept {
        using namespace std::chrono;
        return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    }
public:
    TimedLock(std::mutex& m,uint64_t id,LockLog<N>& l):
        mutex(m),log(l),span{syscall(SYS_gettid),id,time(),0,0}{
        mutex.lock();
        span.acquired=time();
    }
    TimedLock(const TimedLock&)=delete;
    ~TimedLock(){
        span.releasing=time();
        mutex.unlock();
        log.record(span);
    }
};
template<class... Logs> void write_locks(std::ostream& out,const Logs&... logs){
    (logs.write(out),...);
    out<<"{\"schema\":\"edgescope/lock-end/1\",\"pid\":"<<getpid()
       <<",\"count\":"<<(logs.size+...)<<",\"lost\":"<<(logs.lost+...)<<"}\n";
}
}
