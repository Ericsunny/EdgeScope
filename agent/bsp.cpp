#include "bsp.hpp"
#include <cctype>
#include <cerrno>
#include <unistd.h>

namespace edge {
namespace {
string link_name(const string& path) {
    char buf[4096];
    auto n=readlink(path.c_str(),buf,sizeof buf);
    if (n<=0 || n==sizeof buf) return {};
    string value(buf,n);
    return value.substr(value.rfind('/')+1);
}

string optional_text(string text) {
    text=trim(text);
    return text.empty()?"null":quote(text.substr(0,100));
}

bool client(const string& id) {
    auto dash=id.find('-');
    return dash!=string::npos && digits(id.substr(0,dash)) && dash+5==id.size() &&
           id.find_first_not_of("0123456789abcdefABCDEF",dash+1)==string::npos;
}

// Only count the columns named in the header. The hardware IRQ following
// them may also be numeric. A truncated or ambiguous row is not a zero.
string irqs(const string& raw, bool& clipped) {
    std::istringstream in(raw);
    string line,token;
    if (!std::getline(in,line)) return "null";
    std::istringstream header(line);
    size_t cpus=0;
    while (header>>token) {
        if (token.compare(0,3,"CPU") || !digits(token.substr(3))) return "null";
        ++cpus;
    }
    if (!cpus) return "null";
    Array out;
    size_t n=0;
    while (std::getline(in,line)) {
        auto colon=line.find(':');
        if (colon==string::npos) continue;
        string id=trim(line.substr(0,colon));
        if (!digits(id)) continue;
        std::istringstream row(line.substr(colon+1));
        uint64_t total=0;
        for (size_t i=0;i<cpus;++i) {
            if (!(row>>token) || !digits(token)) return "null";
            uint64_t value=0;
            if (std::from_chars(token.data(),token.data()+token.size(),value).ec!=std::errc{} ||
                value>UINT64_MAX-total) return "null";
            total+=value;
        }
        if (!std::getline(row,line)) continue;
        auto lower=line;
        for (char& c:lower) c=char(std::tolower(static_cast<unsigned char>(c)));
        if (lower.find("isp")==string::npos && lower.find("csi")==string::npos &&
            lower.find("mipi")==string::npos && lower.find("cif")==string::npos) continue;
        if (++n>64) {clipped=true;break;}
        Object irq;
        irq.add("irq",quote(id));
        irq.add("label",optional_text(line));
        irq.add("total",quote(std::to_string(total)));
        out.add(irq.str());
    }
    return out.str();
}
} // namespace

string bsp(const Files& f) {
    Object report;
    bool clipped=false;
    for (bool i2c : {true,false}) {
        string base=i2c?"/sys/bus/i2c/devices":"/sys/class/video4linux";
        Array items;
        size_t n=0;
        for (auto& id:f.list(base,&clipped)) {
            if (i2c && !client(id)) continue;
            if (++n>64) {clipped=true;break;}
            string path=base+"/"+id+"/";
            Object dev;
            dev.add("id",quote(id));
            auto name=trim(f.read(path+"name"));
            dev.add("name",optional_text(name));
            if (i2c) {
                auto link=f.root+path+"driver";
                errno=0;
                auto driver=link_name(link);
                bool absent=errno==ENOENT && !name.empty() && !access((f.root+path).c_str(),X_OK);
                dev.add("binding",quote(!driver.empty()?"bound":absent?"unbound":"unknown"));
                dev.add("driver",optional_text(driver));
                dev.add("runtime",optional_text(f.read(path+"power/runtime_status")));
            } else dev.add("parent",optional_text(link_name(f.root+path+"device")));
            items.add(dev.str());
        }
        report.add(i2c?"i2c":"video",access((f.root+base).c_str(),R_OK|X_OK)?"null":items.str());
    }
    report.add("camera_irqs",irqs(f.read("/proc/interrupts",256*1024,&clipped),clipped));
    report.add("truncated",clipped?"true":"false");
    return report.str();
}
} // namespace edge
