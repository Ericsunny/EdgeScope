#pragma once
#include "core.hpp"
#include "view.hpp"
#include <array>
#include <map>
#include <limits>

namespace edge::packet {
constexpr unsigned maxRecords=50000, maxBytes=16*1024*1024;
constexpr int maxSeconds=30;
// pcap can deliver multi-queue observations slightly out of timestamp order.
// Preserve their actual timestamps and order. The lease uses steady_clock.
constexpr int64_t maxSkewUs=50000;
using std::to_string;
using Range=std::pair<int64_t,int64_t>;
constexpr int fin=1,syn=2,rst=4,ack=16;
struct Row {
    int64_t us=0,seq=0,ackno=0;
    int dir=0,flags=0,len=0,win=0,scale=-1;
    bool timestamps=false;
    std::vector<Range> sacks;
    string encode() const {
        Object o;
        o.add("us",to_string(us));
        o.add("dir",to_string(dir));
        o.add("seq",to_string(seq));
        o.add("ack",flags&ack?to_string(ackno):"null");
        o.add("flags",to_string(flags));
        o.add("len",to_string(len));
        o.add("win",to_string(win));
        o.add("ws",scale>=0?to_string(scale):"null");
        o.add("ts",timestamps?"true":"false");
        Array blocks;
        for (auto [l,r]:sacks) blocks.add("["+to_string(l)+","+to_string(r)+"]");
        o.add("sack",blocks.str());
        return o.str();
    }
};
inline int64_t integer(View v,int64_t lo,int64_t hi) {
    int64_t x=0;
    if (!v.present()) throw std::invalid_argument("missing integer");
    auto end=v.raw.data()+v.raw.size();
    auto n=std::from_chars(v.raw.data(),end,x);
    if(n.ec!=std::errc{} || n.ptr!=end || x<lo || x>hi) throw std::invalid_argument("invalid integer");
    return x;
}
// Only canonical, payload-free records emitted by this helper are accepted.
inline Row parse(const string& line) {
    View v{line};
    constexpr int64_t bound=1LL<<36;
    Row r;
    r.us=integer(v["us"],-maxSkewUs,60000000);
    r.dir=integer(v["dir"],0,1);
    r.seq=integer(v["seq"],-bound,bound);
    r.flags=integer(v["flags"],0,255);
    if (r.flags&ack) r.ackno=integer(v["ack"],-bound,bound);
    r.len=integer(v["len"],0,65535);
    r.win=integer(v["win"],0,65535);
    if (v["ws"].present()) r.scale=integer(v["ws"],0,14);
    r.timestamps=v["ts"].raw=="true";
    for (auto item:v["sack"].items(5)) {
        auto block=item.items(3);
        if (block.size()!=2 || r.sacks.size()>=4) throw std::invalid_argument("invalid SACK");
        int64_t l=integer(block[0],-bound,bound),h=integer(block[1],-bound,bound);
        if (l>=h || h-l>INT32_MAX || !(r.flags&ack)) throw std::invalid_argument("SACK bounds");
        r.sacks.emplace_back(l,h);
    }
    if (r.encode()!=line) throw std::invalid_argument("unexpected packet fields");
    return r;
}

struct Ranges {
    std::map<int64_t,int64_t> seen;
    // Half-open intervals. Overlap is evidence of repeated bytes only.
    int64_t add(int64_t l,int64_t r,Array* repeats=nullptr) {
        auto it=seen.lower_bound(l);
        if (it!=seen.begin() && std::prev(it)->second>=l) --it;
        int64_t n=0;
        while(it!=seen.end() && it->first<=r) {
            int64_t left=std::max(l,it->first),right=std::min(r,it->second);
            n+=right-left;
            if (repeats && left<right)
                repeats->add("["+to_string(left)+","+to_string(right)+"]");
            l=std::min(l,it->first);
            r=std::max(r,it->second);
            it=seen.erase(it);
        }
        seen.emplace(l,r);
        return n;
    }
};
struct Direction {
    Ranges data;
    std::optional<int64_t> maxAck,high,initial;
    int scale=-1;
    bool zero=false;
};
struct Analyzer {
    Direction dirs[2];
    bool request=false,response=false,established=false,closed=false;
    uint64_t overlap=0,holes=0,late=0,sackGaps=0,zero=0,reopened=0,duplicates=0;
    std::array<string,2> previous;
    std::optional<int64_t> previousWindow[2];
    int64_t last=0;
    unsigned clockBacksteps=0;
    string consume(const Row& r) {
        if (last-r.us>maxSkewUs || closed) throw std::invalid_argument("clock jump or session changed");
        Object e;
        if (r.us<last) {
            ++clockBacksteps;
            e.add("behind_clock_us",to_string(last-r.us));
        }
        last=std::max(last,r.us);
        auto& d=dirs[r.dir];
        auto& peer=dirs[1-r.dir];
        const auto key=r.encode();
        if (previous[r.dir]==key) {++duplicates;return "{\"duplicate_record\":true}";}
        previous[r.dir]=key;
        if (r.flags&syn) {
            if (established || (d.initial && *d.initial!=r.seq)) throw std::invalid_argument("new handshake");
            d.initial=r.seq;
            d.scale=r.scale;
            if (r.dir==0 && !(r.flags&ack)) request=true;
            if (r.dir==1 && request && (r.flags&ack) && r.ackno==*peer.initial+1) response=true;
            if (!d.high) d.high=r.seq+1;
        } else if (r.dir==0 && response && (r.flags&ack) && r.ackno==*peer.initial+1)
            established=true;
        if (r.flags&rst) closed=true;
        if (r.len) {
            int64_t l=r.seq+!!(r.flags&syn),h=l+r.len;
            Array repeatedRanges;
            auto repeated=d.data.add(l,h,&repeatedRanges);
            if (d.high && l>*d.high) {
                ++holes;
                e.add("unseen","["+to_string(*d.high)+","+to_string(l)+"]");
            }
            if (d.high && l<*d.high && repeated<r.len) {
                ++late;e.add("late_bytes",to_string(r.len-repeated));
            }
            if (repeated) {
                overlap+=repeated;
                e.add("overlap_bytes",to_string(repeated));
                e.add("repeat_intervals",repeatedRanges.str());
            }
            d.high=std::max(d.high.value_or(h),h);
        }
        if (r.flags&ack) {
            const bool held=d.maxAck && *d.maxAck==r.ackno;
            if (held) for (auto [l,h]:r.sacks) if (l>r.ackno && h>l) {
                ++sackGaps;e.add("sack_gap", "true");break;
            }
            if (!d.maxAck || r.ackno>*d.maxAck) d.maxAck=r.ackno;
            e.add("ack_high",to_string(*d.maxAck));
        }
        const bool scaled=established && d.scale>=0 && peer.scale>=0;
        const bool plain=established && !scaled;
        auto& prior=previousWindow[r.dir];
        const int64_t window=scaled && !(r.flags&syn)?r.win<<d.scale:r.win;
        bool known=(r.flags&syn) || scaled || plain || !r.win;
        e.add("window_bytes",known?to_string(window):"null");
        if (known && !(r.flags&(syn|rst)) && (r.flags&ack)) {
            if (prior && window!=*prior) e.add("window_change",to_string(window-*prior));
            prior=window;
        }
        if (!(r.flags&(syn|rst)) && (r.flags&ack)) {
            if (!r.win && !d.zero) {++zero;e.add("zero_window","true");}
            if (r.win && d.zero) {++reopened;e.add("window_reopened","true");}
            d.zero=r.win==0;
        }
        return e.str();
    }
    string report() const {
        Object s;
        s.add("handshake",established?"true":"false");
        s.add("repeat_bytes",to_string(overlap));
        s.add("unseen_ranges",to_string(holes));
        s.add("late_ranges",to_string(late));
        s.add("sack_gaps",to_string(sackGaps));
        s.add("zero_events",to_string(zero));
        s.add("reopened",to_string(reopened));
        s.add("duplicate_records",to_string(duplicates));
        s.add("behind_clock_records",to_string(clockBacksteps));
        s.add("network_loss","null");
        return s.str();
    }
};
} // namespace edge::packet
