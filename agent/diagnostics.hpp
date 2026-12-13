#pragma once
#include "files.hpp"
#include <map>

namespace edge::diagnostics {
// v1 LP64 telemetry only. No session tokens or media payloads are exported.
struct Client {
    int32_t fd,play,outside;
    uint32_t stream;
    uint64_t skipped,evicted,frames,ticks;
};
struct Preview {
    uint64_t seq,version,sample,count;
    Client rows[10];
};
struct Observer {
    uint64_t tid,count,total,maximum,pages,start,unpaired,decisions,positive,requested,first,initial,memcg;
};
struct Writer {
    uint64_t seq,version,generation,phase,tid;
    int64_t observer;
    uint64_t waiting,bytes,peak,oldest,consume,in,done,errors,io,max_start,max_io;
    uint64_t max_wait,enqueue,byte_limit,packet_limit,rejected,saved;
    Observer last;
};
static_assert(sizeof(Preview)==512 && sizeof(Writer)==288,"v1 layout mismatch");
using Queues=std::map<string,uint64_t>;
void queues(std::istream&,Queues&);
string collect(int recorder,int owner);
} // namespace edge::diagnostics
