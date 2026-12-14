#include "rockchip.hpp"
#include <cctype>

namespace edge {
namespace {
bool starts(const string& s, const string& prefix) {
    return s.compare(0,prefix.size(),prefix)==0;
}

Reading pct(const string& raw) {
    auto n = scalar(raw);
    if (!n || *n<0 || *n>100) return std::nullopt;
    return n;
}

// Match only an entire percentage field, never a clock or a device number.
Reading percent(string raw) {
    raw = trim(raw);
    if (raw.empty() || raw.back()!='%') return std::nullopt;
    raw.pop_back();
    return pct(raw);
}

string npu(const string& text) {
    Array list;
    if (!starts(text,"NPU load:")) return list.str();
    string rest = trim(text.substr(9));
    if (!starts(rest,"Core")) {
        auto value = percent(rest);
        if (value) {
            Object core;
            core.add("id",quote("NPU"));
            core.add("pct",number(value));
            list.add(core.str());
        }
        return list.str();
    }
    std::istringstream input(rest);
    string part;
    while (std::getline(input,part,',')) {
        part = trim(part);
        auto colon=part.find(':');
        if (!starts(part,"Core") || colon==string::npos || !digits(part.substr(4,colon-4))) continue;
        auto value=percent(part.substr(colon+1));
        if (!value) continue;
        Object core;
        core.add("id",quote(part.substr(0,colon)));
        core.add("pct",number(value));
        list.add(core.str());
    }
    return list.str();
}

Reading rga(const Files& files) {
    for (auto path : {"/sys/kernel/debug/rkrga/load","/proc/rkrga/load"}) {
        auto text=trim(files.read(path));
        for (auto prefix : {"RGA load:", "load =", "load:"})
            if (starts(text,prefix)) text=trim(text.substr(string(prefix).size()));
        auto value=percent(text);
        if (value) return value;
    }
    return std::nullopt;
}

std::optional<uint64_t> counter(const string& line, const string& key) {
    auto start=line.find(key);
    if (start==string::npos) return {};
    const char *pos=line.data()+start+key.size();
    const char *end=line.data()+line.size();
    uint64_t n = 0;
    auto parsed=std::from_chars(pos,end,n);
    if (parsed.ec!=std::errc{} || (parsed.ptr!=end && *parsed.ptr!=' ' && *parsed.ptr!=')')) return {};
    return n;
}
} // namespace

Rockchip::Rockchip(Files source) : files(std::move(source)) {
    auto raw=files.read("/proc/device-tree/compatible");
    if (raw.empty()) raw=files.read("/sys/firmware/devicetree/base/compatible");
    std::istringstream input(raw);
    string part;
    bool vendor_seen=false;
    while (std::getline(input,part,'\0')) {
        // Keep the first matching SoC token, not a board name or a substring.
        if (part=="fsl,imx6ull" || part=="nvidia,tegra234" || part=="brcm,bcm2711") {
            compatible=part;
            return;
        }
        constexpr auto vendor="rockchip,";
        if (!starts(part,vendor)) continue;
        vendor_seen=true;
        auto name=part.substr(string(vendor).size());
        if (starts(name,"rk") && name.size()>=6 && digits(name.substr(2,4)) &&
            (name.size()==6 || (name.size()<=8 &&
             name.find_first_not_of("abcdefghijklmnopqrstuvwxyz",6)==string::npos))) {
            soc=name;
            compatible=part;
            return;
        }
    }
    if (vendor_seen) soc="rockchip";
}

string Rockchip::platform() const {
    Object platform;
    platform.add("compatible",compatible.empty()?"null":quote(compatible));
    platform.add("adapter",quote(soc.empty()?"linux":"rockchip"));
    return platform.str();
}

string Rockchip::clocks(int64_t ms,bool gpu_busy) {
    Array result;
    for (const auto& device : devfreq.get(files,"/sys/class/devfreq",ms)) {
        auto pos=device.rfind('.');
        string kind=pos==string::npos ? device : device.substr(pos+1);
        if (kind!="npu" && kind!="gpu" && kind!="dmc" && kind!="rkvenc" &&
            kind!="rkvdec" && kind!="rga" && kind!="vpu") continue;
        auto path="/sys/class/devfreq/"+device+"/";
        auto hz=scalar(files.read(path+"cur_freq"),1e-6);
        Object item;
        item.add("name",quote(device));
        item.add("kind",quote(kind));
        item.add("mhz",hz && *hz>0 ? number(hz) : "null");
        // devfreq/load may report a policy value, not accelerator busy time.
        if (kind=="gpu") {
            // On RK3568 this read sleeps for about 100 ms. Do not open it by default.
            auto busy=gpu_busy ? pct(files.read(path+"device/utilisation")) : Reading{};
            item.add("busy_pct",number(busy));
        }
        result.add(item.str());
    }
    return result.str();
}

string Rockchip::paths(int64_t ms) {
    Array result;
    std::map<string, Frame> next;
    for (const auto& file : isp_nodes.get(files,"/proc",ms,"rkisp")) {
        if (file!="rkisp" && !(starts(file,"rkisp-vir") && digits(file.substr(9)))) continue;
        std::istringstream data(files.read("/proc/"+file));
        string line;
        while (std::getline(data,line)) {
            std::istringstream in(line);
            string label,name,format,size;
            if (!(in>>label>>name>>format>>size) || label!="Output" ||
                (name!="rkisp_mainpath" && name!="rkisp_selfpath") ||
                !starts(format,"Format:") || !starts(size,"Size:")) continue;
            auto frame=counter(line,"frame:"), loss=counter(line,"frameloss:");
            if (!frame || !loss) continue;
            auto key=file+"/"+name;
            Reading fps;
            auto old=previous.find(key);
            if (old!=previous.end() && old->second.loss<=*loss && old->second.format==format+size)
                fps=rate(old->second.count,*frame,(ms-last_ms)/1000.);
            next[key]={*frame,*loss,format+size};
            Object item;
            item.add("node",quote(file));
            item.add("name",quote(name));
            item.add("format",quote(format.substr(7)));
            item.add("size",quote(size.substr(5)));
            item.add("frames",std::to_string(*frame));
            item.add("loss",std::to_string(*loss));
            item.add("fps",number(fps));
            result.add(item.str());
        }
    }
    last_ms=ms;
    previous=std::move(next);
    return result.str();
}

string Rockchip::collect(int64_t ms,bool gpu_busy,bool basic) {
    if (soc.empty()) return "null";
    Object chip;
    chip.add("soc",quote(soc));
    auto freq=basic && !gpu_busy ? "[]" : clocks(ms,gpu_busy);
    auto load=npu(files.read("/sys/kernel/debug/rknpu/load"));
    auto isp=basic ? "[]" : paths(ms);
    if (devfreq.clipped || isp_nodes.clipped) chip.add("topology_truncated","true");
    auto busy=basic ? Reading() : rga(files);
    chip.add("clocks",freq);
    chip.add("npu",load);
    chip.add("rga_pct",number(busy));
    auto version=basic ? string() : trim(files.read("/sys/kernel/debug/rkrga/driver_version"));
    chip.add("rga_driver",version.empty() ? "null" : quote(version.substr(0,120)));
    chip.add("isp",isp);
    // Per-sample availability, independent of chip name and product specs.
    Object available;
    available.add("devfreq_nodes",freq=="[]"?"false":"true");
    available.add("npu_load",load=="[]"?"false":"true");
    available.add("rga_load",busy?"true":"false");
    available.add("isp_counters",isp=="[]"?"false":"true");
    chip.add("available",available.str());
    return chip.str();
}
} // namespace edge
