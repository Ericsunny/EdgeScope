#include "../../timeline/record.hpp"
#include "active.hpp"
#include <arpa/inet.h>
#include <atomic>
#include <thread>
#include <chrono>
#include <memory>
extern "C" {
#include <libavcodec/avcodec.h>
}
using namespace edge::timeline;
namespace {
std::unique_ptr<edge::ActiveLease> lease;
std::vector<std::thread> readers;
Bytes replies[2];
std::atomic<bool> failed{false};
uint64_t stamp(){
    timespec t{};
    if(clock_gettime(CLOCK_MONOTONIC,&t))throw std::runtime_error("clock");
    return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
}
struct Decoder {
    AVCodecContext *ctx=avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_H264));
    AVFrame *frame=av_frame_alloc();
    AVPacket *pkt=av_packet_alloc();
    ~Decoder(){av_packet_free(&pkt);av_frame_free(&frame);avcodec_free_context(&ctx);}
    uint64_t decode(const Unit &u){
        if(!u.complete||av_new_packet(pkt,int(u.annex.size()))<0)throw std::runtime_error("invalid AU");
        std::copy(u.annex.begin(),u.annex.end(),pkt->data);
        pkt->pts=u.timestamp;
        int rc=avcodec_send_packet(ctx,pkt);
        av_packet_unref(pkt);
        if(rc<0||avcodec_receive_frame(ctx,frame)<0||frame->pts!=int64_t(u.timestamp)||
           frame->decode_error_flags||(frame->flags&AV_FRAME_FLAG_CORRUPT)||
           frame->width!=1280||frame->height!=720)throw std::runtime_error("unexpected decoded frame");
        auto done=stamp();
        av_frame_unref(frame);
        return done;
    }
};
void viewer(FILE *out,int id,int fd,unsigned handshake){
    try{
        Decoder d;
        if(!d.ctx||!d.frame||!d.pkt)throw std::runtime_error("allocation");
        d.ctx->thread_count=1;
        if(avcodec_open2(d.ctx,d.ctx->codec,nullptr)<0)throw std::runtime_error("H.264");
        uint64_t received=0;
        unsigned frames=0;
        std::optional<uint32_t> announced;
        Stream stream(0,[&](const Unit &u){
            if(!announced||!*announced||u.ssrc!=*announced)
                throw std::runtime_error("RTP source disagrees with SETUP");
            auto decoded=d.decode(u);
            auto line=record(u,id,received,decoded);
            if(fputs(line.c_str(),out)<0)throw std::runtime_error("log");
            ++frames;
        });
        stream.feed(0,replies[id].data(),handshake);
        announced=stream.advertisedSource();
        if(stream.legacyDecimal())throw std::runtime_error("non-standard SSRC encoding");
        bool paused=false;
        uint8_t buf[32768];
        for(;;){
            auto n=recv(fd,buf,sizeof buf,0);
            if(n<0&&errno==EINTR)continue;
            if(n<0)throw std::runtime_error("read timeout");
            if(!n)break;
            received=stamp();
            stream.feed(stream.bytes(),buf,n);
            if(id==1&&!paused&&frames>=60){
                paused=true;
                auto begin=stamp();
                std::this_thread::sleep_for(std::chrono::seconds(2));
                fprintf(out,"{\"kind\":\"pause\",\"connection\":1,\"begin_ns\":%llu,\"end_ns\":%llu}\n",
                    (unsigned long long)begin,(unsigned long long)stamp());
            }
        }
        if(!stream.finish()||!frames||stream.bytes()<=handshake)throw std::runtime_error("early EOF");
    }catch(const std::exception &e){
        fprintf(stderr,"viewer %d: %s\n",id,e.what());
        failed=true;
    }
    close(fd);
}
}
extern "C" int start_viewer(FILE *out,int port,int id){
    if(!id)lease=std::make_unique<edge::ActiveLease>();
    int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0),bytes=id?16384:524288;
    sockaddr_in a{};
    a.sin_family=AF_INET;a.sin_port=htons(port);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    timeval tv{5,0};
    if(fd<0||setsockopt(fd,SOL_SOCKET,SO_RCVBUF,&bytes,sizeof bytes)||
       setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv)||connect(fd,(sockaddr *)&a,sizeof a))return -1;
    unsigned total=0;
    for(const char *request:{"SETUP /live/trackID=0 RTSP/1.0\r\nCSeq: 1\r\nTransport: RTP/AVP/TCP;unicast;interleaved=2-3\r\n\r\n",
                             "PLAY /live RTSP/1.0\r\nCSeq: 2\r\n\r\n"}){
        if(send(fd,request,strlen(request),MSG_NOSIGNAL)!=ssize_t(strlen(request)))return -1;
        char header[2048]={};
        unsigned len=0;
        while(len<sizeof header-1&&!strstr(header,"\r\n\r\n")){
            if(recv(fd,header+len,1,0)!=1)return -1;
            ++len;
        }
        if(!strstr(header,"200 OK")||!strstr(header,"\r\n\r\n"))return -1;
        total+=len;
        // Stash replies for the stream parser, including their actual lengths.
        replies[id].insert(replies[id].end(),header,header+len);
    }
    socklen_t sz=sizeof a;
    if(getsockname(fd,(sockaddr *)&a,&sz))return -1;
    readers.emplace_back(viewer,out,id,fd,total);
    return ntohs(a.sin_port);
}
extern "C" int finish_viewers(){
    for(auto &r:readers)r.join();
    return failed?1:0;
}
