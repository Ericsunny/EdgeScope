#pragma once
#include "core.hpp"
#include <algorithm>
#include <deque>
#include <iostream>
#include <sys/ioctl.h>
#include <unistd.h>

namespace edge {
// Non-owning view of the compact JSON emitted by Object/Array. Only used
// by readers. Skip complete nested values and never interpret display escapes.
struct View {
    string_view raw{};
    bool present() const { return !raw.empty() && raw!="null"; }
    static size_t end(string_view s,size_t p) {
        unsigned depth=0;
        bool quoted=false;
        for (;p<s.size();++p) {
            char c=s[p];
            if (quoted && c=='\\') { ++p; continue; }
            if (c=='"') quoted=!quoted;
            if (quoted) continue;
            if (!depth && (c==',' || c==':' || c==']' || c=='}')) return p;
            if (c=='[' || c=='{') ++depth;
            if (c==']' || c=='}') --depth;
        }
        return s.size();
    }
    View operator[](string_view key) const {
        if (raw.empty() || raw.front()!='{') return {};
        for (size_t i=1;i<raw.size() && raw[i]=='"';) {
            size_t k=end(raw,i);
            if (k+1>=raw.size() || raw[k]!=':' || k<i+2) break;
            size_t n=end(raw,k+1);
            if (raw.substr(i+1,k-i-2)==key) return {raw.substr(k+1,n-k-1)};
            i=n+1;
        }
        return {};
    }
    std::vector<View> items(size_t limit=32) const {
        std::vector<View> out;
        if (raw.empty() || raw[0]!='[') return out;
        for (size_t i=1;i<raw.size() && raw[i]!=']' && out.size()<limit;) {
            size_t n=end(raw,i);
            out.push_back({raw.substr(i,n-i)});
            i=n+1;
        }
        return out;
    }
    string text() const {
        if (!present()) return "-";
        auto s=raw;
        if (s.size()>=2 && s.front()=='"' && s.back()=='"') s=s.substr(1,s.size()-2);
        string out(s.substr(0,80));
        for (auto& c:out) if (c<' ' || c>126) c='?';
        return out;
    }
    double value() const {
        if (!present()) return -1;
        string s=text();
        char* finish=nullptr;
        auto n=std::strtod(s.c_str(),&finish);
        if (s.empty() || finish!=s.c_str()+s.size() || !std::isfinite(n)) return -1;
        return n;
    }

};

inline string fmt(double v,int digits=2) {
    if (v<0 || !std::isfinite(v)) return "-";
    char buf[64];
    std::snprintf(buf,sizeof buf,"%.*f",digits,v);
    return buf;
}

struct CameraWindow {
    struct Point { string key; double sent,serial,frames,hits; };
    std::deque<Point> points;
    string rates(View c) {
        auto f=c["frame"];
        Point p{c["instance"].text()+"/"+c["recorder"].text()+"/"+f["epoch"].text()+"/"+f["generation"].text(),
            f["sent_ns"].value(),f["serial"].value(),f["completed"].value(),f["accepted"].value()};
        auto now=c["now_ns"].value(),complete=f["complete_ns"].value();
        if (p.sent<=0 || p.serial<=0 || f["phase"].value()!=2 || c["closing"].value()==1 ||
            complete<=0 || now<complete || now-complete>2e9 || p.frames<0 || p.hits<0) {
            points.clear();
            return "FPS -   Hz -";
        }
        if (!points.empty()) {
            auto& q=points.back();
            if (p.key!=q.key || p.serial<=q.serial || p.sent<=q.sent || p.sent-q.sent>3e9 ||
                p.frames<q.frames || p.hits<q.hits) points.clear();
        }
        while (!points.empty() && (points.size()>=32 || p.sent-points.front().sent>5.5e9)) points.pop_front();
        points.push_back(p);
        auto& b=points.front();
        double seconds=(p.sent-b.sent)/1e9;
        if (seconds<.4) return "FPS -   Hz -";
        return "FPS "+fmt((p.frames-b.frames)/seconds)+"   Hz "+fmt((p.hits-b.hits)/seconds);
    }
};

using Lines=std::vector<string>;
struct Panel {
    CameraWindow camera;
    bool zh=false;
    Lines lines(View sample);
};

class Screen {
    bool live;
    Lines previous;
    int width=-1,height=-1;
public:
    Screen():live(isatty(STDOUT_FILENO) && std::getenv("TERM") && string(std::getenv("TERM"))!="dumb") {}
    ~Screen() { if (live && width>=0) std::cout<<"\033[?25h\033[?1049l"<<std::flush; }
    void draw(Lines rows);
};
} // namespace edge
