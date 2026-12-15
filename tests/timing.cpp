#include "../timing/window.hpp"
#include "../timing/guard.hpp"
#include <cassert>

int main() {
    edge::CameraGuard guard;
    assert(!guard.allow({"{}"}) && guard.reason=="snapshot");
    std::string idle=R"({"instance":"10","recorder":3,"closing":0,"errors":0,"frame":{"phase":2,"health":1,"preroll_ready":1,"busy":0,"event":0,"queue_bytes":0,"clients":0,"throttled":0,"result_age":{"src_to_accept_ns":"51000000"},"epoch":1,"generation":1,"gaps":0,"stale":0,"encoder_failures":0,"return_failures":0,"failed":0,"opened":0,"recovery_count":0,"packet_alloc_failures":0,"preview_alloc_failures":0,"sent_ns":"1000000000","completed":30,"accepted":15},"diagnostics":{"clients":[]}})";
    assert(guard.allow({idle}));
    for (std::string key:{"busy","event","clients","stale","gaps","return_failures","throttled"}) {
        auto row=idle;
        row.at(row.find("\""+key+"\":0")+key.size()+3)='1';
        assert(!guard.allow({row}) && !guard.reason.empty());
    }
    for (std::string key:{"stale","encoder_failures","return_failures","recovery_count"}) {
        auto row=idle;
        row.at(row.find("\""+key+"\":0")+key.size()+3)='1';
        assert(!guard.allow({row}) && guard.reason=="changed-"+key);
    }
    idle.at(idle.find("1000000000"))='2';
    assert(!guard.allow({idle}) && guard.reason=="frame-rate");
    edge::Window w(25);
    w.scheduler=w.driver=w.rga=true;
    w.read(" worker-25 [000] .... 1.000000: es_prep: (abc)");
    // Actual order on RK3568. A non-submission flush occurs on the worker.
    w.read(" worker-25 [000] .... 1.000100: rga2_dma_flush_range <-rga2_set_mmu_info");
    w.read(" worker-25 [000] .... 1.000200: rga2_dma_flush_range <-rga2_try_set_reg");
    w.read("        irq-9 [001] d.h. 1.000600: rga2_irq <-__handle_irq_event_percpu");
    assert(w.phase==edge::Window::prep && w.sum.jobs==1);
    w.helper_cpu_pct=1.25;
    w.guards=10;
    w.overlaps=1;
    w.setup_ms=2400;
    auto report=w.report(1000,1);
    assert(edge::View{report}["setup_ms"].value()==2400);
    assert(edge::View{report}["helper_cpu_pct"].value()==1.25);
    assert(edge::View{report}["child_checks"].value()==1);
    w.event(25,1001,"es_infer:");
    w.event(25,1002,"es_run:");
    w.event(25,1003,"rknpu_submit_ioctl <-ioctl");
    w.event(25,1004,"sched_switch: prev_pid=25 prev_state=S next_pid=9 ");
    w.event(9,1008,"sched_wakeup: pid=125 target_cpu=003");
    w.event(9,1011,"sched_wakeup: pid=25 target_cpu=003");
    w.event(9,1014,"sched_switch: prev_pid=9 next_pid=25 ");
    w.event(25,1015,"sys_exit: NR 29 = 0");
    w.event(25,1016,"es_ran: result=0");
    w.event(25,1017,"es_get:");
    w.event(25,1017.1,"rknpu_submit_ioctl <-ioctl");
    w.event(25,1017.2,"sched_switch: prev_pid=25 prev_state=D next_pid=9 ");
    w.event(9,1018.2,"sched_wakeup: pid=25 target_cpu=003");
    w.event(9,1018.5,"sched_switch: prev_pid=9 next_pid=25 ");
    w.event(25,1019,"es_got: result=0");
    w.event(25,1020,"sched_switch: prev_pid=25 prev_state=R next_pid=9 ");
    w.event(9,1022,"sched_switch: prev_pid=9 next_pid=25 ");
    w.event(25,1024,"es_release:");
    w.event(9,1025,"es_end: result=0");
    assert(!w.sum.count);
    w.event(25,1025,"es_end: result=0");
    w.event(99,1026,"rga2_dma_flush_range <-rga2_try_set_reg");
    w.event(0,1028,"rga2_irq <-irq");
    assert(w.sum.count==1 && w.sum.wait==8 && w.sum.run==14 && w.sum.get==2);
    assert(w.sum.post==5 && w.sum.cpu==3 && w.sum.infer==24 && w.sum.detect==25);
    assert(w.sum.jobs==1 && w.sum.busy==2);
    report=w.report(1000,1);
    edge::View view{report};
    assert(view["rga"].value()==0.2 && view["detect_max_ms"].value()==25);
    assert(view["wait_ms"].value()==8 && view["wait_calls"].value()==1);
    assert(view["run_wait_ms"].value()==7 && view["get_wait_ms"].value()==1);
    w.event(25,1100,"es_prep:");
    w.event(25,1101,"es_infer:");
    w.event(25,1102,"es_run:");
    w.event(25,1103,"es_ran: result=-1");
    assert(w.phase==edge::Window::idle && !w.sum.count);
    w.event(25,1200,"es_prep:");
    w.event(25,1201,"es_infer:");
    w.event(25,1202,"es_run:");
    w.event(25,1205,"es_ran: result=0");
    w.event(25,1206,"es_get:");
    w.event(25,1207,"es_got: result=0");
    w.event(25,1208,"es_release:");
    w.event(25,1209,"es_end: result=0");
    assert(w.sum.count==1 && w.report(1000,1).find("\"wait_ms\":null")!=std::string::npos);
    // Missing wakeup: retain a successful call but exclude the unknown wait.
    w.event(25,1300,"es_prep:");
    w.event(25,1301,"es_infer:");
    w.event(25,1302,"es_run:");
    w.event(25,1303,"rknpu_submit_ioctl <-ioctl");
    w.event(25,1304,"sched_switch: prev_pid=25 prev_state=D next_pid=9 ");
    w.event(9,1314,"sched_switch: prev_pid=9 next_pid=25 ");
    w.event(25,1315,"sys_exit: NR 29 = 0");
    w.event(25,1316,"es_ran: result=0");
    w.event(25,1317,"es_get:");
    w.event(25,1319,"es_got: result=0");
    w.event(25,1320,"es_release:");
    w.event(25,1321,"es_end: result=0");
    assert(w.sum.count==1 && w.sum.waited==0);
    assert(w.report(1000,1).find("\"wait_ms\":null")!=std::string::npos);
    w.read("CPU:1 [LOST 10 EVENTS]");
    assert(w.report(1000,0).find("\"rga\":null")!=std::string::npos);
}
