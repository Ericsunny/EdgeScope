#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace edge::timeline {
using Bytes=std::vector<uint8_t>;
struct Span { uint64_t lo,hi,sequence; };
struct Unit {
    uint32_t ssrc=0;
    unsigned channel=0;
    uint64_t timestamp=0;
    bool complete=true;
    unsigned missing=0;
    std::vector<Span> packets;
    Bytes annex;
    uint64_t digest() const {
        uint64_t h=14695981039346656037ull;
        for (auto b:annex) h=(h^b)*1099511628211ull;
        return h;
    }
};

// One instance per connection, one negotiated H.264 track. Offset zero is
// the first RTSP response byte. Never guess framing from a '$' inside a NAL.
class Stream {
    static constexpr size_t maxBody=65536, maxHeader=8192, maxUnit=4*1024*1024;
    static constexpr size_t maxAhead=256*1024;
    std::function<void(const Unit&)> emit;
    std::map<uint64_t,Bytes> pending;
    size_t queued=0;
    uint64_t cursor=0, sequence=0, timestamp=0;
    uint32_t base,ssrc=0;
    int rtp=-1,rtcp=-1,fu=-1;
    std::optional<uint32_t> advertised;
    bool legacy=false;
    void transportSource(const std::string &value){
        auto pos=value.find(";ssrc=");
        advertised.reset();
        legacy=false;
        if(pos==value.npos)return;
        pos+=6;
        auto token=value.substr(pos,value.find(';',pos)-pos);
        // RFC 2326 §12.39 has exactly eight hex digits, even if all are
        // numeric. Older S26 emits variable-width unsigned decimal.
        legacy=token.size()!=8;
        const char *alphabet=legacy?"0123456789":"0123456789abcdef";
        check(!token.empty()&&token.size()<=10&&token.find_first_not_of(alphabet)==token.npos&&
              value.find(";ssrc=",pos)==value.npos,"bad SSRC parameter");
        auto parsed=std::stoull(token,nullptr,legacy?10:16);
        check(parsed<=UINT32_MAX,"SSRC overflow");
        advertised=uint32_t(parsed);
    }
    bool started=false,closed=false;
    Bytes buf;
    Unit au;
    static unsigned u16(const uint8_t *p){return (p[0]<<8)|p[1];}
    static uint32_t u32(const uint8_t *p){return (uint32_t(u16(p))<<16)|u16(p+2);}
    static void check(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
    static int decimal(const std::string &s){
        check(!s.empty()&&s.size()<=6&&s.find_first_not_of("0123456789")==s.npos,"bad length/channel");
        return std::stoi(s);
    }
    size_t text(const uint8_t *data,size_t n){
        constexpr char end[]="\r\n\r\n";
        auto stop=std::search(data,data+n,end,end+4);
        if(stop==data+n){check(n<maxHeader,"RTSP header limit");return 0;}
        size_t len=stop-data+4;
        check(len<=maxHeader,"RTSP header limit");
        std::string h(reinterpret_cast<const char*>(data),len);
        check(h.rfind("RTSP/1.0 200 ",0)==0,"expected RTSP/1.0 success");
        std::transform(h.begin(),h.end(),h.begin(),[](unsigned char c){return std::tolower(c);});
        bool length=false;
        size_t body=0;
        for(auto pos=h.find("\r\n")+2;pos<len-2;){
            auto e=h.find("\r\n",pos);
            auto field=h.substr(pos,e-pos);
            auto colon=field.find(':');
            check(colon!=field.npos,"bad RTSP header");
            auto name=field.substr(0,colon);
            auto val=field.substr(colon+1);
            val.erase(0,val.find_first_not_of(" \t"));
            val.erase(val.find_last_not_of(" \t")+1);
            if(name=="content-length"){
                check(!length,"duplicate length");
                length=true;
                body=decimal(val);
                check(body<=maxBody,"RTSP body limit");
            }else if(name=="transport"){
                auto i=val.find(";interleaved=");
                check(val.rfind("rtp/avp/tcp;",0)==0&&i!=val.npos,"missing channel pair");
                auto pair=val.substr(i+13);
                pair=pair.substr(0,pair.find(';'));
                auto dash=pair.find('-');
                check(dash!=pair.npos,"bad channel pair");
                int a=decimal(pair.substr(0,dash)), b=decimal(pair.substr(dash+1));
                check(a<256&&b<256&&a!=b&&!started,"bad transport change");
                transportSource(val);
                rtp=a;rtcp=b;
            }
            pos=e+2;
        }
        return n<len+body?0:len+body;
    }
    void flush(bool marker){
        if(au.packets.empty())return;
        au.complete=au.complete&&marker&&fu<0&&!au.annex.empty();
        emit(au);
        au=Unit{};
        fu=-1;
    }
    void payload(const uint8_t *p,size_t n){
        check(n>0&&!(p[0]&0x80),"bad NAL");
        auto type=p[0]&31;
        check(au.annex.size()+n+5<=maxUnit,"access unit limit");
        auto start=[&]{au.annex.insert(au.annex.end(),{0,0,0,1});};
        if(type>=1&&type<=23){
            if(fu>=0)au.complete=false;
            fu=-1;
            start();
        }else if(type==28){
            check(n>2&&!(p[1]&32)&&(p[1]&31)>0&&(p[1]&31)<24&&(p[1]&192)!=192,"bad FU-A");
            const int nal=(p[0]&224)|(p[1]&31);
            if(p[1]&128){
                if(fu>=0)au.complete=false;
                fu=nal;
                start();
                au.annex.push_back(nal);
            }else if(fu!=nal)au.complete=false;
            if(p[1]&64)fu=-1;
            p+=2;n-=2;
        }else throw std::runtime_error("unsupported H.264 packet");
        au.annex.insert(au.annex.end(),p,p+n);
    }
    void packet(const uint8_t *p,size_t n,uint64_t lo){
        check(n>=12&&p[0]>>6==2&&(p[1]&127)==96,"expected H.264 PT 96");
        size_t h=12+4*(p[0]&15);
        check(h<=n,"short CSRC");
        if(p[0]&16){
            check(h+4<=n,"short extension");
            h+=4+4*u16(p+h+2);
            check(h<=n,"extension overflow");
        }
        size_t pad=(p[0]&32)?p[n-1]:0;
        check((!(p[0]&32)||pad)&&h+pad<n,"bad padding");
        auto ts=u32(p+4), id=u32(p+8);
        unsigned seq=u16(p+2),gap=0;
        if(!started){
            sequence=seq;timestamp=ts;ssrc=id;started=true;
        }else{
            check(id==ssrc,"SSRC changed");
            unsigned d=uint16_t(seq-sequence);
            uint32_t dt=ts-timestamp;
            check(d&&d<32768&&dt<0x80000000u,"ambiguous RTP order");
            sequence+=d;timestamp+=dt;
            gap=d-1;
        }
        if(!au.packets.empty()&&timestamp!=au.timestamp)flush(false);
        au.ssrc=id;au.channel=rtp;au.timestamp=timestamp;
        if(gap){au.complete=false;au.missing+=gap;}
        check(au.packets.size()<8192,"too many fragments");
        au.packets.push_back({lo,lo+4+n,sequence});
        payload(p+h,n-h-pad);
        if(p[1]&128)flush(true);
    }
    void ordered(const uint8_t *data,size_t n){
        buf.insert(buf.end(),data,data+n);
        size_t used=0;
        while(used<buf.size()){
            auto p=buf.data()+used;
            size_t left=buf.size()-used;
            if(*p!='$'){
                auto k=text(p,left);
                if(!k)break;
                used+=k;
                continue;
            }
            if(left<4)break;
            size_t len=u16(p+2);
            check(len>0&&(p[1]==rtp||p[1]==rtcp),"unnegotiated channel");
            if(left<4+len)break;
            if(p[1]==rtp)packet(p+4,len,cursor-buf.size()+used);
            else check(len>=4&&(p[4]>>6)==2,"bad RTCP");
            used+=4+len;
        }
        buf.erase(buf.begin(),buf.begin()+used);
        check(buf.size()<=maxHeader+maxBody,"framing limit");
    }
public:
    explicit Stream(uint32_t first,std::function<void(const Unit&)> output)
        :emit(std::move(output)),base(first){}
    std::optional<uint32_t> advertisedSource()const{return advertised;}
    bool legacyDecimal()const{return legacy;}
    uint64_t bytes()const{return cursor;}
    // seq is the TCP sequence of the first payload byte, excluding SYN.
    // Ordered socket reads can pass their running byte count with base zero.
    void feed(uint32_t seq,const uint8_t *p,size_t n){
        check(!closed,"session ended");
        closed=true; // all errors are terminal
        check(n&&n<=65536,"chunk size");
        auto d=int32_t(seq-base-uint32_t(cursor));
        if(d<0){
            auto trim=std::min(n,size_t(-int64_t(d)));
            p+=trim;n-=trim;d=0;
        }
        if(n){
            uint64_t lo=cursor+d,hi=lo+n;
            check(hi-cursor<=maxAhead,"TCP gap limit");
            auto i=pending.lower_bound(lo);
            if(i!=pending.begin())--i;
            for(;i!=pending.end()&&i->first<hi;++i){
                auto a=std::max(lo,i->first),b=std::min(hi,i->first+i->second.size());
                if(a<b)check(std::equal(p+(a-lo),p+(b-lo),i->second.data()+(a-i->first)),"conflicting TCP overlap");
            }
            if(d){
                auto &v=pending[lo];
                if(n>v.size()){queued+=n-v.size();v.assign(p,p+n);}
                check(queued<=maxAhead&&pending.size()<=1024,"reorder limit");
            }else{
                cursor+=n;ordered(p,n);
                while(!pending.empty()&&pending.begin()->first<=cursor){
                    auto item=pending.extract(pending.begin());
                    auto &v=item.mapped();
                    queued-=v.size();
                    size_t skip=cursor-item.key();
                    if(skip<v.size()){cursor+=v.size()-skip;ordered(v.data()+skip,v.size()-skip);}
                }
            }
        }
        closed=false;
    }
    bool finish(){
        check(!closed,"session ended");
        closed=true;
        flush(false);
        return buf.empty()&&pending.empty();
    }
};
} // namespace edge::timeline
