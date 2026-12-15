// Compile against an instrumented *temporary copy* of the v2 hub.
// Only monotonic stamps and integers are copied under the hub's locks.
static void timeline_enter(unsigned);
static void timeline_take(int,unsigned,unsigned long long,unsigned,unsigned long,unsigned long);
static void timeline_sent(unsigned,unsigned,unsigned);
#include "tools/rtsp_hub.c"

enum { FRAMES=210 };
static FILE *out;
static unsigned long long source[FRAMES], entered[FRAMES];
static _Thread_local unsigned long long offset,lo,taken,ring,evict,skip;
static _Thread_local unsigned conn,frame,advertised;
static _Thread_local unsigned lengths[1024],packets,channel,wire;
static _Thread_local unsigned long long next;
static _Thread_local int active;
static unsigned long long stamp(void){
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t))abort();
    return (unsigned long long)t.tv_sec*1000000000+t.tv_nsec;
}
static void timeline_enter(unsigned i){entered[i]=stamp();}
static void timeline_take(int slot,unsigned i,unsigned long long tag,unsigned id,
                          unsigned long dropped,unsigned long skipped){
    taken=stamp();lo=offset;conn=slot;frame=i;ring=tag;advertised=id;evict=dropped;skip=skipped;
    active=1;packets=0;next=lo;
}
// Server threads have private counters starting at the first RTSP reply.
// The reader runs on a different thread. Count writes, including short writes.
ssize_t __real_send(int,const void *,size_t,int);
ssize_t __wrap_send(int fd,const void *buf,size_t n,int flags){
    ssize_t w=__real_send(fd,buf,n,flags);
    if(w>0){
        if(active&&offset==next){
            const unsigned char *b=buf;
            if(n<16||b[0]!=0x24||n!=4u+256u*b[2]+b[3]||packets>=1024)abort();
            unsigned id=(unsigned)b[12]<<24|b[13]<<16|b[14]<<8|b[15];
            if(packets&&(channel!=b[1]||wire!=id))abort();
            channel=b[1];wire=id;
            lengths[packets++]=n;
            next+=n;
        }
        offset+=(size_t)w;
    }
    return w;
}
static void timeline_sent(unsigned ts,unsigned seq,unsigned end){
    unsigned long long done=stamp();
    active=0;
    if(next!=offset||packets!=(unsigned short)(end-seq))abort();
    flockfile(out);
    fprintf(out,"{\"kind\":\"send\",\"connection\":%u,\"source\":%u,\"pts_ns\":%llu,"
      "\"ring\":%llu,\"channel\":%u,\"wire_ssrc\":%u,\"advertised\":%u,\"evict\":%llu,\"skip\":%llu,\"rtp90\":%u,"
      "\"first\":%u,\"count\":%u,\"lo\":%llu,\"hi\":%llu,\"source_ns\":%llu,"
      "\"enter_ns\":%llu,\"take_ns\":%llu,\"send_ns\":%llu,\"lengths\":[",conn,frame,
      ((unsigned long long)frame*1000000000+29)/30,ring,channel,wire,advertised,evict,skip,ts,seq,
      (unsigned short)(end-seq),lo,offset,source[frame],entered[frame],taken,done);
    for(unsigned i=0;i<packets;++i)fprintf(out,"%s%u",i?",":"",lengths[i]);
    fputs("]}\n",out);
    funlockfile(out);
}
static void check(int ok){if(!ok){perror("timeline fixture");exit(2);}}
extern int start_viewer(FILE *,int,int);
extern int finish_viewers(void);
static void pace(unsigned long long ns){
    struct timespec t={ns/1000000000,ns%1000000000};
    int rc;
    do rc=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&t,NULL);while(rc==EINTR);
    check(rc==0);
}
int main(int argc,char **argv){
    check(argc==4&&(!strcmp(argv[1],"alone")||!strcmp(argv[1],"dual")));
    int clients=!strcmp(argv[1],"alone")?1:2;
    FILE *in=fopen(argv[2],"rb");
    check(in&&!fseek(in,0,SEEK_END));
    long n=ftell(in);
    check(n>0&&n<=1048576);
    rewind(in);
    unsigned char *data=malloc(n);
    check(data&&fread(data,1,n,in)==(size_t)n);
    fclose(in);
    out=fopen(argv[3],"wex");
    check(out!=NULL);
    check(!setenv("RTSP_BIND_IPV4","127.0.0.1",1)&&!unsetenv("RTSP_PUBLISH_IPV4"));
    rtsp_hub_set_deadline(4);
    rtsp_hub_set_max_clients(2);
    rtsp_hub_set_ring_mb(2);
    check(!pkb_start(30)&&!rtsp_start(0));
    // Both viewers use channel 2, sequence 0 and the same source clock.
    // No reconnect is allowed. Validate slot ownership by peer port.
    for(int i=0;i<clients;++i){
        int port=start_viewer(out,g_rtsp_port,i);
        struct sockaddr_in peer;
        socklen_t size=sizeof peer;
        pthread_mutex_lock(&g_rtsp_lock);
        check(g_cli[i].playing&&!getpeername(g_cli[i].fd,(void *)&peer,&size)&&
              port==ntohs(peer.sin_port));
        pthread_mutex_unlock(&g_rtsp_lock);
    }
    unsigned long long start=stamp()+50000000;
    fprintf(out,"{\"kind\":\"session\",\"instance\":\"vm-%d-%llu\",\"epoch\":1,\"clock\":\"monotonic\","
      "\"clients\":%d,\"frames\":%d,\"start_ns\":%llu,\"pause_at\":60,\"release_s\":4}\n",
      getpid(),start,clients,FRAMES,start);
    for(unsigned i=0;i<FRAMES;++i){
        pace(start+(unsigned long long)i*1000000000/30);
        source[i]=stamp();
        pkb_push(data,n,i,1,((unsigned long long)i*1000000000+29)/30);
    }
    pace(start+7350000000ull);
    rtsp_stop();pkb_stop();
    check(!finish_viewers());
    free(data);
    check(!ferror(out)&&!fclose(out));
    return 0;
}
