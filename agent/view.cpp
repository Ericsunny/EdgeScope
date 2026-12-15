#include "view.hpp"

namespace edge {
Lines Panel::lines(View s) {
    auto l=s["linux"],m=l["memory"],chip=s["rockchip"],c=s["camera"],f=c["frame"];
    Lines out{"EdgeScope   "+s["host"]["kernel"].text()+"   #"+s["seq"].text()+"   "+s["mono_ms"].text()+" ms",
        "CPU "+fmt(l["cpu_pct"].value())+"%   "+(zh?"可用内存 ":"Available ")+
        fmt(m["MemAvailable_kib"].value()/1024,1)+" MiB   CMA "+m["CmaFree_kib"].text()+"/"+
        m["CmaTotal_kib"].text()+" KiB"};
    for (auto n:chip["npu"].items(1))
        out.push_back("NPU "+n["pct"].text()+"%   RGA "+chip["rga_pct"].text()+"%");
    for (auto zone:l["thermal"].items(3))
        out.push_back(zone["name"].text()+" "+zone["celsius"].text()+" C");
    for (auto path:chip["isp"].items(4))
        out.push_back(path["name"].text()+"  "+path["fps"].text()+" fps   #"+path["frames"].text()+
            "   loss "+path["loss"].text());
    if (c.present()) {
        auto rate=camera.rates(c);
        if (!f.present()) out.push_back(zh?"相机状态不可用":"Camera unavailable");
        else {
            auto a=f["result_age"];
            auto valid=f["valid_ns"].value(),now=c["now_ns"].value();
            bool fresh=f["health"].value()==1 && valid>0 && valid<=f["sent_ns"].value() &&
                valid<=now && now-valid<=2e9 && a["accept_ns"].text()==f["valid_ns"].text();
            out.push_back((zh?"相机   ":"Camera   ")+rate+"   "+(zh?"结果年龄 ":"Age ")+
                (fresh?fmt(a["src_to_accept_ns"].value()/1e6):"-")+" ms");
            out.push_back(string(zh?"丢帧 ":"Gaps ")+f["gaps"].text()+(zh?"   超龄 ":"   Stale ")+
                f["stale"].text()+(zh?"   预录 ":"   Pre-roll ")+f["preroll_ready"].text()+
                "   RTSP "+f["clients"].text()+(zh?"   事件 ":"   Event ")+f["event"].text());
            if (fresh) out.push_back("   src -> ready "+fmt(a["src_to_ready_ns"].value()/1e6)+
                " ms   ready -> accept "+fmt(a["ready_to_accept_ns"].value()/1e6)+" ms");
            auto diag=c["diagnostics"];
            for (auto peer:diag["clients"].items(10)) {
                out.push_back("   RTSP "+peer["mode"].text()+" fd "+peer["fd"].text()+
                    "  Send-Q "+peer["send_bytes"].text()+" B");
                if (peer["mode"].text()=="PLAY") {
                    auto depth=peer["outside"].text()=="true"?(zh?"环外":"outside"):
                        peer["frames"].text()+" fr  lag "+peer["lag_ms"].text()+" ms";
                    out.push_back("     "+depth+"  skip "+peer["skip"].text()+"  evict "+peer["evict"].text());
                }
            }
            auto k=diag["writer"]["observer"];
            if (k.present()) {
                out.push_back("   writer "+string(k["saved"].text()=="true"?"saved":"live")+
                    "  reclaim "+k["count"].text()+" / "+k["pages"].text()+" pages  "+k["reclaim_ms"].text()+" ms");
                out.push_back("     requested "+k["requested_ms"].text()+" ms  positive "+k["positive"].text()+
                    "/"+k["decisions"].text()+"  unpaired "+k["unpaired"].text());
                out.push_back("     first reclaim / positive age "+k["first_reclaim_age_ms"].text()+
                    " / "+k["first_positive_age_ms"].text()+" ms");
            }
            out.push_back(string(zh?"队列 ":"Queue ")+f["queue_bytes"].text()+" B   "+
                (zh?"剩余 ":"Free ")+f["free_mb"].text()+" MiB   "+(zh?"归还失败 ":"Return errors ")+
                f["return_failures"].text());
        }
    } else camera.points.clear();
    auto tcp=s["tcp"];
    if (tcp.present()) {
        out.push_back("TCP  "+tcp["status"].text());
        for (auto r:tcp["items"].items()) {
            auto index=r["client_index"];
            out.push_back("   #"+r["id"].text()+" "+r["family"].text()+
                (index.present()?" RTSP["+index.text()+"]":"")+" "+r["source"].text()+
                " "+r["state"].text()+"  Send-Q "+r["send_bytes"].text()+" B");
            if (r["source"].text()=="proc+inet_diag") {
                out.push_back("     RTT "+r["rtt_ms"].text()+" ms  cwnd "+r["cwnd_segments"].text()+
                    " seg  notsent "+r["notsent_bytes"].text()+" B");
                out.push_back("     retrans "+r["retrans_total"].text()+" (delta "+r["retrans_delta"].text()+
                    ", "+r["retrans_s"].text()+"/s)  rwnd-limited +"+r["rwnd_delta_us"].text()+" us");
            }
        }
    }
    auto o=s["observer"];
    if (o.present()) {
        auto wall=o["wall_us"];
        out.push_back(string(zh?"采集器 ":"Collector ")+o["pid"].text()+"   CPU "+fmt(o["cpu_pct"].value(),3)+
            "%   RSS "+fmt(o["rss_kib"].value()/1024,1)+" MiB   "+(zh?"超期 ":"Overruns ")+o["overruns"].text());
        if (s["detail_left"].value()>0) out.push_back("   Linux/SoC/Cam us "+wall["linux"].text()+"/"+
            wall["chip"].text()+"/"+wall["camera"].text()+"   "+o["previous_bytes"].text()+" B");
    }
    if (s["shed"].text()=="true") out.push_back(zh?"已因业务异常回落":"Health guard stopped detail");
    if (s["detail_left"].value()>0)
        out.push_back((zh?"详细 ":"Detail ")+s["modules"].text()+"   "+s["detail_left"].text()+" s");
    auto target=l["target"];
    if (target["status"].text()=="ok") {
        out.push_back(zh?"PID     CPU%   RSS MiB   线程   FD    进程":"PID     CPU%   RSS MiB    THR   FD    Process");
        for(auto item:target["items"].items()) {
            auto p=item["process"];
            char row[200];
            std::snprintf(row,sizeof row,"%-7s %5s %9s %5s %5s    %s",p["pid"].text().c_str(),
                fmt(p["cpu_pct"].value(),1).c_str(),fmt(p["rss_kib"].value()/1024,1).c_str(),
                p["thread_count"].text().c_str(),p["fd"]["count"].text().c_str(),p["name"].text().c_str());
            out.emplace_back(row);
            for (auto t:item["threads"].items())
                out.push_back("   TID "+t["tid"].text()+" "+t["name"].text()+"  CPU "+t["cpu_pct"].text()+
                    "%   "+(zh?"等待 ":"Wait ")+t["runnable_wait_ms_s"].text()+" ms/s   CS/s "+
                    t["switches"]["voluntary_s"].text()+"/"+t["switches"]["involuntary_s"].text());
            auto types=p["fd"]["types"];
            if (types.present()) out.push_back("   DMA-BUF "+types["dma"]["objects"].text()+"  "+
                types["dma"]["bytes"].text()+" B   sockets "+types["socket"].text()+"   pipes "+types["pipe"].text());
            if (p["io"].present()) out.push_back("   R/W B/s "+p["io"]["read_Bps"].text()+"/"+p["io"]["write_Bps"].text());
            if (p["rollup"].present()) out.push_back("   PSS "+p["rollup"]["pss_kib"].text()+" KiB");
        }
    } else if (target["status"].text()!="disabled")
        out.push_back(zh?"目标不可用":"Target unavailable");
    return out;
}

void Screen::draw(Lines rows) {
    if (!live) {
        for (const auto& row:rows) std::cout<<row<<'\n';
        std::cout<<'\n'<<std::flush;
        return;
    }
    winsize w{};
    ioctl(STDOUT_FILENO,TIOCGWINSZ,&w);
    if (width<0) std::cout<<"\033[?1049h\033[?25l";
    if (width!=w.ws_col || height!=w.ws_row) {
        width=w.ws_col; height=w.ws_row;
        previous.clear();
        std::cout<<"\033[2J";
    }
    if (height && rows.size()>size_t(height)) rows.resize(height);
    for (size_t i=0;i<std::max(previous.size(),rows.size());++i) {
        string row=i<rows.size()?rows[i]:"";
        // All telemetry is printable ASCII. Built-in Chinese labels are UTF-8.
        size_t j=0;
        int cells=0;
        while (j<row.size()) {
            bool wide=static_cast<unsigned char>(row[j])>=128;
            cells+=wide?2:1;
            if (width && cells>=width) break;
            j+=wide?3:1;
        }
        row.resize(std::min(j,row.size()));
        if (i<rows.size()) rows[i]=row;
        if (i<previous.size() && row==previous[i]) continue;
        std::cout<<"\033["<<i+1<<";1H"<<row<<"\033[K";
    }
    previous=std::move(rows);
    std::cout<<std::flush;
}
} // namespace edge
