#pragma once
#include "buffers.hpp"
#include <cerrno>
#include <map>

namespace edge {
inline std::optional<uint64_t> unsigned_value(string_view s) {
    uint64_t v;
    auto end=s.data()+s.size();
    auto r=std::from_chars(s.data(),end,v);
    if (r.ec!=std::errc{} || r.ptr!=end) return {};
    return v;
}

inline string fd_limit(const string& contents) {
    std::istringstream lines(contents);
    string row, soft;
    while (std::getline(lines,row)) {
        if (row.compare(0,14,"Max open files")) continue;
        if (std::istringstream(row.substr(14)) >> soft) {
            auto n=unsigned_value(soft);
            if (n) return std::to_string(*n);
        }
    }
    return "null";
}

// The default path reads directory entries only. Never resolve targets or
// mistake a missing directory, failed readdir or clipped prefix for a count.
struct Resources {
    int64_t sampled=-1;
    std::map<std::pair<int,uint64_t>,string> rows;
    size_t budget=0;
    bool refresh=false;
    BufferSet group;
    size_t remaining=0;
    bool detail=false;

    void begin(int64_t ms,bool enabled=false) {
        detail=enabled;
        refresh=sampled<0 || ms<sampled || ms-sampled>=5000;
        if (!refresh) return;
        sampled=ms;
        budget=8192;
        rows.clear();
        remaining=512;
        group=BufferSet{};
    }

    void observe(const Files& files,const string& path,int pid,uint64_t start) {
        if (!refresh) return;
        Object row;
        row.add("sample_ms",std::to_string(sampled));
        row.add("soft_limit",fd_limit(files.read(path+"/limits",16384)));
        struct Close { void operator()(DIR* d) const { closedir(d); } };
        std::unique_ptr<DIR,Close> dir(opendir((files.root+path+"/fd").c_str()));
        string state=dir?"ok":(errno==EACCES || errno==EPERM?"denied":"unavailable");
        size_t count=0;
        FdTypes types;
        while (dir) {
            errno=0;
            auto* e=readdir(dir.get());
            if (!e) {
                if (errno) state="unavailable";
                break;
            }
            if (!digits(e->d_name)) continue;
            if (!budget || count==4096) { state="truncated"; break; }
            --budget;
            ++count;
            if (detail && remaining) {
                --remaining;
                types.inspect(files,path,pid,e->d_name,group);
            } else if (detail) types.complete=false;
        }
        row.add("status",quote(state));
        row.add("count",state=="ok"?std::to_string(count):"null");
        if (detail) {
            row.add("types",types.report(state=="ok"));
            if (!types.complete || state!="ok") group.complete=false;
        }
        rows[{pid,start}]=row.str();
    }

    string get(int pid,uint64_t start) const {
        auto it=rows.find({pid,start});
        return it==rows.end()?"null":it->second;
    }
};
} // namespace edge
