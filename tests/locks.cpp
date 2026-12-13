#include "../trace/locks.hpp"
#include <cassert>
#include <thread>
#include <future>
#include <iostream>

int main(){
    std::mutex m;
    edge::LockLog<2> a,b;
    std::promise<void> ready;
    auto entered=ready.get_future();
    std::thread t([&]{
        edge::TimedLock lock(m,17,a);
        ready.set_value();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    });
    entered.wait();
    { edge::TimedLock lock(m,17,b); }
    t.join();
    assert(a.size==1 && b.size==1 && a.data[0].releasing<=b.data[0].acquired);
    edge::write_locks(std::cout,a,b);
    b.record(b.data[0]); b.record(b.data[0]);
    assert(b.lost==1);
}
