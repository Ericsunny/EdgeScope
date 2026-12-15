#pragma once
#include "files.hpp"
#include <cstddef>

namespace edge::diagnostics { struct Links; }
namespace edge::camera {
// Local little-endian LP64 prefixes. Check the negotiated length before use.
struct Frame {
    uint32_t version,size;
    uint64_t instance,serial,sent_ns,completed,dq_ns,complete_ns;
    uint32_t phase,epoch,driver_seq,recovery_count;
    uint64_t gaps,writer_progress,queue_bytes,queue_peak,sealed,failed;
    uint32_t busy,generation,health,streak;
    uint64_t received,accepted,positive,valid_ns,reject[6];
    uint32_t event,segment,trigger_seq,admission;
    int64_t free_mb;
    uint64_t admitted,opened,refused,first_us,last_us,seal_ns,preview_stop_ns;
    uint64_t skipped,lag_packets,volume_sample_ms,preview_ns,writer_ns;
    uint32_t clients,preview_alloc_failures,trigger_kind,volume_state;
    uint32_t encoder_failures,return_failures,packet_alloc_failures,preroll_ready;
    uint64_t result_source_ns,result_ready_ns;
};
struct Snapshot {
    uint32_t version,length;
    int32_t owner,recorder;
    uint64_t instance,now_ns,pending,pending_bytes,oldest_s,conflicts;
    uint32_t queued,peak,delivered,errors,retries,closing,admission,scanning;
    Frame frame;
    // v3 only, contiguous with the v2 frame.
    uint64_t open_reject[6], cooldown_until_ns, throttled;
    uint64_t blocked_since_ns, orphans, orphan_bytes, orphan_oldest_s;
    // v4 extends the supervisor only. The recorder frame remains v3.
    uint64_t audited_ns, invalid_receipts, invalid_media, failed_receipts, holds;
};
constexpr size_t v2_bytes=offsetof(Snapshot,open_reject);
constexpr size_t v3_bytes=offsetof(Snapshot,audited_ns);
static_assert(v2_bytes==480 && v3_bytes==576 && sizeof(Snapshot)==616 && offsetof(Snapshot,frame)==96 &&
              offsetof(Frame,result_source_ns)==368,"unsupported camera layout");

int find_owner(const Options&,const Files&);
bool valid(const Snapshot&,int owner,uint64_t now);
bool receive(int fd,int owner,Snapshot&);
// The S21 stream also represents startup and draining. These states must
// never satisfy the normal collector's live-snapshot validation.
uint64_t monotonic_ns();
bool read_v2(int owner,Snapshot&);
struct V2Metrics {
    int64_t rss_kib=-1, fds=-1;
    std::optional<int64_t> max_temp_mc;
};
V2Metrics v2_metrics(const Files&,int recorder);
string encode_v2(const Snapshot&,uint64_t now,const V2Metrics&);
string supervisor_sample(int owner,uint64_t& instance);
// Keep only counters. Never reuse diagnostics or descriptors across samples.
class DetailDemand {
    uint64_t instance=0, opened=0, sealed=0, failed=0, refused=0;
    int recorder=0;
public:
    bool sample(const Snapshot&,bool force=false,bool adaptive=true);
};
string encode(const Snapshot&,uint64_t now,bool detail=false);
string collect(const Options&,DetailDemand&,diagnostics::Links* links=nullptr);
}
