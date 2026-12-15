#pragma once
#include "files.hpp"
#include <cstdlib>

namespace edge {
// Keep the in-flight call across report boundaries. Emit means over complete,
// successful calls only. Device-wide jobs are a separate population.
struct Window {
    int worker;
    double setup_ms=0;
    Reading setup_cpu_ms,helper_cpu_pct;
    unsigned guards=0,overlaps=0;
    bool scheduler=false, driver=false, rga=false;
    explicit Window(int tid): worker(tid) {}
    struct Totals {
        unsigned count=0, jobs=0, waited=0;
        double run=0, get=0, post=0, cpu=0, infer=0, detect=0, wait=0, busy=0;
        double runWait=0, getWait=0, maxDetect=0;
        bool loss=false;
    } sum;
    enum Phase {idle, prep, infer, running, ran, getting, post, release} phase=idle;
    double first=0, begin=0, start=0, last=0, run=0, get=0, wall=0;
    double away=-1, sleep=-1, blocked=0, wait=0, runWait=0, job=-1;
    bool submit=false,submitted=false,paired=true;

    void lost() {
        phase=idle;
        job=-1;
        sum.loss=true;
    }

    void event(int tid,double t,const string& s) {
        auto has=[&](const string& word){return s.find(word)!=string::npos;};
        if (has("rga2_dma_flush_range <-rga2_try_set_reg")) {job=t;return;}
        if (has("rga2_irq <")) {
            if (job>=0 && t>=job && t-job<1000) {sum.jobs++;sum.busy+=t-job;}
            job=-1;
            return;
        }
        const auto id=std::to_string(worker);
        if (has("sched_switch:")) {
            if (has("prev_pid="+id+" ")) {
                if (phase==post) away=t;
                if (submit && (has("prev_state=S")||has("prev_state=D"))) sleep=t;
            }
            if (has("next_pid="+id+" ")) {
                if (away>=0 && t>=away && phase==post) blocked+=t-away;
                if (sleep>=0) paired=false;
                away=sleep=-1;
            }
            return;
        }
        if (has("sched_wakeup:")) {
            if (!has("pid="+id+" ")) return;
            if (submit && sleep>=0) {
                if (t<sleep) paired=false;
                else {
                    wait+=t-sleep;
                    if (phase==running) runWait+=t-sleep;
                }
            }
            sleep=-1;
            return;
        }
        if (tid!=worker) return;
        if (has("rknpu_submit_ioctl <")) {
            submit=phase==running||phase==getting;
            submitted|=submit;
            return;
        }
        if (has("sys_exit:") || has("sys_ioctl ->") || has("sys_exit_ioctl:")) {
            if (sleep>=0) paired=false;
            sleep=-1;submit=false;return;
        }
        // RK3568 can report more than one DMA flush per job. Only the
        // submit-side flush starts a job. Other kernel events cannot end a
        // userspace call, including when the worker itself issued them.
        if (s.compare(0,3,"es_")!=0 && !has(":es_")) return;
        const bool ok=has("result=0 ") || s.substr(s.size()>8?s.size()-8:0)=="result=0";
        if (has("es_prep:")) {
            phase=prep;first=t;blocked=runWait=wait=0;submit=submitted=false;sleep=away=-1;
            paired=true;
        } else if (t<last || t-first>2000) phase=idle;
        else if (phase==prep && has("es_infer:")) {phase=infer;begin=t;}
        else if (phase==infer && has("es_run:")) {phase=running;start=t;}
        else if (phase==running && has("es_ran:") && ok) {
            if (sleep>=0) paired=false;
            phase=ran;run=t-start;submit=false;sleep=-1;
        } else if (phase==ran && has("es_get:")) {phase=getting;start=t;}
        else if (phase==getting && has("es_got:") && ok) {
            if (sleep>=0) paired=false;
            phase=post;get=t-start;start=t;submit=false;sleep=-1;
        } else if (phase==post && has("es_release:")) {phase=release;wall=t-start;}
        else if (phase==release && has("es_end:") && ok && blocked<=wall) {
            ++sum.count;
            sum.run+=run;sum.get+=get;sum.post+=wall;sum.cpu+=wall-blocked;
            sum.infer+=t-begin;sum.detect+=t-first;
            sum.maxDetect=std::max(sum.maxDetect,t-first);
            if (scheduler && driver && submitted && paired && runWait<=run && wait-runWait<=get) {
                sum.wait+=wait;
                sum.runWait+=runWait;
                sum.getWait+=wait-runWait;
                ++sum.waited;
            }
            phase=idle;
        } else phase=idle;
        last=t;
    }

    void read(const string& line) {
        if (line.find("LOST ")!=string::npos) {lost();return;}
        auto cpu=line.find('['), close=line.find(']',cpu);
        auto colon=line.find(": ",close);
        if (cpu==string::npos || colon==string::npos) return;
        auto dash=line.rfind('-',cpu), space=line.rfind(' ',colon);
        if (dash==string::npos || space==string::npos) return;
        char *end=nullptr;
        double seconds=std::strtod(line.c_str()+space+1,&end);
        if (end!=line.c_str()+colon || seconds<0 || !std::isfinite(seconds)) return;
        event(std::atoi(line.c_str()+dash+1),seconds*1000,line.substr(colon+2));
    }

    string report(double elapsed,unsigned left) {
        Object o;
        o.add("schema",quote("edgescope-timing/1"));
        o.add("left",std::to_string(left));
        o.add("setup_ms",number(setup_ms));
        o.add("elapsed_ms",number(elapsed));
        o.add("setup_cpu_ms",number(setup_cpu_ms));
        o.add("helper_cpu_pct",number(helper_cpu_pct));
        o.add("guard_checks",std::to_string(guards));
        o.add("child_checks",std::to_string(overlaps));
        o.add("loss",sum.loss?"true":"false");
        o.add("calls",std::to_string(sum.loss?0:sum.count));
        auto mean=[&](const char* key,double value,bool exposed=true){
            o.add(key,exposed && sum.count && !sum.loss?number(value/sum.count):"null");
        };
        mean("detect_ms",sum.detect);mean("infer_ms",sum.infer);
        mean("run_ms",sum.run);mean("get_ms",sum.get);mean("post_ms",sum.post);
        mean("other_ms",std::max(0.,sum.infer-sum.run-sum.get-sum.post));
        mean("post_cpu_ms",sum.cpu,scheduler);
        o.add("detect_max_ms",sum.count && !sum.loss?number(sum.maxDetect):"null");
        o.add("wait_calls",scheduler && driver && !sum.loss?std::to_string(sum.waited):"null");
        auto waited=[&](const char* key,double value){
            o.add(key,sum.waited && !sum.loss?number(value/sum.waited):"null");
        };
        waited("wait_ms",sum.wait);
        waited("run_wait_ms",sum.runWait);
        waited("get_wait_ms",sum.getWait);
        o.add("rga",rga&&!sum.loss&&elapsed>0&&sum.busy<=elapsed?number(100*sum.busy/elapsed):"null");
        o.add("jobs",rga&&!sum.loss?std::to_string(sum.jobs):"null");
        sum={};
        return o.str();
    }
};
} // namespace edge
