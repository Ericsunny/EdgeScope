#pragma once
#include "model.hpp"
#include <cstring>

namespace edge::packet {
inline uint16_t u16(const uint8_t* b) {return uint16_t(b[0])*256+b[1];}
inline uint32_t u32(const uint8_t* b) {return (uint32_t(u16(b))<<16)+u16(b+2);}
struct Endpoint { uint32_t ip; uint16_t port; };
struct Space {
    std::optional<uint32_t> base;
    int64_t high=0;
    int64_t relative(uint32_t raw) {
        if (!base) base=raw;
        uint32_t diff=raw-(*base+uint32_t(high));
        int64_t n=high+(diff<=INT32_MAX?int64_t(diff):int64_t(diff)-(1LL<<32));
        high=std::max(high,n);
        return n;
    }
};
enum class Result {ok,foreign,short_header,invalid,changed};
struct Decoder {
    Endpoint ends[2];
    Space space[2];
    std::optional<uint32_t> initial[2];
    bool started=false;
    bool ended[2]{};
    Decoder(Endpoint a,Endpoint b):ends{a,b}{}
    Result decode(const uint8_t* frame,size_t cap,size_t wire,int64_t us,Row& r) {
        // DLT_EN10MB with untagged IPv4. Only TCP headers are ever exported.
        if (cap<34) return Result::short_header;
        if (u16(frame+12)!=0x0800) return Result::foreign;
        const auto* ip=frame+14;
        size_t ihl=(ip[0]&15)*4,total=u16(ip+2);
        if ((ip[0]>>4)!=4 || ihl<20 || ip[9]!=6 || (u16(ip+6)&0x3fff) ||
            total<ihl+20 || wire<14+total) return Result::invalid;
        if (cap<14+ihl+20) return Result::short_header;
        const auto* tcp=ip+ihl;
        auto match=[&](int d) {
            return u32(ip+12)==ends[d].ip && u32(ip+16)==ends[1-d].ip &&
                   u16(tcp)==ends[d].port && u16(tcp+2)==ends[1-d].port;
        };
        int dir=match(0)?0:match(1)?1:-1;
        if (dir<0) return Result::foreign;
        size_t thl=(tcp[12]>>4)*4;
        if (thl<20 || total<ihl+thl) return Result::invalid;
        if (cap<14+ihl+thl) return Result::short_header;
        Row q;
        q.dir=dir;q.us=us;q.flags=tcp[13];q.win=u16(tcp+14);q.len=total-ihl-thl;
        if ((q.flags&syn) && (started || (initial[dir] && *initial[dir]!=u32(tcp+4))))
            return Result::changed;
        auto local=space[dir],peer=space[1-dir];
        q.seq=local.relative(u32(tcp+4));
        if (q.flags&ack) q.ackno=peer.relative(u32(tcp+8));
        for (size_t i=20;i<thl;) {
            auto kind=tcp[i++];
            if (!kind) break;
            if (kind==1) continue;
            if (i>=thl || tcp[i]<2 || i+tcp[i]-1>thl) return Result::invalid;
            size_t n=tcp[i++]-2;
            if (kind==3) {
                if (n!=1 || !(q.flags&syn) || tcp[i]>14) return Result::invalid;
                q.scale=tcp[i];
            } else if (kind==8) {
                if (n!=8) return Result::invalid;
                q.timestamps=true;
            } else if (kind==5) {
                if (n<8 || n%8 || n>32 || !(q.flags&ack) || !q.sacks.empty()) return Result::invalid;
                auto blocks=peer;
                for (size_t k=i;k<i+n;k+=8) {
                    int64_t l=blocks.relative(u32(tcp+k)),h=blocks.relative(u32(tcp+k+4));
                    if (h<=l || h-l>INT32_MAX) return Result::invalid;
                    q.sacks.emplace_back(l,h);
                }
            }
            i+=n;
        }
        if (q.flags&syn) initial[dir]=u32(tcp+4);
        else started=true;
        if (q.flags&fin) ended[dir]=true;
        space[dir]=local;space[1-dir]=peer;
        r=std::move(q);
        return Result::ok;
    }
};
} // namespace edge::packet
