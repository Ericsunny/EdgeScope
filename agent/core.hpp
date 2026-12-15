#pragma once
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace edge {
using std::string;
using std::string_view;
using Reading = std::optional<double>;

// Linux comm and sysfs names can contain arbitrary bytes. Encode control
// characters and non-ASCII bytes explicitly so each record stays valid JSON.
inline string quote(string_view value) {
    string out = "\"";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c < 32 || c >= 127) {
            char hex[7];
            std::snprintf(hex, sizeof hex, "\\u%04x", unsigned(c));
            out += hex;
        } else out += c;
    }
    return out + '"';
}

inline string number(Reading v) {
    if (!v || !std::isfinite(*v)) return "null";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.10g", *v);
    return buf;
}

struct Object {
    string text = "{";
    void add(string_view key, const string& encoded) {
        if (text.size() > 1) text += ',';
        text += quote(key) + ':' + encoded;
    }
    string str() const { return text + '}'; }
};

struct Array {
    string text = "[";
    void add(const string& encoded) {
        if (text.size() > 1) text += ',';
        text += encoded;
    }
    string str() const { return text + ']'; }
};

inline int parse_int(string_view value, int low, int high) {
    int n = 0;
    const char *end = value.data() + value.size();
    auto r = std::from_chars(value.data(), end, n);
    if (r.ec != std::errc{} || r.ptr != end || n < low || n > high)
        throw std::invalid_argument("invalid numeric argument");
    return n;
}

struct Options {
    int interval = 1000;
    int count = 0;
    bool tcp=false,devices=false,threads=false,switches=false,io=false;
    string modules;
    int duration=0;
    bool share=false;
    bool self=true;
    bool basic=false;
    bool pipe = false;
    bool watch=false, chinese=false, replay=false;
    bool fd_detail = false;
    bool task_detail = false;
    bool pss = false;
    bool compact = false;
    bool camera = false;
    bool supervisor_v2 = false;
    bool journal_stats = false;
    bool bsp = false;
    bool gpu_busy = false;
    bool camera_detail = false;
    string selector;
    string target;
};
} // namespace edge
