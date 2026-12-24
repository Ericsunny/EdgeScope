#include "core.hpp"
#include "version.hpp"
#include "modules.hpp"
#include "tcp.hpp"
#include "journal.hpp"
#include "cost.hpp"
#include "compat.hpp"
#include "share.hpp"
#include <memory>
#include "view.hpp"
#include "bsp.hpp"
#include "camera.hpp"
#include "system.hpp"
#include "rockchip.hpp"
#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace {
using namespace edge;
using namespace std::chrono;
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }

void usage() {
    std::cout << "EdgeScope | read-only Linux metrics, NDJSON v1\n"
              << "  camera [--unit NAME.service] [--interval SEC] [--basic] [--journal | --journal-stats]\n"
              << "  camera --legacy           native passive camera panel\n"
              << "  [camera] --supervisor PID [--interval SEC] [--count N]   native v2 NDJSON\n"
              << "  watch [--lang en|zh]      live terminal or plain text\n"
              << "  watch --replay            render recorded EdgeScope NDJSON from stdin\n"
              << "  --interval-ms 250..60000  default 1000\n"
              << "  --count N                 exit after N samples\n"
              << "  --camera                  read local v4/v3/v2 via --unit or supervisor --pid\n"
              << "  --camera-detail           inspect recorder descriptors even while idle\n"
              << "  --modules LIST [--duration 1..60]   detail for 30s by default\n"
              << "  --list-modules           supported module names\n"
              << "  --share                   share a local basic subscription\n"
              << "  --no-self                 omit observer cost telemetry\n"
              << "  --full                    restore per-core, devices, threads and adaptive camera detail\n"
              << "  --gpu-busy                read potentially blocking GPU utilisation\n"
              << "  --bsp                     add passive I2C, video and camera IRQ inventory\n"
              << "  --fd-detail               classify target FDs and group DMA buffers\n"
              << "  --task-detail             sample thread switches and process I/O\n"
              << "  --pss                     sample target smaps_rollup every 30 s\n"
              << "  --compact                 send host metadata once per gateway stream\n"
              << "  --pipe                    exit when stdin closes\n"
              << "  --pid PID | --tid TID | --name COMM | --unit NAME.service\n";
}

Options parse(int argc, char** argv) {
    Options opt;
    opt.basic=true;
    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        if (arg=="watch" && i==1) { opt.watch=true; continue; }
        if (arg=="--replay") { opt.replay=true; continue; }
        if (arg=="--share") { opt.share=true; continue; }
        if (arg=="--no-self") { opt.self=false; continue; }
        if (arg == "--full") { opt.basic=false; continue; }
        if (arg == "--camera") { opt.camera=true; continue; }
        if (arg == "--camera-detail") { opt.camera_detail=true; continue; }
        if (arg == "--bsp") { opt.bsp=true; continue; }
        if (arg == "--gpu-busy") { opt.gpu_busy=true; continue; }
        if (arg == "--pipe") { opt.pipe = true; continue; }
        if (arg == "--fd-detail") { opt.fd_detail=true; continue; }
        if (arg == "--task-detail") { opt.task_detail=true; continue; }
        if (arg == "--pss") { opt.pss=true; continue; }
        if (arg == "--compact") { opt.compact=true; continue; }
        if (++i == argc) throw std::invalid_argument("missing option value");
        string value = argv[i];
        if (arg=="--lang" && opt.watch && (value=="en" || value=="zh")) opt.chinese=value=="zh";
        else if (arg=="--modules" && opt.modules.empty() && !value.empty()) opt.modules=value;
        else if (arg=="--duration" && !opt.duration) opt.duration=parse_int(value,1,60);
        else if (arg == "--count") opt.count = parse_int(value, 1, 10000000);
        else if (arg == "--interval-ms") opt.interval = parse_int(value, 250, 60000);
        else if (arg == "--pid" || arg == "--tid" || arg == "--name" || arg == "--unit")
            set_target(opt, arg.substr(2), value);
        else throw std::invalid_argument("unknown option");
    }
    if ((opt.watch && opt.pipe) || (opt.replay && !opt.watch))
        throw std::invalid_argument("watch and --pipe are separate outputs; replay requires watch");
    if (opt.fd_detail && opt.selector.empty()) throw std::invalid_argument("--fd-detail requires a target");
    if (opt.task_detail && opt.selector.empty()) throw std::invalid_argument("--task-detail requires a target");
    if (opt.pss && opt.selector.empty()) throw std::invalid_argument("--pss requires a target");
    if (opt.compact && !opt.pipe) throw std::invalid_argument("--compact requires --pipe");
    if (opt.camera_detail && !opt.camera)
        throw std::invalid_argument("--camera-detail requires --camera");
    if (opt.camera && opt.selector!="pid" && opt.selector!="unit")
        throw std::invalid_argument("--camera requires supervisor --pid or --unit");
    if (opt.modules.empty() && opt.duration) throw std::invalid_argument("--duration requires --modules");
    if (!opt.modules.empty() && (!opt.basic || opt.gpu_busy || opt.camera_detail || opt.task_detail ||
        opt.fd_detail || opt.pss || opt.bsp || opt.replay))
        throw std::invalid_argument("cannot combine timed modules with persistent detail flags or replay");
    if (opt.share && (!opt.basic || !opt.self || opt.replay || opt.bsp || opt.gpu_busy || opt.pss ||
        opt.fd_detail || opt.task_detail || opt.camera_detail || !opt.modules.empty()))
        throw std::invalid_argument("--share requires basic live sampling");
    if (!opt.duration) opt.duration=30;
    return opt;
}

bool wait_until_tick(steady_clock::time_point deadline, bool check_pipe,Hub* hub) {
    while (!stopping) {
        if (hub && !hub->alive()) return false;
        auto left = ceil<milliseconds>(deadline - steady_clock::now()).count();
        if (left <= 0) return true;
        pollfd fd{STDIN_FILENO, POLLIN, 0};
        int rc = poll(&fd, check_pipe ? 1 : 0, static_cast<int>(std::min<long long>(left, 500)));
        if (rc < 0 && errno != EINTR) throw std::runtime_error("poll failed");
        if (rc > 0) return false; // one-way stream; any input ends the session
    }
    return false;
}

// One read-only status connection per sample. Keep the first supervisor
// instance pinned and never mix host records or error text into stdout.
int supervisor_stream(const Options& opt) {
    const int owner=parse_int(opt.target,1,2147483647);
    uint64_t instance=0;
    for (int count=opt.count; !stopping;) {
        auto line=camera::supervisor_sample(owner,instance);
        if (line.empty()) {
            if (stopping) break;
            std::cerr<<(instance?"supervisor unavailable or replaced\n":
                                 "v2 supervisor status unavailable or invalid\n");
            return 1;
        }
        std::cout<<line<<'\n'<<std::flush;
        if (!std::cout) return 1;
        if (count && !--count) break;
        if (!wait_until_tick(steady_clock::now()+milliseconds(opt.interval),false,nullptr)) break;
    }
    return 0;
}

int run(const Options& opt,Hub* hub) {
    Panel panel;
    panel.zh=opt.chinese;
    Screen screen;
    if (opt.replay) {
        std::vector<char> line(1024*1024+1);
        int count=0;
        while (!stopping && std::cin.getline(line.data(),line.size())) {
            View s{line.data()};
            if (s["schema"].text()!="edgescope/1") throw std::invalid_argument("expected EdgeScope NDJSON");
            screen.draw(panel.lines(s));
            if (opt.count && ++count>=opt.count) break;
        }
        if (std::cin.fail() && !std::cin.eof()) throw std::invalid_argument("record exceeds 1 MiB");
        return 0;
    }
    utsname info{};
    if (uname(&info)) throw std::runtime_error("uname failed");
    Object host;
    host.add("arch", quote(info.machine));
    host.add("kernel", quote(info.release));
    bool detail=!opt.modules.empty();
    Options current=detail?detailed(opt):opt;
    auto system=std::make_unique<System>(current);
    auto tcpSampler=current.tcp?std::make_unique<tcp::Sampler>():nullptr;
    auto until=steady_clock::now()+seconds(opt.duration);
    bool shed=false;
    Rockchip chip;
    camera::DetailDemand demand;
    host.add("platform",chip.platform());
    Cost cost;
    auto deadline = steady_clock::now();
    for (uint64_t seq = 1; !stopping; ++seq) {
        if (hub && !hub->alive()) break;
        auto now = steady_clock::now();
        auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count();
        if (detail && (shed || now>=until)) {
            detail=false;
            tcpSampler.reset();
            current=opt;
            system=std::make_unique<System>(current);
        }
        Object sample;
        sample.add("modules",quote(detail?opt.modules:""));
        sample.add("shed",shed?"true":"false");
        sample.add("detail_left",detail?std::to_string(ceil<seconds>(until-now).count()):"0");
        sample.add("schema", quote("edgescope/1"));
        sample.add("seq", std::to_string(seq));
        sample.add("mono_ms", std::to_string(ms));
        // Only the negotiated pipe transport may omit this immutable object.
        if (!opt.compact || seq==1) sample.add("host", host.str());
        else sample.add("host_ref","1");
        sample.add("basic",opt.basic?"true":"false");
        if (opt.self) cost.begin();
        sample.add("linux", system->collect(ms));
        if (opt.self) cost.stage("linux");
        sample.add("rockchip", chip.collect(ms,current.gpu_busy,opt.basic && !current.devices));
        if (opt.self) cost.stage("chip");
        if (current.bsp) {
            sample.add("bsp",bsp({}));
            if (opt.self) cost.stage("bsp");
        }
        if (opt.camera) {
            auto row=camera::collect(current,demand,tcpSampler?&tcpSampler->links:nullptr);
            if (detail) {
                View c{row};
                auto f=c["frame"];
                shed=f["health"].value()!=1 || f["preroll_ready"].value()!=1 ||
                    f["throttled"].value()>0 || f["gaps"].value()>0 || f["stale"].value()>0 ||
                    f["encoder_failures"].value()>0 || f["return_failures"].value()>0;
            }
            sample.add("camera",row);
            if (opt.self) cost.stage("camera");
        }
        if (tcpSampler) {
            sample.add("tcp",tcpSampler->sample(system->selected,ms,opt.interval));
            if (opt.self) cost.stage("tcp");
        }
        if (opt.self) sample.add("observer",cost.sample(ms));
        sample.text+='}';
        cost.bytes=sample.text.size()+1;
        if (hub) hub->publish(sample.text);
        else if (opt.watch) screen.draw(panel.lines({sample.text}));
        else std::cout << sample.text << '\n' << std::flush;
        if (!std::cout || (opt.count && seq == unsigned(opt.count))) break;
        deadline += milliseconds(opt.interval);
        if (deadline <= steady_clock::now()) {
            ++cost.missed;
            deadline = steady_clock::now() + milliseconds(opt.interval);
        }
        if (!wait_until_tick(deadline, opt.pipe,hub)) break;
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && !std::strcmp(argv[1], "--help")) { usage(); return 0; }
    if (argc == 2 && (!std::strcmp(argv[1], "--version") || !std::strcmp(argv[1], "-V"))) {
        std::cout << "edgescope " << edge::version << "\n"; return 0;
    }
    if (argc==2 && !std::strcmp(argv[1],"--list-modules")) { std::cout<<available_modules<<'\n'; return 0; }
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    std::signal(SIGPIPE, SIG_IGN);
    try {
        string name=argv[0];
        const bool alias=name.substr(name.rfind('/')+1)=="rkcammon";
        const bool direct=argc>1 && !std::strcmp(argv[1],"--supervisor");
        auto o=(alias || direct)?camera_cli(argc,argv,1):argc>1 && !std::strcmp(argv[1],"camera")?
            camera_cli(argc,argv,2):parse(argc,argv);
        if (o.journal_stats) { std::cout<<journal_stats(o)<<'\n'; return 0; }
        if (o.supervisor_v2) return supervisor_stream(o);
        return o.share?subscribe(o,run,stopping):run(o,nullptr);
    }
    catch (const std::exception& error) {
        std::cerr << "edgescope: " << error.what() << '\n';
        return 2;
    }
}
