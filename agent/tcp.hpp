#pragma once
#include "diagnostics.hpp"

namespace edge::tcp {
struct Info {
    std::optional<uint64_t> retrans,limited;
    Reading rtt,cwnd,notsent;
    string state="unsupported";
    string cookie;
};
Info decode(const void*,size_t);
struct Tracker {
    struct Point {
        unsigned id;
        int64_t ms;
        Info info;
    };
    unsigned issued=0;
    std::map<string,Point> previous,current;
    void append(Object&,const string& identity,const Info&,int64_t ms,int interval);
    void finish() { previous=std::move(current); current.clear(); }
};
struct Sampler {
    diagnostics::Links links;
    Tracker tracker;
    bool unsupported=false;
    int budget_ms=40;
    string sample(const std::vector<std::pair<int,uint64_t>>&,int64_t ms,int interval);
};
} // namespace edge::tcp
