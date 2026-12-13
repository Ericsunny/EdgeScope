#pragma once
#include "core.hpp"
#include <algorithm>
#include <dirent.h>
#include <fstream>
#include <memory>
#include <sstream>

namespace edge {
// The optional prefix is only injected by tests. The CLI reads the live kernel.
struct Files {
    string root;
    string read(const string& path) const {
        std::ifstream in(root + path);
        if (!in) return {};
        std::ostringstream bytes;
        bytes << in.rdbuf();
        return bytes.str();
    }
    std::vector<string> list(const string& path) const {
        struct Close {
            void operator()(DIR *d) const { closedir(d); }
        };
        std::unique_ptr<DIR, Close> dir(opendir((root + path).c_str()));
        std::vector<string> names;
        if (dir) {
            while (auto *d = readdir(dir.get()))
                if (d->d_name[0] != '.') names.emplace_back(d->d_name);
        }
        std::sort(names.begin(), names.end());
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
