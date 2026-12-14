#pragma once
#include "view.hpp"

namespace edge {
// An idle camera is a prerequisite. Fail closed on missing data, a worker
// generation change, new errors or a preview connection between polls.
struct CameraGuard {
    string reason;
    std::vector<string> baseline;
    bool reject(string condition) {
        reason=std::move(condition);
        return false;
    }
    double sent=-1,completed=0,accepted=0;
    bool allow(View c) {
        auto f=c["frame"];
        reason.clear();
        if (c["instance"].value()<=0 || c["recorder"].value()<=0 || c["closing"].value()!=0)
            return reject("snapshot");
        if (f["health"].value()!=1 || f["phase"].value()!=2 || f["preroll_ready"].value()!=1)
            return reject("health");
        for (auto k:{"busy","event","queue_bytes","clients","throttled"})
            if (f[k].value()!=0) return reject(k);
        auto list=c["diagnostics"]["clients"];
        if (!list.present()) return reject("client-list-unavailable");
        if (list.raw!="[]") return reject("preview");
        auto age=f["result_age"]["src_to_accept_ns"].value();
        if (age<=0 || age>200000000) return reject("age");
        std::vector<string> id;
        auto check=[&](View row,const char* key){
            if (row[key].value()<0) return reject(string("missing-")+key);
            if (!baseline.empty() && row[key].text()!=baseline.at(id.size()))
                return reject(string("changed-")+key);
            id.push_back(row[key].text());
            return true;
        };
        for (auto key:{"instance","recorder","errors"}) if (!check(c,key)) return false;
        for (auto k:{"epoch","generation","gaps","stale","encoder_failures","return_failures",
                     "failed","opened","recovery_count","packet_alloc_failures","preview_alloc_failures"}) {
            if (!check(f,k)) return false;
        }
        if (baseline.empty()) baseline=std::move(id);
        double t=f["sent_ns"].value(),n=f["completed"].value(),m=f["accepted"].value();
        if (t<=0 || n<0 || m<0 || t<sent || n<completed || m<accepted) return reject("counter-reset");
        if (sent<0) { sent=t; completed=n; accepted=m; }
        double seconds=(t-sent)*1e-9;
        // Tolerate quantisation of one frame at each short-window boundary.
        if (n-completed+1<29.5*seconds) return reject("frame-rate");
        if (m-accepted+1<14.5*seconds) return reject("accept-rate");
        return true;
    }
};
} // namespace edge
