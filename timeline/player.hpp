#pragma once
#include "active.hpp"
#include "record.hpp"
#include <chrono>
#include <poll.h>
#include <unistd.h>

namespace edge::timeline {
// On the player's own socket only. No capture interface, decoder or media file.
class Player {
    ActiveLease lease;
    uint64_t received=0;
    size_t written=0;
    void sendLine(const std::string &line){
        written+=line.size();
        if(written>4*1024*1024)throw std::runtime_error("timeline output limit");
        for(size_t at=0;at<line.size();){
            pollfd out{STDOUT_FILENO,POLLOUT,0};
            if(poll(&out,1,0)<=0)throw std::runtime_error("timeline output blocked");
            auto n=write(STDOUT_FILENO,line.data()+at,std::min<size_t>(4096,line.size()-at));
            if(n<=0)throw std::runtime_error("timeline output closed");
            at+=n;
        }
    }
    Stream stream{0,[this](const Unit &u){sendLine(record(u,0,received,0,false));}};
public:
    void response(const std::string &s){
        stream.feed(stream.bytes(),reinterpret_cast<const uint8_t*>(s.data()),s.size());
    }
    void begin(){
        auto id=stream.advertisedSource();
        std::string value=id?std::to_string(*id):"null";
        std::string format=!id?"null":stream.legacyDecimal()?"\"decimal\"":"\"hex8\"";
        sendLine("{\"kind\":\"session\",\"advertised\":"+value+",\"ssrc_format\":"+format+"}\n");
    }
    void readBlock(const char *p,size_t n){
        received=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        stream.feed(stream.bytes(),reinterpret_cast<const uint8_t*>(p),n);
    }
    void finish(){
        bool aligned=stream.finish();
        sendLine(std::string("{\"kind\":\"end\",\"record_aligned\":")+(aligned?"true":"false")+"}\n");
    }
};
}
