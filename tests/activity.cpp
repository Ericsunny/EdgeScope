#include <thread>
#include <string>
#include <chrono>
#include <unistd.h>
#include <cstdint>
#include <iostream>

// Bounded CPU/sleep fixture. No external I/O except the initial PID.
int main(int argc,char** argv) {
    using namespace std::chrono;
    const bool extended=argc==2 && std::string(argv[1])=="--benchmark";
    if (argc>1 && !extended) return 2;
    auto end=steady_clock::now()+seconds(extended?36:3);
    auto work=[&] {
        volatile uint64_t n=1;
        const int loops=extended?4000000:80000;
        while (steady_clock::now()<end) {
            for (int i=0;i<loops;++i) n=n*3+7;
            std::this_thread::sleep_for(milliseconds(8));
        }
    };
    std::thread other(work);
    std::cout<<getpid()<<std::endl;
    work();
    other.join();
}
