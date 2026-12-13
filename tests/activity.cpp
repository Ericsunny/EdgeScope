#include <thread>
#include <chrono>
#include <unistd.h>
#include <cstdint>
#include <iostream>

// Bounded CPU/sleep fixture. No external I/O except the initial PID.
int main() {
    using namespace std::chrono;
    auto end=steady_clock::now()+milliseconds(3000);
    auto work=[&] {
        volatile uint64_t n=1;
        while (steady_clock::now()<end) {
            for (int i=0;i<80000;++i) n=n*3+7;
            std::this_thread::sleep_for(milliseconds(8));
        }
    };
    std::thread other(work);
    std::cout<<getpid()<<std::endl;
    work();
    other.join();
}
