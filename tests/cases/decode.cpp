// Same-input comparison for the optional camera decoder, no model runtime.
#include "src/detect/yolo.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <stdexcept>
#include <string>
#include <vector>
#ifndef CHECK_ONLY
#include <openssl/evp.h>
#endif

namespace {
constexpr int cases=12;
struct Input {
    std::array<std::vector<int8_t>,YOLO_OUTPUTS> data;
    std::array<yolo_plane,YOLO_OUTPUTS> planes{};
    void fill(unsigned index) {
        uint32_t state=12345+index;
        auto next=[&](){
            state=1664525u*state+1013904223u;
            return state>>8;
        };
        for(unsigned j=0;j<planes.size();++j) {
            unsigned side=80u>>(j/3),cells=side*side;
            unsigned channels=j%3==0?64:j%3==1?80:1;
            auto& row=data[j];
            row.resize(cells*channels);
            const bool scores=channels==80;
            for(auto& x:row)
                x=static_cast<int8_t>(int(next()%(scores?148:256))-128);
            // Include empty, sparse, ties, INT8 extremes and a capacity case.
            if(scores && index) {
                unsigned points=index==cases-1?250:1+2*index;
                for(unsigned k=0;k<points;++k) {
                    unsigned loc=next()%cells;
                    row[(next()%80)*cells+loc]=static_cast<int8_t>(38+next()%90);
                    if(k%5==0) row[loc]=row[79*cells+loc]=127;
                }
            }
            planes[j]={row.data(),cells*channels,channels,side,side,
                       scores?-7:-3,scores?.01f:.02f};
        }
    }
};
struct Output {
    yolo_box boxes[YOLO_LIMIT]{};
    float peak=0;
    int n=0;
    void run(const Input& input,int mode) {
        n=yolo_decode(input.planes.data(),YOLO_OUTPUTS,mode,.45f,boxes,YOLO_LIMIT,&peak);
        if(n<0||n>YOLO_LIMIT)throw std::runtime_error("decode failed");
    }
    void verify(const Output& expected) const {
        static_assert(sizeof(yolo_box)==6*sizeof(float),"unexpected box padding");
        if(n!=expected.n || peak!=expected.peak ||
           std::memcmp(boxes,expected.boxes,n*sizeof(yolo_box)))
            throw std::runtime_error("output mismatch");
    }
};
#ifndef CHECK_ONLY
uint64_t ns(clockid_t clock) {
    timespec t{};
    if(clock_gettime(clock,&t))throw std::runtime_error("clock");
    return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
}
std::string hash(const Input& input) {
    std::vector<int8_t> bytes;
    for(const auto& row:input.data)bytes.insert(bytes.end(),row.begin(),row.end());
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned length=0;
    if(!EVP_Digest(bytes.data(),bytes.size(),digest,&length,EVP_sha256(),nullptr)||length!=32)
        throw std::runtime_error("digest");
    std::string text;
    for(unsigned i=0;i<length;++i) {
        char pair[3];
        std::snprintf(pair,sizeof pair,"%02x",digest[i]);
        text+=pair;
    }
    return text;
}
#endif
} // namespace

int main() try {
    std::array<Input,cases> corpus;
    std::array<Output,cases> reference;
    int total=0;
    for(int i=0;i<cases;++i) {
        corpus[i].fill(i);
        auto& a=reference[i];
        a.run(corpus[i],0);
        Output b;
        b.run(corpus[i],1);
        b.verify(a);
        if((i==0)!=(a.n==0))throw std::runtime_error("fixture coverage");
        total+=a.n;
    }
    std::fprintf(stderr,"verified %d inputs and %d retained boxes\n",cases,total);
#ifndef CHECK_ONLY
    std::array<std::string,cases> ids;
    for(int i=0;i<cases;++i)ids[i]=hash(corpus[i]);
    std::puts("block,position,arm,case,input_sha256,boxes,equal,wall_ns,cpu_ns");
    for(int block=1;block<=3;++block) {
        for(int pos=0;pos<4;++pos) {
            int mode=pos==1||pos==2;
            Output result;
            // Both paths get the same warm-up and input order at each position.
            for(int warm=0;warm<2;++warm) {
                result.run(corpus[warm],mode);
                result.verify(reference[warm]);
            }
            for(int i=0;i<cases;++i) {
                auto start=ns(CLOCK_MONOTONIC),cpu=ns(CLOCK_THREAD_CPUTIME_ID);
                result.run(corpus[i],mode);
                auto used=ns(CLOCK_THREAD_CPUTIME_ID)-cpu,elapsed=ns(CLOCK_MONOTONIC)-start;
                result.verify(reference[i]);
                std::printf("%d,%d,%c,%d,%s,%d,1,%llu,%llu\n",block,pos+1,"AB"[mode],i,
                            ids[i].c_str(),result.n,(unsigned long long)elapsed,(unsigned long long)used);
            }
        }
    }
    for(int i=0;i<cases;++i)
        if(ids[i]!=hash(corpus[i]))throw std::runtime_error("input changed");
    if(std::fflush(stdout))throw std::runtime_error("write");
#endif
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 2;
}
