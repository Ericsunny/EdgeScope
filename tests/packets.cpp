#include "../packet/decode.hpp"
#include <cassert>
#include <fstream>
using namespace edge;
using namespace edge::packet;
namespace {
using Bytes=std::vector<uint8_t>;
void set(Bytes& b,int i,uint32_t n,int width=4) {
    for (int k=width-1;k>=0;--k) {b[i+k]=n;n>>=8;}
}
constexpr uint32_t player=0x7f000001,source=0x7f000002;
Bytes packetBytes(int d,uint32_t seq,uint32_t a,int flags,int len,int window,Bytes opt={}) {
    while (opt.size()%4) opt.push_back(1);
    Bytes b(54+len+opt.size());
    b[12]=8;b[14]=0x45;b[22]=64;b[23]=6;set(b,16,b.size()-14,2);
    set(b,26,d?source:player);set(b,30,d?player:source);
    set(b,34,d?8554:50001,2);set(b,36,d?50001:8554,2);
    set(b,38,seq);set(b,42,a);b[46]=(5+opt.size()/4)*16;b[47]=flags;
    set(b,48,window,2);
    std::copy(opt.begin(),opt.end(),b.begin()+54);
    return b;
}
struct Fixture {
    Decoder decoder{{player,50001},{source,8554}};
    Analyzer analyzer;
    std::ofstream out,pcap;
    unsigned i=0;
    template<class T>void put(T n) {pcap.write(reinterpret_cast<char*>(&n),sizeof n);}
    explicit Fixture(bool save) {
        if (!save) return;
        out.open("fixture.ndjson");pcap.open("synthetic.pcap",std::ios::binary);
        assert(out && pcap);
        out<<R"({"schema":"edgescope-packets/1","side":"player","clock":"relative_us"})"<<'\n';
        put(0xa1b2c3d4u);put(uint16_t(2));put(uint16_t(4));put(0u);put(0u);put(65535u);put(1u);
    }
    void row(int d,uint32_t seq,uint32_t a,int flags,int len,int window,Bytes opt={}) {
        auto b=packetBytes(d,seq,a,flags,len,window,opt);
        Row r;
        assert(decoder.decode(b.data(),b.size(),b.size(),i*1000,r)==Result::ok);
        assert(parse(r.encode()).encode()==r.encode());
        assert(r.dir==d && r.len==len && r.win==window && r.flags==flags);
        if (out.is_open()) {
            out<<r.encode()<<'\n';
            put(1u);put(i*1000);put(unsigned(b.size()));put(unsigned(b.size()));
            pcap.write(reinterpret_cast<char*>(b.data()),b.size());
        }
        analyzer.consume(r);
        ++i;
    }
};
}
int main(int argc,char** argv) {
    Fixture f(argc==2 && string(argv[1])=="--fixture");
    constexpr uint32_t x=2000,y=0xfffffff0;
    f.row(0,x,0,syn,0,1000,{3,3,3,4,2});
    f.row(1,y,x+1,syn|ack,0,1200,{3,3,2,4,2});
    f.row(0,x+1,y+1,ack,0,800);
    assert(f.analyzer.established);
    f.row(1,y+1,x+1,ack,32,1200,{8,10,0,0,0,1,0,0,0,2});
    f.row(0,x+1,y+33,ack,0,1000);
    f.row(1,y+65,x+1,ack,32,1200);
    Bytes sack={5,10,0,0,0,0,0,0,0,0};
    set(sack,2,y+65);set(sack,6,y+97);
    f.row(0,x+1,y+33,ack,0,800,sack);
    assert(f.analyzer.sackGaps==1 && f.analyzer.holes==1);
    f.row(1,y+33,x+1,ack,32,1200);
    assert(f.analyzer.late==1 && !f.analyzer.overlap && f.analyzer.dirs[1].high==97);
    f.row(1,y+33,x+1,ack,32,1200);
    assert(f.analyzer.overlap==32);
    f.row(0,x+1,y+97,ack,0,0);
    f.row(0,x+1,y+97,ack,0,128);
    assert(f.analyzer.zero==1 && f.analyzer.reopened==1);
    if (f.out.is_open()) f.out<<R"({"end":"closed","count":11,"wire_bytes":0,"incomplete":0,"drops":null,"if_drops":null,"elapsed_ms":11})"<<'\n';
    Row r;
    auto b=packetBytes(0,1,2,ack,0,300);
    assert(f.decoder.decode(b.data(),44,b.size(),0,r)==Result::short_header);
    b[46]=0x30;
    assert(f.decoder.decode(b.data(),b.size(),b.size(),0,r)==Result::invalid);
    b[46]=0x50;set(b,34,50002,2);
    assert(f.decoder.decode(b.data(),b.size(),b.size(),0,r)==Result::foreign);
    auto newSyn=packetBytes(0,x+100,0,syn,0,64);
    assert(f.decoder.decode(newSyn.data(),54,54,0,r)==Result::changed);
    Analyzer partial;
    Row mid;
    mid.flags=ack;mid.win=123;mid.len=10;
    assert(partial.consume(mid).find("\"window_bytes\":null")!=string::npos);
    partial.consume(mid);
    assert(partial.duplicates==1 && !partial.overlap);
    Analyzer clocks;
    mid.us=2940847;
    clocks.consume(mid);
    mid.us=2940845;
    assert(clocks.consume(mid).find("\"behind_clock_us\":2")!=string::npos);
    assert(clocks.clockBacksteps==1 && parse(mid.encode()).us==2940845);
    bool jump=false;
    mid.us-=maxSkewUs;
    try {clocks.consume(mid);} catch (const std::invalid_argument&) {jump=true;}
    assert(jump);
    Ranges ranges;
    assert(ranges.add(0,20)==0 && ranges.add(40,60)==0 && ranges.add(10,50)==20);
    assert(ranges.add(0,60)==60 && ranges.seen.size()==1);
    for (auto bad:{string("{}"),mid.encode()+" ",string("{\"us\":-1}")}) {
        bool rejected=false;
        try {parse(bad);} catch (const std::invalid_argument&) {rejected=true;}
        assert(rejected);
    }
    std::cout<<"PASS TCP options, wrap, duplicate, holes, partial overlap, ordering, zero window, bounds\n";
}
