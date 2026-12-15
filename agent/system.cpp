#include "system.hpp"
#include <unistd.h>

namespace edge {
void set_target(Options& options, const string& type, const string& value) {
    if (!options.selector.empty()) throw std::invalid_argument("choose one target");
    if (value.empty()) throw std::invalid_argument("empty target");
    if (type == "pid" || type == "tid")
        options.target = std::to_string(parse_int(value, 1, 2147483647));
    else {
        if (type == "unit") {
            if (value.size() <= 8 || value.size() > 255 ||
                value.compare(value.size()-8, 8, ".service") ||
                value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@.-:") != string::npos)
                throw std::invalid_argument("expected system.slice service name");
        } else if (type != "name" || value.size() > 255)
            throw std::invalid_argument("invalid name");
        options.target = value;
    }
    options.selector = type;
}

// comm may contain spaces and ')'. The last ')' precedes field 3.
bool task_stat(const string& line, Task& result) {
    auto a = line.find('('), b = line.rfind(')');
    if (a == string::npos || b == string::npos || b <= a) return false;
    Task p;
    std::istringstream prefix(line.substr(0, a)), rest(line.substr(b+1));
    string discard;
    uint64_t user, kernel;
    if (!(prefix >> p.id) || p.id < 1 || !(rest >> p.state)) return false;
    p.name = line.substr(a+1, b-a-1);
    for (int i=4; i<=9; ++i) rest >> discard;
    rest >> p.faults >> discard >> p.major >> discard >> user >> kernel;
    for (int i=16; i<=19; ++i) rest >> discard;
    rest >> p.threads >> discard;
    if (!(rest >> p.start >> discard >> p.rss)) return false;
    p.ticks = user + kernel;
    result = std::move(p);
    return true;
}

Rollups::Rows Rollups::sample(const Files& files,const std::vector<Key>& targets,int64_t now) {
    Rows batch;
    for (const auto& key:targets) {
        auto path="/proc/"+std::to_string(key.first);
        auto value=read_rollup(files,path,now);
        Task check;
        if (task_stat(files.read(path+"/stat"),check) && check.start==key.second)
            batch.emplace(key,std::move(value));
    }
    return batch;
}

void Rollups::begin(int64_t now,int interval) {
    targets.clear();
    if (worker.valid() && worker.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try { rows=worker.get(); }
        catch (const std::exception&) { failed=true; }
    }
    if (now<last || now-last>30000+interval) rows.clear();
    due=!worker.valid() && (last<0 || now<last || now-last>=30000);
}

string Rollups::get(const Files& files,int pid,uint64_t start,int64_t now,bool once) {
    auto path="/proc/"+std::to_string(pid);
    if (once) return read_rollup(files,path,now);
    Key key{pid,start};
    if (due && targets.size()<32) targets.push_back(key);
    auto it=rows.find(key);
    if (it!=rows.end()) return it->second;
    return failed?R"({"status":"unavailable"})":R"({"status":"pending"})";
}

void Rollups::launch(const Files& files,int64_t now) {
    if (!due || targets.empty()) return;
    last=now;
    rows.clear();
    failed=false;
    try { worker=std::async(std::launch::async,sample,files,std::move(targets),now); }
    catch (const std::system_error&) { failed=true; }
}

System::System(Options options, Files source)
    : opt(std::move(options)), files(std::move(source)),
      hz(sysconf(_SC_CLK_TCK)), page_kib(sysconf(_SC_PAGESIZE)/1024) {}

Reading System::delta(const string& key, uint64_t value) {
    current[key] = value;
    auto it = previous.find(key);
    if (it == previous.end()) return {};
    return rate(it->second, value, dt);
}

string System::cpu(Object& system) {
    Array cores;
    Reading total, switches;
    std::istringstream input(files.read("/proc/stat"));
    string line;
    while (std::getline(input,line)) {
        std::istringstream row(line);
        string label;
        row >> label;
        if (label == "ctxt") {
            uint64_t n;
            if (row >> n) switches = delta(label,n);
            continue;
        }
        if (opt.basic && !opt.devices && label!="cpu") continue;
        if (label.compare(0,3,"cpu") || (label.size()>3 && !digits(label.substr(3)))) continue;
        uint64_t user,nice,kernel,idle,wait,irq,soft,steal;
        if (!(row >> user >> nice >> kernel >> idle >> wait >> irq >> soft >> steal)) continue;
        // guest and guest_nice have already been charged to user and nice.
        auto busy = delta(label+"b",user+nice+kernel+irq+soft+steal);
        auto rest = delta(label+"r",idle+wait);
        Reading percentage;
        if (busy && rest && *busy+*rest > 0) percentage = 100 * *busy / (*busy+*rest);
        if (label == "cpu") total = percentage;
        else {
            Object item;
            item.add("id",quote(label.substr(3)));
            item.add("busy_pct",number(percentage));
            auto path = "/sys/devices/system/cpu/"+label+"/cpufreq/";
            auto freq = files.read(path+"scaling_cur_freq");
            if (freq.empty()) freq = files.read(path+"cpuinfo_cur_freq");
            item.add("mhz",number(scalar(freq,.001)));
            cores.add(item.str());
        }
    }
    system.add("cpu_pct", number(total));
    system.add("switches_s", number(switches));
    return cores.str();
}

string System::memory() {
    Object m;
    std::istringstream in(files.read("/proc/meminfo"));
    string key, line;
    std::map<string,double> values;
    while (std::getline(in,line)) {
        if (line.compare(0,3,"Mem") && line.compare(0,3,"Cma") && line.compare(0,4,"Swap") &&
            line.compare(0,6,"Cached") && line.compare(0,5,"Dirty") && line.compare(0,9,"Writeback")) continue;
        std::istringstream row(line);
        double n;
        if (row >> key >> n) values[key] = n;
    }
    for (auto key : {"MemTotal","MemAvailable","MemFree","Cached","Dirty","Writeback","SwapTotal","SwapFree",
                     "CmaTotal","CmaFree"}) {
        auto it = values.find(string(key)+":");
        m.add(string(key)+"_kib",it==values.end() ? "null" : number(it->second));
    }
    return m.str();
}

string System::thermals() {
    Array zones;
    for (const auto& name : thermal_nodes.get(files,"/sys/class/thermal",last_ms,"thermal_zone")) {
        if (name.compare(0,12,"thermal_zone") || !digits(name.substr(12))) continue;
        string base = "/sys/class/thermal/"+name+"/";
        Object item;
        auto label=trim(files.read(base+"type"));
        if (label.empty()) continue;
        item.add("name",quote(label));
        item.add("celsius",number(scalar(files.read(base+"temp"),.001)));
        zones.add(item.str());
    }
    return zones.str();
}

string System::disks() {
    Array disks;
    const auto& whole=block.get(files,"/sys/block",last_ms);
    std::istringstream input(files.read("/proc/diskstats"));
    string line;
    while (std::getline(input,line)) {
        std::istringstream row(line);
        uint64_t n, reads, writes;
        string dev;
        if (!(row >> n >> n >> dev >> n >> n >> reads >> n >> n >> n >> writes)) continue;
        if (!std::binary_search(whole.begin(),whole.end(),dev) ||
            !dev.compare(0,4,"loop") || (!dev.compare(0,3,"ram") && digits(dev.substr(3)))) continue;
        Object disk;
        disk.add("name", quote(dev));
        disk.add("read_Bps", number(delta("disk/r/"+dev,reads*512)));
        disk.add("write_Bps", number(delta("disk/w/"+dev,writes*512)));
        disks.add(disk.str());
    }
    return disks.str();
}

string System::interfaces() {
    Array devices;
    std::istringstream input(files.read("/proc/net/dev"));
    string line;
    while (std::getline(input,line)) {
        auto split = line.rfind(':');
        if (split == string::npos) continue;
        string name = trim(line.substr(0,split));
        std::istringstream row(line.substr(split+1));
        uint64_t rx,tx,n;
        row >> rx;
        for (int i=0;i<7;++i) row >> n;
        if (!(row >> tx)) continue;
        Object device;
        device.add("name",quote(name));
        device.add("rx_Bps",number(delta("net/r/"+name,rx)));
        device.add("tx_Bps",number(delta("net/t/"+name,tx)));
        devices.add(device.str());
    }
    return devices.str();
}

// /proc/PID/status only describes the leader. Read each selected TID and
// keep a separate baseline for every counter and task lifetime.
string System::activity(const string& path,const string& key,bool thread) {
    int error=0;
    std::istringstream lines(files.read(path+(thread?"/status":"/io"),16384,nullptr,&error));
    string line,name,value,extra;
    Counters values;
    while (std::getline(lines,line)) {
        std::istringstream row(line);
        if (!(row>>name>>value) || (row>>extra)) continue;
        auto n=unsigned_value(value);
        if (n) values[name]=*n;
    }
    Object out;
    int present=0;
    auto field=[&](const string& src,const string& dest) {
        auto it=values.find(src+":");
        if (it==values.end()) {
            out.add(dest,"null");
            return;
        }
        ++present;
        const auto speed=delta(key+src,it->second);
        out.add(dest,dt>2.5*opt.interval/1000.?"null":number(speed));
    };
    if (thread) {
        field("voluntary_ctxt_switches","voluntary_s");
        field("nonvoluntary_ctxt_switches","involuntary_s");
    } else {
        field("read_bytes","read_Bps");
        field("write_bytes","write_Bps");
        field("rchar","rchar_Bps");
        field("wchar","wchar_Bps");
    }
    out.add("status",quote(error==EACCES || error==EPERM?"denied":!present?"unavailable":
                           present==(thread?2:4)?"ok":"partial"));
    return out.str();
}

string System::describe(const Task& p, const string& path, bool thread) {
    Object obj;
    string key = path+"/"+std::to_string(p.start)+"/";
    obj.add(thread ? "tid" : "pid",std::to_string(p.id));
    obj.add("start_ticks",quote(std::to_string(p.start)));
    obj.add("name",quote(p.name));
    obj.add("state",quote(p.state));
    auto busy = delta(key+"cpu",p.ticks);
    obj.add("cpu_pct",number(busy && hz>0 ? Reading(*busy*100/hz) : Reading()));
    obj.add("minor_faults_s",number(delta(key+"min",p.faults)));
    obj.add("major_faults_s",number(delta(key+"maj",p.major)));
    if (thread) {
        if (opt.task_detail || opt.switches) obj.add("switches",activity(path,key,true));
        if (opt.switches && !opt.threads) {
            obj.add("running_ms_s","null");
            obj.add("runnable_wait_ms_s","null");
            return obj.str();
        }
        std::istringstream sched(files.read(path+"/schedstat"));
        uint64_t runtime,delay,slices;
        Reading run,wait;
        if ((sched >> runtime >> delay >> slices) && runtime) {
            run = delta(key+"runtime", runtime);
            wait = delta(key+"delay", delay);
        }
        obj.add("running_ms_s",number(run ? Reading(*run/1e6) : Reading()));
        obj.add("runnable_wait_ms_s",number(wait ? Reading(*wait/1e6) : Reading()));
    } else {
        obj.add("rss_kib",number(page_kib>0 && p.rss>=0 ? Reading(p.rss*double(page_kib)) : Reading()));
        obj.add("thread_count",p.threads>0?std::to_string(p.threads):"null");
        obj.add("fd",resources.get(p.id,p.start));
        if (opt.task_detail || opt.io) obj.add("io",activity(path,key,false));
        if (opt.pss) obj.add("rollup",rollups.get(files,p.id,p.start,last_ms,opt.count==1));
    }
    return obj.str();
}

string System::processes() {
    if (opt.tcp) selected.clear();
    Object result;
    Array tasks;
    const auto& type = opt.selector;
    const auto& arg = opt.target;
    result.add("by",quote(type));
    result.add("value",quote(arg));
    std::vector<string> candidates;
    bool truncated = false;
    if (type == "pid") candidates.push_back(arg);
    if (type == "name") candidates = files.list("/proc",&truncated);
    if (type == "tid") {
        std::istringstream input(files.read("/proc/"+arg+"/status"));
        string row;
        while (std::getline(input,row))
            if (!row.compare(0,5,"Tgid:")) candidates.push_back(trim(row.substr(5)));
    }
    if (type == "unit") {
        for (auto parent : {"/sys/fs/cgroup/system.slice/", "/sys/fs/cgroup/systemd/system.slice/"}) {
            std::istringstream input(files.read(parent+arg+"/cgroup.procs",65536,&truncated));
            string pid;
            while (input >> pid) {
                if (candidates.size()>=4096) { truncated=true; break; }
                candidates.push_back(pid);
            }
            if (truncated) break;
            if (!candidates.empty()) break;
        }
    }
    resources.begin(last_ms,opt.fd_detail);
    if (opt.pss) rollups.begin(last_ms,opt.interval);
    bool covered=true;
    unsigned count = 0, threads = 0;
    for (auto& pid : candidates) {
        if (!digits(pid)) continue;
        string path = "/proc/"+pid;
        if (type == "name" && trim(files.read(path+"/comm")) != arg) continue;
        Task p;
        if (!task_stat(files.read(path+"/stat"),p) || (type=="name" && p.name!=arg)) continue;
        if (count >= 32) { truncated = true; break; }
        auto tids = type == "tid" ? std::vector<string>{arg} :
            opt.basic && !opt.task_detail && !opt.threads && !opt.switches ? std::vector<string>{} :
            files.list(path+"/task",&truncated,256-threads);
        Array children;
        bool found = false;
        for (auto& id : tids) {
            if (!digits(id)) continue;
            if (threads >= 256) { truncated=true; break; }
            auto sub = path+"/task/"+id;
            Task t;
            if (!task_stat(files.read(sub+"/stat"), t)) continue;
            auto detail=describe(t,sub,true);
            if (opt.task_detail || opt.switches) {
                Task again;
                if (!task_stat(files.read(sub+"/stat"),again) || again.start!=t.start) continue;
            }
            children.add(detail);
            ++threads;
            found = true;
        }
        resources.observe(files,path,p.id,p.start);
        auto process=describe(p,path,false);
        Task check;
        if ((type=="tid" && !found) || !task_stat(files.read(path+"/stat"),check) || check.start!=p.start) {
            covered=false;
            continue;
        }
        if (!resources.rows.count({p.id,p.start})) covered=false;
        Object item;
        item.add("process",process);
        item.add("threads",children.str());
        tasks.add(item.str());
        if (opt.tcp) selected.emplace_back(p.id,p.start);
        ++count;
    }
    result.add("status",quote(type.empty() ? "disabled" : count ? "ok" : "not_found_or_denied"));
    result.add("truncated",truncated ? "true" : "false");
    if (opt.pss) rollups.launch(files,last_ms);
    result.add("items",tasks.str());
    if (opt.fd_detail) {
        bool valid=count && covered && !truncated && count==resources.rows.size();
        result.add("dma",resources.group.report(valid,true));
    }
    return result.str();
}

string System::collect(int64_t now_ms) {
    dt = last_ms < 0 ? 0 : (now_ms-last_ms)/1000.;
    last_ms = now_ms;
    Object system;
    auto cores = cpu(system);
    system.add("cores",cores);
    system.add("memory",memory());
    if (!opt.basic || thermal_ms<0 || now_ms-thermal_ms>=5000) {
        cached_thermal=thermals();
        thermal_ms=now_ms;
    }
    system.add("thermal",cached_thermal);
    system.add("thermal_ms",std::to_string(thermal_ms));
    system.add("disks",opt.basic && !opt.devices?"[]":disks());
    if (thermal_nodes.clipped || block.clipped) system.add("topology_truncated","true");
    system.add("network",opt.basic && !opt.devices?"[]":interfaces());
    system.add("target",processes());
    previous = std::move(current);
    current.clear();
    return system.str();
}
} // namespace edge
