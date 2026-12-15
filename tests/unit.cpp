#include "core.hpp"
#include "view.hpp"
#include "bsp.hpp"
#include "../timing/worker.hpp"
#include "diagnostics.hpp"
#include <sys/mman.h>
#include <netinet/in.h>
#include "camera.hpp"
#include <sys/socket.h>
#include <time.h>
#include "system.hpp"
#include "rockchip.hpp"
#include <filesystem>
#include <unistd.h>
#include <cassert>
#include <iostream>
#include <limits>

using namespace edge;
namespace fs = std::filesystem;

struct Fixture {
    string root;
    Fixture() {
        char path[] = "/tmp/edge-test.XXXXXX";
        if (!mkdtemp(path)) throw std::runtime_error("mkdtemp");
        root = path;
    }
    ~Fixture() { std::error_code ec; fs::remove_all(root, ec); }
    void put(string path, string data) {
        fs::create_directories(fs::path(root+path).parent_path());
        std::ofstream out(root+path);
        out << data;
        assert(out);
    }
};

static string sample_stat(int id, int ticks, int start) {
    return std::to_string(id) + " (a ) b) S 1 2 3 4 5 6 7 8 9 10 " +
        std::to_string(ticks) + " 0 0 0 20 0 1 0 " + std::to_string(start) + " 512 3";
}

static void bsp_checks() {
    Fixture f;
    auto empty=bsp({f.root});
    assert(empty.find("\"i2c\":null")!=string::npos && empty.find("\"camera_irqs\":null")!=string::npos);
    string path="/sys/bus/i2c/devices/";
    f.put(path+"1-001a/name","sensor\n");
    f.put(path+"1-001a/power/runtime_status","suspended\n");
    fs::create_symlink("../../drivers/sensor",f.root+path+"1-001a/driver");
    f.put(path+"5-0036/name","missing\n");
    f.put(path+"2-0036/other","");
    f.put(path+"i2c-3/name","adapter");
    f.put("/sys/class/video4linux/video5/name","rkisp_mainpath");
    fs::create_symlink("../../../rkisp-vir0",f.root+"/sys/class/video4linux/video5/device");
    f.put("/proc/interrupts"," CPU0 CPU1\n 3: 9 3 128 Edge ISP\n 4: 0 0 GIC SPI\n");
    auto r=bsp({f.root});
    for (auto key:{"\"bound\"","\"unbound\"","\"unknown\"","suspended","rkisp-vir0","\"total\":\"12\""})
        assert(r.find(key)!=string::npos);
    assert(r.find("adapter")==string::npos && r.find("SPI")==string::npos);
    f.put("/proc/interrupts"," CPU0 CPU1\n 3: 9 GIC Edge ISP\n");
    assert(bsp({f.root}).find("\"camera_irqs\":null")!=string::npos);
    for (int i=6;i<=70;++i) f.put(path+std::to_string(i)+"-001a/name","a");
    assert(bsp({f.root}).find("\"truncated\":true")!=string::npos);
}

static void view_test() {
    CameraWindow c;
    auto rate=[&](int n,int id=1) {
        auto ns=std::to_string(1000000000LL*n);
        auto v="{\"now_ns\":"+ns+",\"instance\":"+std::to_string(id)+
            ",\"frame\":{\"serial\":"+std::to_string(n)+",\"sent_ns\":"+ns+
            ",\"complete_ns\":"+ns+",\"phase\":2,\"accepted\":"+std::to_string(n*15)+
            ",\"completed\":"+std::to_string(n*30)+"}}";
        return c.rates({v});
    };
    assert(rate(1)=="FPS -   Hz -" && rate(2)=="FPS 30.00   Hz 15.00");
    assert(rate(3,2)=="FPS -   Hz -" && rate(7,2)=="FPS -   Hz -");
    View v{R"({"nested":[{"key":"a\",b"}],"key":0,"missing":null})"};
    assert(v["key"].value()==0 && !v["missing"].present() && !v["absent"].present());
    assert(v["nested"].items()[0]["key"].text()=="a\\\",b");
    View unsafe{"\"evil\033[2J\""};
    assert(unsafe.text()=="evil?[2J");
    std::cout<<"PASS terminal views, escaped keys, missing values and rate epochs\n";
}

static void rollup_test() {
    Fixture f;
    f.put("/proc/77/stat",sample_stat(77,300,456));
    f.put("/proc/77/smaps","Pss: 1000 kB\n");
    Options o;
    set_target(o,"pid","77");
    o.count=1;
    assert(System(o,{f.root}).collect(0).find("\"rollup\"")==string::npos);
    o.pss=true;
    assert(System(o,{f.root}).collect(0).find("\"pss_kib\":null")!=string::npos);
    f.put("/proc/77/smaps_rollup","Pss: 0 kB\nPss_Anon: 555 kB\nPrivate_Clean: 3 kB\nPrivate_Dirty: 7 kB\n");
    auto a=System(o,{f.root}).collect(0);
    assert(a.find("\"pss_kib\":0,\"private_kib\":10")!=string::npos);
    o.count=0;
    System live(o,{f.root});
    assert(live.collect(0).find("\"status\":\"pending\"")!=string::npos);
    bool seen=false;
    for (int i=1;i<=200 && !seen;++i) {
        usleep(5000);
        seen=live.collect(i).find("\"pss_kib\":0")!=string::npos;
    }
    assert(seen);
    f.put("/proc/77/smaps_rollup","Pss: -1 kB\n");
    assert(live.collect(29999).find("\"pss_kib\":0")!=string::npos);
    f.put("/proc/77/stat",sample_stat(77,301,500));
    assert(live.collect(30000).find("\"status\":\"pending\"")!=string::npos);
    assert(read_rollup({f.root},"/proc/77",0).find("\"pss_kib\":null")!=string::npos);
    std::cout<<"PASS one-shot and deferred PSS, missing rollup, cache and lifetime\n";
}

static void activity_test() {
    Fixture f;
    f.put("/proc/77/stat",sample_stat(77,300,456));
    f.put("/proc/77/task/78/stat",sample_stat(78,4,457));
    f.put("/proc/77/task/78/status","voluntary_ctxt_switches: 10\nnonvoluntary_ctxt_switches: 2\n");
    f.put("/proc/77/io","rchar: 1000\nwchar: 300\nread_bytes: 0\nwrite_bytes: 5\n");
    Options o;
    set_target(o,"pid","77");
    assert(System(o,{f.root}).collect(0).find("voluntary_s")==string::npos);
    o.task_detail=true;
    System sys(o,{f.root});
    auto a=sys.collect(0);
    assert(a.find("\"voluntary_s\":null")!=string::npos);
    f.put("/proc/77/task/78/status","voluntary_ctxt_switches: 16\nnonvoluntary_ctxt_switches: 4\n");
    f.put("/proc/77/io","rchar: 1200\nwchar: 100\nread_bytes: 0\nwrite_bytes: 4101\n");
    auto b=sys.collect(2000);
    for (auto s:{"\"voluntary_s\":3","\"involuntary_s\":1","\"read_Bps\":0",
                 "\"write_Bps\":2048","\"rchar_Bps\":100","\"wchar_Bps\":null"})
        assert(b.find(s)!=string::npos);
    f.put("/proc/77/task/78/stat",sample_stat(78,4,459));
    fs::remove(f.root+"/proc/77/io");
    auto c=sys.collect(3000);
    assert(c.find("\"voluntary_s\":null")!=string::npos);
    assert(c.find("\"wchar_Bps\":null,\"status\":\"unavailable\"")!=string::npos);
    f.put("/proc/77/io","wchar: 1100\nread_bytes: -1\n");
    assert(sys.collect(4000).find("\"wchar_Bps\":null,\"status\":\"partial\"")!=string::npos);
    assert(sys.collect(9000).find("\"involuntary_s\":null")!=string::npos);
    std::cout<<"PASS task switches, I/O accounting, warmup, missing counters and resets\n";
}

static void buffers_test() {
    Fixture f;
    f.put("/dmabuf:one","");
    for (string id:{"77","78"}) {
        auto base="/proc/"+id;
        f.put(base+"/fdinfo/1","size:\t4096\ncount:\t93\nexp_name: drm\n");
        fs::create_directories(f.root+base+"/fd");
        fs::create_symlink(f.root+"/dmabuf:one",f.root+base+"/fd/1");
    }
    // Relative link targets also allow testing the kernel link spelling.
    auto dir=f.root+"/proc/77/fd/";
    fs::create_symlink("dmabuf:fixture",dir+"2");
    fs::create_symlink("dmabuf:fixture",dir+"3");
    fs::create_symlink("pipe:[11]",dir+"4");
    f.put("/proc/77/fd/dmabuf:fixture","");
    for (string id:{"2","3"}) f.put("/proc/77/fdinfo/"+id,"size: 4096\nexp_name: drm\ncount: 93\n");
    Resources r;
    r.begin(0,true);
    r.observe({f.root},"/proc/77",77,1);
    auto row=r.get(77,1);
    assert(row.find("\"refs\":2,\"objects\":1,\"bytes\":4096")!=string::npos);
    assert(row.find("\"pipe\":1")!=string::npos && row.find("fixture")==string::npos);
    fs::create_hard_link(dir+"dmabuf:fixture",f.root+"/proc/78/fd/dmabuf:same");
    fs::create_symlink("dmabuf:same",f.root+"/proc/78/fd/2");
    f.put("/proc/78/fdinfo/2","size: 4096\nexp_name: drm\n");
    r.observe({f.root},"/proc/78",78,1);
    assert(r.group.refs==3 && r.group.bytes==4096 && r.group.shared==1);
    f.put("/proc/78/fdinfo/2","size: 4096\n");
    r.begin(5000,true);
    r.observe({f.root},"/proc/78",78,1);
    assert(!r.group.complete && r.get(78,1).find("\"bytes\":null")!=string::npos);
    r.begin(10000,true);
    r.remaining=1;
    r.observe({f.root},"/proc/77",77,1);
    assert(!r.group.complete && r.get(77,1).find("\"count\":4")!=string::npos);
    assert(!dma_size("size: -1\nexp_name: drm\n"));
    BufferSet aliases;
    aliases.add({1,1},16,77);
    aliases.add({1,1},32,77);
    assert(!aliases.complete);
    std::cout<<"PASS FD classification, DMA aliasing, sharing, incomplete data and bounded detail\n";
}

static void resources_test() {
    Fixture f;
    f.put("/proc/meminfo","CmaTotal: 4096 kB\nCmaFree: 0 kB\n");
    auto stat=sample_stat(77,3,456);
    stat.replace(stat.find(" 1 0 456"),8," 9 0 456");
    f.put("/proc/77/stat",stat);
    f.put("/proc/77/limits","Max open files     512   4096  files\n");
    f.put("/proc/77/fd/5","");
    f.put("/proc/77/fd/ignore","");
    Options o;
    set_target(o,"pid","77");
    System sys(o,{f.root});
    auto a=sys.collect(1000);
    for (auto s:{"\"CmaTotal_kib\":4096","\"CmaFree_kib\":0","\"thread_count\":9",
                 "\"soft_limit\":512","\"count\":1"}) assert(a.find(s)!=string::npos);
    f.put("/proc/77/fd/6","");
    assert(sys.collect(5999).find("\"count\":1")!=string::npos);
    assert(sys.collect(6000).find("\"count\":2")!=string::npos);
    Resources limited;
    limited.begin(0);
    limited.budget=1;
    limited.observe({f.root},"/proc/77",77,456);
    assert(limited.get(77,456).find("\"status\":\"truncated\",\"count\":null")!=string::npos);
    f.put("/proc/77/stat",sample_stat(77,0,457));
    assert(sys.collect(7000).find("\"fd\":null")!=string::npos);
    fs::remove_all(f.root+"/proc/77/fd");
    fs::remove(f.root+"/proc/meminfo");
    auto b=sys.collect(11000);
    assert(b.find("\"count\":null")!=string::npos && b.find("\"CmaFree_kib\":null")!=string::npos);
    std::cout<<"PASS CMA, total threads, bounded FD snapshots and cache identity\n";
}

static void linux_metrics() {
    Task task;
    assert(task_stat(sample_stat(77,300,456),task));
    assert(task.id==77 && task.name=="a ) b" && task.ticks==300 && task.start==456);
    assert(task.major==9 && task.faults==7 && task.rss==3);
    assert(!task_stat("1 (oops",task));
    Fixture f;
    f.put("/proc/77/stat",sample_stat(77,300,456));
    f.put("/proc/77/comm","a ) b\n");
    f.put("/proc/78/status","Tgid:\t77\n");
    f.put("/proc/77/task/78/stat",sample_stat(78,4,457));
    f.put("/proc/77/task/78/schedstat","20000000 1000000 3");
    f.put("/sys/fs/cgroup/system.slice/test.service/cgroup.procs","77\n");
    f.put("/proc/stat","cpu 20 0 0 80 0 0 0 0\ncpu7 20 0 0 80 0 0 0 0\nctxt 10\n");
    f.put("/sys/block/mmcblk0/size","2");
    f.put("/proc/diskstats","1 0 mmcblk0 0 0 1 0 0 0 2\n");
    f.put("/proc/net/dev","led: 50 0 0 0 0 0 0 0 100\n");
    for (auto type : {"pid","name","tid","unit"}) {
        Options o;
        string k = type;
        set_target(o,k,k=="pid"?"77":k=="tid"?"78":k=="unit"?"test.service":"a ) b");
        string json = System(o,{f.root}).collect(1);
        assert(json.find("\"pid\":77")!=string::npos && json.find("\"tid\":78")!=string::npos);
    }
    Options o;
    set_target(o,"pid","77");
    System system(o,{f.root});
    auto light=o;
    light.basic=true;
    auto minimal=System(light,{f.root}).collect(1000);
    assert(minimal.find("\"tid\":")==string::npos && minimal.find("\"cores\":[]")!=string::npos);
    auto a = system.collect(1000);
    assert(a.find("\"cpu_pct\":null")!=string::npos);
    f.put("/proc/stat","cpu 45 0 0 155 0 0 0 0\ncpu7 45 0 0 155 0 0 0 0\nctxt 90\n");
    f.put("/proc/77/task/78/schedstat","30000000 3000000 5");
    f.put("/proc/diskstats","1 0 mmcblk0 0 0 3 0 0 0 5\n");
    f.put("/proc/net/dev","led: 56 0 0 0 0 0 0 0 115\n");
    auto b=system.collect(2000);
    for (string pair : {"\"id\":\"7\"","\"busy_pct\":25","\"switches_s\":80","\"rx_Bps\":6",
                        "\"write_Bps\":1536","\"runnable_wait_ms_s\":2","\"running_ms_s\":10"})
        assert(b.find(pair)!=string::npos);
    f.put("/proc/77/stat",sample_stat(77,800,555));
    f.put("/proc/net/dev","led: 2 0 0 0 0 0 0 0 3\n");
    auto c=system.collect(3000);
    assert(c.find("\"start_ticks\":\"555\",\"name\":\"a ) b\",\"state\":\"S\",\"cpu_pct\":null")!=string::npos);
    assert(c.find("\"rx_Bps\":null")!=string::npos);
    fs::remove(f.root+"/proc/77/stat");
    assert(system.collect(4000).find("not_found_or_denied")!=string::npos);
    std::cout<<"PASS selectors, sparse cores, rates, PID reuse, counter reset and target exit\n";
}

static void platform_checks() {
    Fixture f;
    const string path="/sys/firmware/devicetree/base/compatible";
    f.put("/sys/kernel/debug/rknpu/load","NPU load: 56%");
    f.put("/proc/rkrga/load","load = 0%");
    for (string name:{"fsl,imx6ull","nvidia,tegra234","brcm,bcm2711","other,rk3568",""}) {
        f.put(path,string("vendor,board")+char(0)+name);
        Rockchip chip({f.root});
        assert(chip.platform().find("\"adapter\":\"linux\"")!=string::npos);
        assert(chip.collect(1)=="null");
        if (name=="other,rk3568"||name.empty()) assert(chip.platform().find(":null")!=string::npos);
        else assert(chip.platform().find(name)!=string::npos);
    }
    f.put(path,string("rockchip,rk3568-evb")+char(0)+"rockchip,rk3568");
    Rockchip chip({f.root});
    assert(chip.platform().find("\"rockchip,rk3568\"")!=string::npos);
    auto sample=chip.collect(1);
    for (auto item:{"\"npu_load\":true","\"rga_load\":true","\"isp_counters\":false","\"devfreq_nodes\":false"})
        assert(sample.find(item)!=string::npos);
    f.put("/sys/kernel/debug/rknpu/load","unsupported");
    assert(chip.collect(2).find("\"npu_load\":false")!=string::npos);
    f.put(path,"rockchip,rk3568-board");
    assert(Rockchip({f.root}).platform().find(":null")!=string::npos);
    std::cout<<"PASS compatible tokens, generic fallback and changing per-sample sources\n";
}

static void bounded_discovery() {
    Fixture f;
    Files files{f.root};
    bool clipped=false;
    f.put("/proc/values","12345");
    assert(files.read("/proc/values",5,&clipped)=="12345" && !clipped);
    assert(files.read("/proc/values",4,&clipped).empty() && clipped);
    f.put("/proc/extra","test");
    clipped=false;
    assert(files.list("/proc",&clipped,1).size()==1 && clipped);
    assert(files.list("/proc",nullptr,1).empty());
    DeviceDirectory dirs;
    f.put("/sys/block/old/device","1");
    assert(dirs.get(files,"/sys/block",0).size()==1);
    f.put("/sys/block/new/device","1");
    assert(dirs.get(files,"/sys/block",4999).size()==1);
    assert(dirs.get(files,"/sys/block",5000).size()==2);
    fs::remove_all(f.root+"/sys/block/old");
    assert(dirs.get(files,"/sys/block",10000).front()=="new");
    f.put("/proc/device-tree/compatible","rockchip,rk3568");
    Rockchip chip(files);
    assert(chip.collect(0).find("\"isp\":[]")!=string::npos);
    f.put("/proc/rkisp-vir1","Output rkisp_selfpath Format:NV12 Size:640x480 (frame:1 frameloss:0)\n");
    assert(chip.collect(1000).find("rkisp_selfpath")==string::npos);
    assert(chip.collect(5000).find("rkisp_selfpath")!=string::npos);
    f.put("/proc/rkisp-vir1","Output rkisp_selfpath Format:NV12 Size:640x480 (frame:31 frameloss:0)\n");
    assert(chip.collect(6000).find("\"fps\":30")!=string::npos);
    fs::remove(f.root+"/proc/rkisp-vir1");
    assert(chip.collect(7000).find("\"isp\":[]")!=string::npos);
    Options opt;
    set_target(opt,"unit","sample.service");
    f.put("/sys/fs/cgroup/system.slice/sample.service/cgroup.procs",string(65537,'1'));
    assert(!camera::find_owner(opt,files));
    assert(System(opt,files).collect(0).find("\"truncated\":true")!=string::npos);
    // Thousands of memberships below the byte cap exercise the count cap.
    string members;
    for (int i=1;i<=4097;++i) members+=std::to_string(i)+"\n";
    f.put("/sys/fs/cgroup/system.slice/sample.service/cgroup.procs",members);
    f.put("/proc/1/comm","camera_service\n");
    assert(!camera::find_owner(opt,files));
    assert(System(opt,files).collect(0).find("\"truncated\":true")!=string::npos);
    for (int i=1;i<=257;++i) f.put("/sys/block/d"+std::to_string(i)+"/device","1");
    assert(dirs.get(files,"/sys/block",15000).size()==256 && dirs.clipped);
    assert(System(opt,files).collect(0).find("\"topology_truncated\":true")!=string::npos);
    std::cout<<"PASS bounded file reads, topology refresh, counters and oversized groups\n";
}

static void hardware_metrics() {
    Fixture f;
    assert(Rockchip({f.root}).collect(10)=="null");
    f.put("/proc/device-tree/compatible",string("rockchip,rk3588-evb")+char(0)+"rockchip,rk3588");
    f.put("/sys/kernel/debug/rknpu/load","NPU load: Core0: 0%, Core1: 56%, Core2: 101%,");
    f.put("/sys/class/devfreq/another.npu/cur_freq","1000000000");
    f.put("/sys/class/devfreq/another.npu/load","100@1000000000Hz");
    f.put("/sys/class/devfreq/test.gpu/cur_freq","600000000");
    f.put("/sys/class/devfreq/test.gpu/device/utilisation","23");
    Rockchip gpu({f.root});
    const auto skipped=gpu.collect(1000);
    assert(skipped.find("\"busy_pct\":null")!=string::npos);
    assert(skipped.find("\"mhz\":600")!=string::npos);
    assert(gpu.collect(2000,true).find("\"busy_pct\":23")!=string::npos);
    f.put("/sys/class/devfreq/test.gpu/device/utilisation","0");
    assert(gpu.collect(3000,true).find("\"busy_pct\":0")!=string::npos);
    assert(gpu.collect(4000).find("\"busy_pct\":null")!=string::npos);
    auto isp=[&](int n) {
        f.put("/proc/rkisp-vir2","Output  rkisp_mainpath Format:NV12 Size:640x480 (frame:"+
                std::to_string(n)+" rate:33ms delay:1ms frameloss:0)\n");
    };
    isp(5);
    Rockchip chip({f.root});
    auto a=chip.collect(1000);
    for (string pair:{"\"soc\":\"rk3588\"","\"mhz\":1000","\"pct\":0","\"pct\":56",
                      "\"rga_pct\":null","\"fps\":null"})
        assert(a.find(pair)!=string::npos);
    assert(a.find("Core2")==string::npos);
    f.put("/sys/kernel/debug/rknpu/load","NPU load: 43%");
    f.put("/proc/rkrga/load","load = 12%");
    isp(35);
    auto b=chip.collect(2000);
    for (string pair:{"\"pct\":43","\"rga_pct\":12","\"fps\":30"})
        assert(b.find(pair)!=string::npos);
    f.put("/sys/kernel/debug/rknpu/load","NPU load: 30@600000000Hz");
    f.put("/proc/rkrga/load","not a percentage");
    isp(1);
    auto c=chip.collect(3000);
    for (string pair:{"\"npu\":[]","\"rga_pct\":null","\"fps\":null"})
        assert(c.find(pair)!=string::npos);
    std::cout<<"PASS generic Linux fallback, multi-core NPU fixture, unknown loads, ISP resets\n";
}

static void camera_checks(){
    using namespace edge::camera;
    const int owner=getpid();
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC,&t);
    uint64_t now=uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
    Snapshot s{};
    s.owner=owner; s.recorder=owner; s.instance=UINT64_MAX;
    s.version=2; s.length=v2_bytes; s.now_ns=now;
    auto& f=s.frame;
    f.version=2; f.size=sizeof f; f.instance=s.instance; f.serial=1; f.phase=2;
    f.sent_ns=now; f.complete_ns=now-10; f.epoch=f.generation=f.health=1;
    f.accepted=f.received=10; f.valid_ns=now-30; f.result_ready_ns=now-32;
    f.result_source_ns=now-100;
    assert(valid(s,owner,now) && !valid(s,owner+1,now));
    DetailDemand detail;
    auto probe=s;
    assert(!detail.sample(probe) && detail.sample(probe,true));
    assert(encode(probe,now).find("\"diagnostics\":null")!=string::npos);
    probe.frame.clients=1; assert(detail.sample(probe));
    assert(!detail.sample(probe,false,false) && detail.sample(probe,true,false));
    probe.frame.clients=0; assert(!detail.sample(probe));
    probe.frame.busy=1; assert(detail.sample(probe) && !detail.sample(probe,false,false));
    probe.frame.busy=0; probe.frame.queue_bytes=1; assert(detail.sample(probe));
    probe.frame.queue_bytes=0; probe.frame.sealed=1;
    assert(detail.sample(probe) && !detail.sample(probe));
    probe.instance=17; probe.frame.sealed=0; assert(!detail.sample(probe));
    probe.frame.admission=2; assert(detail.sample(probe));
    probe.frame.admission=0; probe.frame.event=1; assert(detail.sample(probe));
    assert(encode(s,now).find("\"ready_to_accept_ns\":\"2\"")!=string::npos);
    assert(encode(s,now+3000000000ULL).find("\"result_age\":null")!=string::npos);
    auto bad=s; bad.frame.instance=0; assert(!valid(bad,owner,now));
    bad=s; bad.frame.size=1; assert(!valid(bad,owner,now));
    bad=s; bad.version=3; assert(!valid(bad,owner,now));
    int fd[2];
    assert(socketpair(AF_UNIX,SOCK_SEQPACKET,0,fd)==0);
    Snapshot out{};
    {
        auto sample=s;
        auto& p=sample.frame;
        sample.now_ns=p.sent_ns=UINT64_MAX-1;
        p.valid_ns=p.sent_ns-1;
        p.result_ready_ns=p.valid_ns-1;
        p.result_source_ns=p.valid_ns-200000000;
        p.reject[1]=9;
        auto json=encode_v2(sample,UINT64_MAX,{});
        const View old{json};
        assert(old["instance"].raw=="18446744073709551615");
        assert(old["now_ns"].raw=="18446744073709551614");
        assert(old["max_temp_mc"].raw=="null" && old["fds"].raw=="-1" && old["rss_kib"].raw=="-1");
        assert(old["diagnostics"].raw.empty() && old["schema"].raw.empty());
        assert(old["frame"]["stale"].raw=="9");
        assert(old["frame"]["result_age"]["ready_to_accept_ns"].raw=="1");
        assert(old["frame"]["result_age"]["src_to_accept_ns"].raw=="200000000");
        assert(encode(sample,UINT64_MAX).find("\"now_ns\":\"18446744073709551614\"")!=string::npos);
        --p.result_source_ns;
        assert(encode_v2(sample,UINT64_MAX,{}).find("\"result_age\":null")!=string::npos);
        assert(encode_v2(s,now+2000000000,{}).find("\"result_age\":null")!=string::npos);
        Fixture proc;
        proc.put("/proc/47/stat",sample_stat(47,100,7));
        proc.put("/proc/47/fd/0","");
        proc.put("/proc/47/fd/49","");
        proc.put("/proc/47/fd/invalid","");
        proc.put("/sys/class/thermal/thermal_zone1/temp","-3000\n");
        proc.put("/sys/class/thermal/thermal_zone2/temp","-1200\n");
        proc.put("/sys/class/thermal/thermal_zone3/temp","48000bad");
        proc.put("/sys/class/thermal/thermal_zoneX/temp","65000");
        auto metrics=v2_metrics({proc.root},47);
        assert(metrics.rss_kib==3*sysconf(_SC_PAGESIZE)/1024 && metrics.fds==2);
        assert(metrics.max_temp_mc==-1200);
        assert(v2_metrics({proc.root},-1).fds==-1 && v2_metrics({proc.root},48).rss_kib==-1);
    }
    assert(send(fd[0],&s,v2_bytes,0)==v2_bytes);
    assert(!receive(fd[1],owner+1,out) && receive(fd[1],owner,out));
    s.version=f.version=3; s.length=v3_bytes; f.size=448;
    s.open_reject[2]=4; s.orphans=1; s.blocked_since_ns=now-5;
    assert(send(fd[0],&s,v3_bytes,0)==v3_bytes && receive(fd[1],owner,out));
    assert(encode(out,now).find("\"open_reject\":[0,0,4,0,0,0]")!=string::npos);
    assert(encode(out,now).find("audited_ns")==string::npos);
    assert(send(fd[0],&s,sizeof s,0)==sizeof s && !receive(fd[1],owner,out));
    s.version=4; s.length=sizeof s; s.audited_ns=now-10; s.invalid_receipts=15; s.holds=1;
    assert(send(fd[0],&s,sizeof s,0)==sizeof s && receive(fd[1],owner,out));
    assert(encode(out,now).find("\"invalid_receipts\":15")!=string::npos);
    bad=s; bad.frame.version=4; assert(!valid(bad,owner,now));
    bad=s; bad.audited_ns=now+1; assert(!valid(bad,owner,now));
    assert(send(fd[0],&s,sizeof s-1,0)==sizeof s-1 && !receive(fd[1],owner,out));
    char large[sizeof s+1]={};
    assert(send(fd[0],large,sizeof large,0)==sizeof large && !receive(fd[1],owner,out));
    close(fd[0]); close(fd[1]);
    Fixture tree; Options opt; set_target(opt,"unit","sample.service");
    const string group="/sys/fs/cgroup/system.slice/sample.service/cgroup.procs";
    tree.put(group,"11\n"); tree.put("/proc/11/comm","camera_service\n");
    assert(find_owner(opt,{tree.root})==11);
    tree.put(group,"12\n"); tree.put("/proc/12/comm","camera_service\n");
    assert(find_owner(opt,{tree.root})==12);
    tree.put(group,"11\n12\n"); assert(!find_owner(opt,{tree.root}));
    tree.put("/proc/11/status","PPid:\t1\n");
    tree.put("/proc/12/status","PPid:\t11\n");
    assert(find_owner(opt,{tree.root})==11);
    tree.put(group,"12\n11\n");
    assert(find_owner(opt,{tree.root})==11);
    tree.put("/proc/12/status","PPid:\t1\n");
    assert(!find_owner(opt,{tree.root}));
    std::cout<<"PASS v2 peer, lengths, lifetime, clock and supervisor change\n";
}

static void diagnostics_test() {
    using namespace edge::diagnostics;
    Queues tx;
    std::istringstream tcp("0: addr addr 01 00010000:00000000 00:0 0 0 0 1834\n"
                           "1: addr addr 0A 00000005:00000000 00:0 0 0 0 1835\n");
    queues(tcp,tx);
    assert(tx.size()==1 && tx.at("socket:[1834]")==65536);
    int a=memfd_create("rkcam-preview-v1",MFD_CLOEXEC);
    int b=memfd_create("rkcam-evw-v1",MFD_CLOEXEC);
    int listener=socket(AF_INET,SOCK_STREAM,0),peer=socket(AF_INET,SOCK_STREAM,0);
    sockaddr_in addr{};
    addr.sin_family=AF_INET;
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    auto ptr=reinterpret_cast<sockaddr*>(&addr);
    socklen_t len=sizeof addr;
    assert(bind(listener,ptr,len)==0 && listen(listener,1)==0 && !getsockname(listener,ptr,&len));
    int small=4096;
    assert(!setsockopt(peer,SOL_SOCKET,SO_RCVBUF,&small,sizeof small));
    assert(!connect(peer,ptr,len));
    int conn=accept(listener,nullptr,nullptr);
    assert(conn>=0 && a>=0 && b>=0);
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC,&t);
    uint64_t now=t.tv_sec*1000000000ull+t.tv_nsec;
    Preview v{};
    v.version=1;v.sample=now;v.count=2;
    v.rows[0]={conn,1,0,124,5,6,18,54000};
    v.rows[1]={peer,0,0,9,0,0,0,0};
    Writer w{};
    w.version=1;w.phase=2;w.generation=now;w.tid=77;w.bytes=4000;w.waiting=2;
    w.oldest=now-50000000;w.max_wait=66000000;w.observer=-1;w.saved=1;
    w.last.first=now-10000000;w.last.initial=now-5000000;
    w.last.tid=77;w.last.count=3;w.last.total=8000000;
    auto sample=[&]{
        assert(pwrite(a,&v,sizeof v,0)==sizeof v && pwrite(b,&w,sizeof w,0)==sizeof w);
        return diagnostics::collect(getpid(),getppid());
    };
    auto row=sample();
    for (const auto* s:{"\"mode\":\"PLAY\"","\"mode\":\"SETUP\"","\"send_bytes\":0",
        "\"lag_ms\":600","\"max_wait_ms\":66","\"reclaim_ms\":8","\"bytes\":4000"})
        assert(row.find(s)!=string::npos);
    assert(View{row}["writer"]["observer"]["first_reclaim_age_ms"].value()>=10);
    assert(View{row}["writer"]["observer"]["first_positive_age_ms"].value()>=5);
    assert(diagnostics::collect(getpid(),getppid()+1)=="null");
    // Bound the backlog exercise to this socket on the loopback interface.
    const string payload(65536,'x');
    assert(send(conn,payload.data(),payload.size(),MSG_DONTWAIT)>8192);
    row=sample();
    auto pos=row.find("\"send_bytes\":");
    assert(pos!=string::npos && std::stoul(row.substr(pos+13))>0);
    v.rows[0].outside=1;w.last.tid=10;
    row=sample();
    assert(row.find("\"lag_ms\":null")!=string::npos && row.find("\"observer\":null")!=string::npos);
    close(conn);
    assert(sample().find("\"mode\":\"changed\"")!=string::npos);
    v.seq=1;w.version=9;
    assert(sample()=="{\"clients\":null,\"writer\":null}");
    v.seq=2;v.sample=now-3000000000;
    assert(sample()=="{\"clients\":null,\"writer\":null}");
    close(a);close(b);close(peer);close(listener);
}

#include "../trace/pmu.hpp"
#include "journal.hpp"
static void migration_test() {
    edge::Journal j(19,30);
    j.parse("[ 29.5] unit[19]: rtsp-ring: in=80");
    j.parse("[ 30.5] unit[20]: rtsp-ring: in=80");
    assert(edge::View{j.report(31)}["ring_fps_status"].text()=="missing");
    j.parse("[ 31.5] unit[19]: rtsp-ring: in=100");
    j.parse("[ 32.5] unit[19]: >>> 检测统计 5s: 命中 0/75");
    assert(!edge::View{j.report(33)}["ring_fps"].present());
    j.parse("[ 36.5] unit[19]: rtsp-ring: in=250");
    j.parse("[ 37.5] unit[19]: >>> 检测统计 10s: 命中 15/75");
    assert(edge::View{j.report(38)}["ring_fps"].value()==30);
    assert(edge::View{j.report(38)}["hit_pct"].value()==20);
    assert(edge::View{j.report(51)}["ring_fps_status"].text()=="stale");
    j.parse("[ 41.5] unit[19]: rtsp-ring: in=1");
    assert(!edge::View{j.report(42)}["ring_fps"].present());
    assert(!edge::View{j.report(42,"changed")}["hit_pct"].present());
    edge::Panel panel;
    auto show=[&](const string& clients) {
        string input="{\"camera\":{\"frame\":{},\"diagnostics\":{\"clients\":["+clients+"]}}}";
        string text;
        for (auto& line:panel.lines({input})) {
            if (line.find("RTSP ")==3 || line.find("     ")==0) assert(line.size()<=80);
            text+=line+'\n';
        }
        return text;
    };
    for (auto row:{"",R"({"mode":"SETUP","fd":7})",R"({"mode":"changed","fd":7})"})
        assert(show(row).find("evict")==string::npos);
    auto out=show(R"({"mode":"PLAY","fd":7,"outside":true,"skip":0,"evict":13})");
    assert(out.find("outside  skip 0  evict 13")!=string::npos && out.find("Send-Q - B")!=string::npos);
    assert(show(R"({"mode":"PLAY","fd":7,"frames":0,"lag_ms":0,"skip":0,"evict":0})").find("0 fr  lag 0 ms")!=string::npos);
}
int main() {
    edge::GroupCount pmu{2,200,100,1200,600};
    assert(pmu.usable() && pmu.scaled(pmu.cycles)==2400);
    assert(pmu.report().find("\"ipc\":0.5")!=std::string::npos);
    pmu.cycles=0;
    assert(pmu.report().find("\"ipc\":null")!=std::string::npos);
    pmu.running=0;
    assert(!pmu.usable());
    pmu.running=201;
    assert(!pmu.usable());
    migration_test();
    view_test();
    rollup_test();
    activity_test();
    buffers_test();
    resources_test();
    diagnostics_test();
    {
        Fixture fx;
        const string group="/sys/fs/cgroup/system.slice/fixture.service/cgroup.procs";
        fx.put(group,"10 21 23");
        fx.put("/proc/10/stat","10 (camera_service) S 1");
        fx.put("/proc/10/comm","camera_service\n");
        fx.put("/proc/21/stat","21 (worker-parent) S 10");
        fx.put("/proc/23/stat","23 (exe) S 21");
        const char argv[]="evrec\0--selfpath-worker\0";
        fx.put("/proc/23/cmdline",string(argv,sizeof argv));
        fx.put("/proc/21/exe","image");
        fx.put("/proc/23/exe","other");
        Files fsroot{fx.root};
        assert(!camera_worker(fsroot,"fixture.service"));
        fs::remove(fx.root+"/proc/23/exe");
        fs::create_hard_link(fx.root+"/proc/21/exe",fx.root+"/proc/23/exe");
        assert(camera_worker(fsroot,"fixture.service")==23);
        CameraChain chain;
        fx.put("/proc/25/comm","camera_service\n");
        fx.put("/proc/25/stat","25 (camera_service) R 10");
        for (auto order:{"10 21 23 25","25 23 21 10","10 25 21 23 23"}) {
            fx.put(group,order);
            assert(camera_worker(fsroot,"fixture.service",chain)==23);
            assert(chain.children==1 && chain.supervisor==10 && chain.recorder==21);
        }
        fx.put("/proc/25/stat","25 (camera_service) R 1");
        assert(!camera_worker(fsroot,"fixture.service",chain) && chain.error=="supervisor-ambiguous");
        fx.put("/proc/25/stat","25 (camera_service) Z 10");
        assert(camera_worker(fsroot,"fixture.service",chain)==23 && !chain.children);
        fx.put(group,"10 21 23");
        fx.put("/proc/23/stat","23 (exe) S 1");
        assert(!camera_worker(fsroot,"fixture.service"));
        fx.put("/proc/23/stat","23 (exe) S 21");
        fx.put(group,"10 21 23 24");
        fx.put("/proc/24/stat","24 (exe) S 21");
        fx.put("/proc/24/cmdline",string(argv,sizeof argv));
        assert(!camera_worker(fsroot,"fixture.service"));
    }
    camera_checks();
    bsp_checks();
    linux_metrics();
    platform_checks();
    bounded_discovery();
    hardware_metrics();
    assert(quote("q\"\\\n") == "\"q\\\"\\\\\\u000a\"");
    assert(number({}) == "null");
    assert(number(0) == "0");
    assert(number(std::numeric_limits<double>::infinity()) == "null");
    assert(parse_int("250", 250, 60000) == 250);
    for (auto text : {"1s", "-1", "0", "9999999999", ""}) {
        bool rejected = false;
        try { parse_int(text, 1, 1000); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    std::cout << "PASS core fields, escaping and argument bounds\n";
}
