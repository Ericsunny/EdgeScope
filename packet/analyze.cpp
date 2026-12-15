#include "model.hpp"
#include <fstream>

using namespace edge;
using namespace edge::packet;

int main(int argc,char** argv) try {
    if (argc!=2) throw std::invalid_argument("usage: edgescope-packets FILE.ndjson");
    std::ifstream f(argv[1]);
    if (!f) throw std::runtime_error("cannot open summary");
    unsigned count=0,bytes=0;
    Analyzer analyzer;
    bool started=false,done=false;
    char buf[2048];
    bool complete=false;
    while (f.getline(buf,sizeof buf)) {
        const string line(buf);
        View v{line};
        if (done || f.gcount()!=std::streamsize(line.size()+1) ||
            (bytes+=line.size()+1)>maxBytes+4096) throw std::invalid_argument("unexpected record");
        if (!started) {
            if (line!=R"({"schema":"edgescope-packets/1","side":"player","clock":"relative_us"})")
                throw std::invalid_argument("unknown stream");
            started=true;continue;
        }
        if (v["end"].present()) {
            if (integer(v["count"],0,maxRecords)!=count) throw std::invalid_argument("missing records");
            const string reason=v["end"].text();
            if (reason!="time" && reason!="bytes" && reason!="records" && reason!="cancel" &&
                reason!="disconnect" && reason!="closed" && reason!="changed" && reason!="error")
                throw std::invalid_argument("unknown end reason");
            const auto missing=integer(v["incomplete"],0,maxRecords);
            auto dropped=v["drops"].present()?to_string(integer(v["drops"],0,UINT32_MAX)):"null";
            Object o;
            o.add("schema",quote("edgescope-packet-report/1"));
            o.add("reason",quote(reason));o.add("records",to_string(count));
            o.add("incomplete",to_string(missing));o.add("drops",dropped);
            o.add("events",analyzer.report());
            complete=reason!="error" && reason!="changed";
            o.add("quality",quote(!complete || missing || (dropped!="0" && dropped!="null")?
                "incomplete":!count?"empty":dropped=="null"?"unknown":"no_reported_drops"));
            std::cout<<o.str()<<'\n';
            done=true;continue;
        }
        if (++count>maxRecords) throw std::invalid_argument("record cap");
        auto r=parse(line);
        Object o;
        o.add("index",to_string(count));o.add("us",to_string(r.us));
        o.add("dir",to_string(r.dir));o.add("event",analyzer.consume(r));
        std::cout<<o.str()<<'\n';
    }
    if (!f.eof() || !done || !std::cout) throw std::runtime_error("incomplete input or output");
    return complete?0:1;
} catch (const std::exception& e) {
    std::cerr<<"edgescope-packets: "<<e.what()<<'\n';return 2;
}
