#include <unistd.h>
#include <cstdlib>
// All five names are confined to this disposable fixture.
extern "C" {
__attribute__((noinline)) int rga_scale_to() {return usleep(1000);}
__attribute__((noinline)) int rknn_run() {return usleep(6000);}
__attribute__((noinline)) int rknn_outputs_get() {return usleep(3000);}
__attribute__((noinline)) int rknn_outputs_release() {return usleep(500);}
__attribute__((noinline)) int npu_infer() {
    int a=rknn_run(),b=rknn_outputs_get();
    usleep(2000);
    int c=rknn_outputs_release();
    return a+b+c;
}
}
int main(int argc,char** argv) {
    alarm(argc==2?std::atoi(argv[1]):15);
    while (rga_scale_to()==0 && npu_infer()==0) usleep(20000);
}
