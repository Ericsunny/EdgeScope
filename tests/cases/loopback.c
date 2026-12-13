// Optional integration fixture with a local checkout of the PR26 preview hub.
// Use a disposable VM. No capture device or external endpoint is accepted.
#include "tools/rtsp_hub.c"
#include <spawn.h>
#include <sys/wait.h>

extern void print_snapshot(FILE *);

// Only the normal sender uses interleaved channel 0. Its thread writes these
// counters. The controller reads them only after rtsp_stop joins all clients.
static unsigned markers, bad_step;
static uint32_t last_tick, first_tick;
ssize_t __real_send(int, const void *, size_t, int);
ssize_t __wrap_send(int fd, const void *buf, size_t n, int flags)
{
    const unsigned char *bytes=buf;
    ssize_t written=__real_send(fd,buf,n,flags);
    if (written>=16 && bytes[0]=='$' && !bytes[1] && bytes[4]==128 && bytes[5]==224) {
        uint32_t t;
        memcpy(&t,bytes+8,4);
        t=ntohl(t);
        if (!markers) first_tick=t;
        else if ((uint32_t)(t-last_tick)!=3000) ++bad_step;
        ++markers;
        last_tick=t;
    }
    return written;
}

static void check(int ok, const char *why)
{
    if (!ok) {
        fprintf(stderr,"loopback fixture failed: %s\n",why);
        exit(2);
    }
}
static uint64_t stamp(void)
{
    struct timespec t;
    check(!clock_gettime(CLOCK_MONOTONIC,&t),"clock");
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
static void exchange(int fd, const char *request)
{
    size_t bytes=strlen(request);
    check(send(fd,request,bytes,MSG_NOSIGNAL)==(ssize_t)bytes,"request");
    char reply[2048]={0};
    for (size_t i=0; i<sizeof(reply)-1; ++i) {
        check(recv(fd,reply+i,1,0)==1,"handshake");
        if (strstr(reply,"\r\n\r\n")) {
            check(strstr(reply,"200 OK")!=NULL,"response");
            return;
        }
    }
    check(0,"oversized response");
}
static int stall(int *server)
{
    int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0), bytes=4096;
    struct timeval timeout={.tv_sec=3};
    struct sockaddr_in dest={.sin_family=AF_INET,.sin_port=htons(g_rtsp_port),
                            .sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    check(fd>=0 && !setsockopt(fd,SOL_SOCKET,SO_RCVBUF,&bytes,sizeof bytes) &&
          !setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout) &&
          !connect(fd,(struct sockaddr *)&dest,sizeof dest),"connect");
    exchange(fd,"SETUP /live/trackID=0 RTSP/1.0\r\nCSeq: 1\r\n"
             "Transport: RTP/AVP/TCP;unicast;interleaved=2-3\r\n\r\n");
    exchange(fd,"PLAY /live RTSP/1.0\r\nCSeq: 2\r\n\r\n");
    // It is still the only client. Keep its server FD separate from the decoder.
    pthread_mutex_lock(&g_rtsp_lock);
    for (int i=0;i<RTSP_CLI_MAX;i++)
        if (g_cli[i].used && !g_cli[i].th_done) *server=g_cli[i].fd;
    pthread_mutex_unlock(&g_rtsp_lock);
    check(*server>=0,"identify stalled reader");
    return fd;
}
int main(int argc,char **argv)
{
    check(argc==5 && (!strcmp(argv[1],"alone")||!strcmp(argv[1],"stalled")),
          "expected alone|stalled IDR.h264 OUT.md5 OUT.ndjson");
    FILE *result=fopen(argv[4],"wex");
    check(result!=NULL,"exclusive output");
    FILE *f=fopen(argv[2],"rb");
    check(f && !fseek(f,0,SEEK_END),"input");
    long n=ftell(f);
    check(n>=16384 && n<=1048576,"input size");
    rewind(f);
    unsigned char *data=malloc(n);
    check(data && fread(data,1,n,f)==(size_t)n,"read");
    fclose(f);
    check(!setenv("RTSP_BIND_IPV4","127.0.0.1",1) && !unsetenv("RTSP_PUBLISH_IPV4"),"bind");
    rtsp_hub_set_deadline(1);
    rtsp_hub_set_max_clients(2);
    rtsp_hub_set_ring_mb(2);
    check(!pkb_start(30) && !rtsp_start(0),"start");
    int server=-1;
    int slow=!strcmp(argv[1],"stalled")?stall(&server):-1;
    char addr[80];
    snprintf(addr,sizeof addr,"rtsp://127.0.0.1:%d/live",g_rtsp_port);
    char *args[]={"ffmpeg","-nostdin","-n","-v","error","-xerror","-rtsp_transport","tcp",
        "-analyzeduration","0","-probesize","32768","-threads","1","-i",addr,
        "-frames:v","91","-filter_threads","1","-vf","scale=16:16","-vsync","0",
        "-enc_time_base","1:90000","-f","framemd5",argv[3],NULL,NULL};
    if (getenv("EDGESCOPE_FFMPEG_TRACE")) {
        args[4]="verbose";
        args[sizeof(args)/sizeof(*args)-2]="-debug_ts";
    }
    pid_t pid;
    check(!posix_spawnp(&pid,args[0],NULL,NULL,args,environ),"decoder");
    const uint64_t start=stamp();
    int status=0,done=0;
    for (unsigned i=0;i<150;i++) {
        uint64_t t=start+(uint64_t)i*1000000000/30;
        struct timespec wake={t/1000000000,t%1000000000};
        int rc;
        do rc=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&wake,NULL); while(rc==EINTR);
        check(!rc,"pace");
        uint64_t before=stamp();
        pkb_push(data,n,i,1,((uint64_t)i*1000000000+29)/30);
        uint64_t after=stamp();
        pthread_mutex_lock(&g_pkb_lock);
        unsigned long ring=g_pkb_bytes;
        pthread_mutex_unlock(&g_pkb_lock);
        fprintf(result,"{\"seq\":%u,\"slow\":%d,\"start_ns\":\"%llu\",\"push_ns\":%llu,\"ring\":%lu,"
               "\"diagnostics\":",i,server,(unsigned long long)before,(unsigned long long)(after-before),ring);
        if (i%3==0) {
            struct progress_sample sample={0};
            rtsp_sample(&sample,stamp());
            print_snapshot(result);
        } else fputs("null",result);
        fputs("}\n",result);
        if (!done && waitpid(pid,&status,WNOHANG)==pid) done=1;
    }
    if (!done) { kill(pid,SIGTERM); waitpid(pid,&status,0); }
    rtsp_stop();
    pkb_stop();
    if (slow>=0) close(slow);
    free(data);
    check(done && WIFEXITED(status) && !WEXITSTATUS(status),"normal decoder");
    fprintf(result,"{\"end\":true,\"markers\":%u,\"bad_step\":%u,\"first_tick\":%u,\"last_tick\":%u}\n",
            markers,bad_step,first_tick,last_tick);
    check(!ferror(result) && !fclose(result),"report");
    return 0;
}
