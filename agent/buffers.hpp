#pragma once
#include "files.hpp"
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace edge {
using BufferKey=std::pair<dev_t,ino_t>;

struct BufferSet {
    struct Entry { uint64_t bytes; int first; bool shared; };
    std::map<BufferKey,Entry> objects;
    uint64_t bytes=0;
    unsigned refs=0, shared=0;
    bool complete=true;

    void add(BufferKey key,uint64_t size,int pid) {
        ++refs;
        auto [it,fresh]=objects.emplace(key,Entry{size,pid,false});
        auto& item=it->second;
        if (fresh) {
            if (size>UINT64_MAX-bytes) complete=false;
            else bytes+=size;
        } else if (item.bytes!=size) complete=false;
        else if (item.first!=pid && !item.shared) {
            item.shared=true;
            ++shared;
        }
    }

    string report(bool valid,bool group=false) const {
        Object out;
        valid=valid && complete;
        out.add("complete",valid?"true":"false");
        out.add("refs",valid?std::to_string(refs):"null");
        out.add("objects",valid?std::to_string(objects.size()):"null");
        out.add("bytes",valid?std::to_string(bytes):"null");
        if (group) out.add("shared",valid?std::to_string(shared):"null");
        return out.str();
    }
};

inline std::optional<uint64_t> dma_size(const string& info) {
    std::istringstream rows(info);
    string line;
    std::optional<uint64_t> size;
    bool exporter=false;
    while (std::getline(rows,line)) {
        if (line.find("exp_name:")==0) exporter=!trim(line.substr(9)).empty();
        if (line.find("size:")!=0) continue;
        auto value=trim(line.substr(5));
        uint64_t n;
        auto end=value.data()+value.size();
        auto r=std::from_chars(value.data(),end,n);
        if (size || r.ec!=std::errc{} || r.ptr!=end || !n) return {};
        size=n;
    }
    return exporter?size:std::nullopt;
}

// Names are classified locally. Never emit a pathname, inspect a payload,
// or mistake the kernel's fdinfo count for the number of selected FDs.
struct FdTypes {
    BufferSet buffers;
    unsigned sockets=0, pipes=0, anon=0, devices=0, memfd=0, other=0;
    bool complete=true;

    static string link(const string& file) {
        char buf[512];
        auto n=readlink(file.c_str(),buf,sizeof buf);
        return n>0 && size_t(n)<sizeof buf?string(buf,n):string{};
    }

    void inspect(const Files& files,const string& path,int pid,const string& fd,BufferSet& all) {
        auto file=files.root+path+"/fd/"+fd;
        auto name=link(file);
        if (name.empty()) complete=false;
        else if (name.find("socket:[")==0) ++sockets;
        else if (name.find("pipe:[")==0) ++pipes;
        else if (name.find("anon_inode:")==0 && name.find("anon_inode:[dmabuf]")!=0) ++anon;
        else if (name.find("/dev/")==0) ++devices;
        else if (name.find("/memfd:")==0 || name.find("memfd:")==0) ++memfd;
        else if (name.find("/dmabuf:")==0 || name.find("dmabuf:")==0 ||
                 name.find("anon_inode:[dmabuf]")==0) {
            struct stat a{}, b{};
            if (stat(file.c_str(),&a)!=0) { complete=false; return; }
            auto size=dma_size(files.read(path+"/fdinfo/"+fd,4096));
            if (!size || link(file)!=name || stat(file.c_str(),&b)!=0 ||
                !a.st_ino || a.st_ino!=b.st_ino || a.st_dev!=b.st_dev) {
                complete=false;
                return;
            }
            buffers.add({a.st_dev,a.st_ino},*size,pid);
            all.add({a.st_dev,a.st_ino},*size,pid);
        } else ++other;
    }

    string report(bool ok) const {
        Object out;
        ok=ok && complete && buffers.complete;
        out.add("dma",buffers.report(ok));
        out.add("socket",ok?std::to_string(sockets):"null");
        out.add("pipe",ok?std::to_string(pipes):"null");
        out.add("anon",ok?std::to_string(anon):"null");
        out.add("device_path",ok?std::to_string(devices):"null");
        out.add("memfd",ok?std::to_string(memfd):"null");
        out.add("other",ok?std::to_string(other):"null");
        return out.str();
    }
};
} // namespace edge
