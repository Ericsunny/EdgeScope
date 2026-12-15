#pragma once
#include "stream.hpp"
#include <cstdio>
#include <sstream>

namespace edge::timeline {
// No payload or peer addresses. Each pair represents one interleaved RTP
// record, not any RTCP or text between the first and last packet.
inline std::string record(const Unit &u,unsigned connection,uint64_t receive,uint64_t decode=0,bool fingerprint=true){
    std::ostringstream s;
    s<<"{\"kind\":\"unit\",\"connection\":"<<connection<<",\"channel\":"<<u.channel
     <<",\"ssrc\":"<<u.ssrc<<",\"timestamp\":"<<u.timestamp<<",\"first\":"<<u.packets.front().sequence
     <<",\"missing\":"<<u.missing<<",\"complete\":"<<(u.complete?"true":"false")
     <<",\"receive_ns\":"<<receive
     <<",\"decode_ns\":"<<(decode?std::to_string(decode):"null")<<",\"display_ns\":null,\"packets\":[";
    bool comma=false;
    for(const auto &p:u.packets){
        if(comma)s<<',';
        comma=true;
        s<<'['<<p.lo<<','<<p.hi<<','<<p.sequence<<']';
    }
    s<<"]";
    if(fingerprint)s<<",\"hash\":\""<<std::hex<<u.digest()<<"\"";
    s<<"}\n";
    return s.str();
}
}
