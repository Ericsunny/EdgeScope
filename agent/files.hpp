#pragma once
#include "core.hpp"
#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fstream>
#include <memory>
#include <sstream>
#include <utility>

namespace edge {
// The optional prefix is only injected by tests. The CLI reads the live kernel.
struct Files {
    string root;
    // Never parse a prefix as a complete counter or membership file.
    string read(const string& path,size_t limit=256*1024,bool* clipped=nullptr,int* error=nullptr) const {
        std::ifstream in(root + path);
        if (!in) {
            if (error) *error=errno;
            return {};
        }
        string bytes;
        char chunk[4096];
        do {
            in.read(chunk,sizeof chunk);
            auto n=static_cast<size_t>(in.gcount());
            if (n>limit-bytes.size()) {
                if (clipped) *clipped=true;
                return {};
            }
            bytes.append(chunk,n);
        } while (in);
        if (in.bad() && error) *error=errno;
        return in.bad() ? string{} : bytes;
    }
    std::vector<string> list(const string& path,bool* clipped=nullptr,size_t limit=4096) const {
        struct Close {
            void operator()(DIR *d) const { closedir(d); }
        };
        std::unique_ptr<DIR, Close> dir(opendir((root + path).c_str()));
        std::vector<string> names;
        if (dir) {
            while (auto *d = readdir(dir.get())) {
                if (d->d_name[0]=='.') continue;
                if (names.size()>=limit) {
                    if (!clipped) return {};
                    *clipped=true;
                    break;
                }
                names.emplace_back(d->d_name);
            }
        }
        std::sort(names.begin(), names.end());
        return names;
    }
};

// Only stable device names are cached. Always read live counters and
// rediscover processes, threads, sockets and cgroup members on each sample.
class DeviceDirectory {
    std::vector<string> names;
    int64_t discovered=-1;
public:
    bool clipped=false;
    const std::vector<string>& get(const Files& files,const string& path,int64_t ms,
                                   string_view prefix={}) {
        if (discovered<0 || ms<discovered || ms-discovered>=5000) {
            clipped=false;
            auto entries=files.list(path,&clipped);
            names.clear();
            for (auto& name:entries) {
                if (!prefix.empty() && name.compare(0,prefix.size(),prefix)!=0) continue;
                if (names.size()>=256) { clipped=true; break; }
                names.push_back(std::move(name));
            }
            discovered=ms;
        }
        return names;
    }
};

inline bool digits(string_view s) {
    return !s.empty() && s.find_first_not_of("0123456789") == string_view::npos;
}

inline string trim(string s) {
    auto last = s.find_last_not_of(" \t\n\r");
    if (last == string::npos) return {};
    s.resize(last+1);
    return s.substr(s.find_first_not_of(" \t\n\r"));
}

inline Reading scalar(const string& s, double scale = 1) {
    std::istringstream in(s);
    double n = 0;
    char extra = 0;
    if (!(in >> n) || (in >> extra) || !std::isfinite(n)) return std::nullopt;
    return n * scale;
}

inline Reading rate(uint64_t a, uint64_t b, double seconds) {
    if (b < a || seconds <= 0) return {};
    return (b - a) / seconds;
}
} // namespace edge
