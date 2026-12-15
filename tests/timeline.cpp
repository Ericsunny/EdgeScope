#include "../timeline/stream.hpp"
#include <cassert>
#include <iostream>
using namespace edge::timeline;
static Bytes reply(const std::string &extra=""){
    std::string h="RTSP/1.0 200 OK\r\nTransport: RTP/AVP/TCP;unicast;interleaved=2-3\r\n"+extra+"\r\n";
    return {h.begin(),h.end()};
}
static void append(Bytes &a,const Bytes &b){a.insert(a.end(),b.begin(),b.end());}
static Bytes media(int seq,uint32_t ts,bool marker,const Bytes &nal){
    // one CSRC, one extension word, two bytes padding
    Bytes b={'$',2,0,uint8_t(26+nal.size()),0xb1,uint8_t(marker?224:96),uint8_t(seq>>8),uint8_t(seq),
      uint8_t(ts>>24),uint8_t(ts>>16),uint8_t(ts>>8),uint8_t(ts),0,0,0,7,0,0,0,1,
      0xbe,0xde,0,1,'$',1,2,3};
    append(b,nal);append(b,{0,2});return b;
}
static constexpr uint32_t start=0xffffffec;
static std::vector<Unit> parse(const Bytes &b,int split=0){
    std::vector<Unit> got;
    Stream s(start,[&](auto &u){got.push_back(u);});
    if(split<0){
        s.feed(start+17,b.data()+17,b.size()-17);
        s.feed(start+18,b.data()+18,12);
        s.feed(start,b.data(),25);
        s.feed(start,b.data(),b.size());
    }else{
        for(size_t i=0;i<b.size();i+=split?split:b.size())
            s.feed(start+i,b.data()+i,std::min(b.size()-i,split?size_t(split):b.size()));
    }
    assert(s.bytes()==b.size()&&s.finish());return got;
}
template<class F> static void rejects(F f){
    try{f();assert(false);}catch(const std::runtime_error&){}
}
int main(){
    auto setup=[](std::string id){
        auto h=std::string("RTSP/1.0 200 OK\r\nTransport: RTP/AVP/TCP;unicast;interleaved=2-3;ssrc=")+id+"\r\n\r\n";
        Stream s(0,[](auto&){});
        for(auto &c:h)s.feed(s.bytes(),reinterpret_cast<const uint8_t*>(&c),1);
        assert(s.finish());
        return std::make_pair(s.advertisedSource().value(),s.legacyDecimal());
    };
    assert(setup("AFFE0123")==std::make_pair(0xaffe0123u,false));
    assert(setup("12345678")==std::make_pair(0x12345678u,false));
    assert(setup("0000000a")==std::make_pair(10u,false));
    assert(setup("210241480")==std::make_pair(210241480u,true));
    rejects([&]{setup("fffffffff");});
    rejects([&]{setup("4294967296");});
    rejects([&]{setup("AB12");});
    rejects([&]{setup("12;ssrc=12345678");});
    auto input=reply("Content-Length: 4\r\n");append(input,{'$',2,0,0});
    auto lo=input.size();
    append(input,media(65534,0xfffffff0,false,{0x67,'$'}));
    append(input,{'$',3,0,8,128,201,0,1,0,0,0,7});
    append(input,media(65535,0xfffffff0,false,{0x7c,0x85,1,'$'}));
    append(input,media(0,0xfffffff0,true,{0x7c,0x45,2}));
    append(input,media(1,4,true,{0x61,3}));
    const auto expected=parse(input);
    assert(expected.size()==2&&expected[0].packets.front().lo==lo);
    assert(expected[0].annex==Bytes({0,0,0,1,0x67,'$',0,0,0,1,0x65,1,'$',2}));
    for(int j=-1;j<=int(input.size());++j){
        auto u=parse(input,j);
        assert(u.size()==2&&u[0].complete&&u[1].complete&&u[0].packets.size()==3);
        assert(u[0].digest()==expected[0].digest()&&u[1].digest()==expected[1].digest());
        assert(u[1].timestamp==4294967300ull&&u[1].packets[0].sequence==65537&&u[1].packets[0].hi==input.size());
    }
    auto broken=reply();append(broken,media(1,1,false,{0x7c,0x85,1}));
    assert(!parse(broken)[0].complete);
    append(broken,media(3,2,true,{0x61,4}));
    auto v=parse(broken);assert(v.size()==2&&!v[0].complete&&!v[1].complete&&v[1].missing==1);
    auto orphan=reply();append(orphan,media(1,3,true,{0x7c,0x45,1}));
    assert(!parse(orphan)[0].complete);
    rejects([]{parse(reply("Content-Length: 65537\r\n"));});
    rejects([]{parse(Bytes(8192,'a'));});
    rejects([]{parse(media(1,3,true,{1}));});
    for(int i:{1,22,31}){
        auto m=media(1,3,true,{1,2});m[i]=255;
        auto b=reply();append(b,m);rejects([&]{parse(b);});
    }
    uint8_t x=1,y=2;
    Stream gap(0,[](auto&){});
    gap.feed(7,&x,1);assert(!gap.finish());
    Stream conflict(0,[](auto&){});
    conflict.feed(7,&x,1);
    rejects([&]{conflict.feed(7,&y,1);});
    rejects([&]{conflict.feed(0,&x,1);});
    rejects([&]{Stream huge(0,[](auto&){});huge.feed(1<<20,&x,1);});
    std::cout<<"timeline: segmentation, overlap, wrap, FU-A, limits OK\n";
}
