#include "ulib.h"
/* bench [cpu mem alloc call ctx pipe disk fs spawn]   (default: all) */
static unsigned long khz;
static unsigned long ns_of(unsigned long cyc){ return cyc * 1000000UL / khz; }
static unsigned long ms_of(unsigned long cyc){ return cyc / khz; }
static void line(const char *name, const char *fmt, unsigned long a, unsigned long b){
    printf(ESC "[96m%-10s" ESC "[0m ", name); printf(fmt, a, b); putchar('\n');
}

static void b_cpu(void){
    unsigned long t0 = k->tsc(), x = 88172645463325252UL; volatile unsigned long sink;
    const long N = 100000000L;
    for (long i = 0; i < N; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; }
    sink = x; (void)sink;
    unsigned long c = k->tsc() - t0;
    line("cpu", "%lu M iter/s  (%lu ms for 100M xorshift)", N / 1000 / (ms_of(c) ? ms_of(c) : 1), ms_of(c));
}
static void fastcopy(void *d, const void *s, unsigned long n){ __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory"); }
static void b_mem(void){
    unsigned long sz = 1UL << 20; char *a = k->malloc(sz), *b = k->malloc(sz); if(!a||!b){k->free(a);k->free(b);puts("mem: out of memory\n");return;}
    for (unsigned long i = 0; i < sz; i++) a[i] = (char)i;
    unsigned long t0 = k->tsc(); for (int i = 0; i < 128; i++) fastcopy(b, a, sz); unsigned long c = k->tsc() - t0;
    line("memcpy", "%lu MiB/s", 128000UL / (ms_of(c) ? ms_of(c) : 1), 0);
    k->free(a); k->free(b);
}
static void b_alloc(void){
    const int N=100000;void *p[16]={0};int ops=0;
    unsigned long t0=k->tsc();
    for(int i=0;i<N;i++){
        int s=i&15;
        k->free(p[s]);
        p[s]=k->malloc(64+(i&7)*32);
        if(!p[s])break;
        ops++;
    }
    unsigned long c=k->tsc()-t0;
    for(int i=0;i<16;i++)k->free(p[i]);
    if(!ops){puts("alloc: out of memory\n");return;}
    line("malloc","%lu ns per malloc+free (%lu ops)",ns_of(c)/ops,ops);
}
static void b_call(void){
    static volatile int s; const int N = 1000000; unsigned long t0 = k->tsc();
    for (int i = 0; i < N; i++) k->sem_post(&s);
    unsigned long c = k->tsc() - t0;
    line("kernel call", "%lu ns per call  (cli/sti critical section)", ns_of(c) / N, 0);
}
static volatile int ping, pong; static int rounds;
static void ponger(void *a){ (void)a; for (int i = 0; i < rounds; i++) { k->sem_wait(&ping); k->sem_post(&pong); } }
static void b_ctx(void){
    rounds = 20000; ping = pong = 0; int t = k->thread_create(ponger, 0); unsigned long t0 = k->tsc();
    for (int i = 0; i < rounds; i++) { k->sem_post(&ping); k->sem_wait(&pong); }
    unsigned long c = k->tsc() - t0; k->thread_join(t);
    line("ctx switch", "%lu ns per switch  (%lu round trips)", ns_of(c) / (2UL * rounds), rounds);
}
static int pfd[2];
static void writer(void *a){ (void)a; static char buf[4096]; for (int i = 0; i < 4096; i++) buf[i] = (char)i; for (int i = 0; i < 256; i++) k->write(pfd[1], buf, 4096); k->close(pfd[1]); }
static void b_pipe(void){
    k->pipe(pfd); int t = k->thread_create(writer, 0); static char buf[4096]; unsigned long total = 0, t0 = k->tsc(); long n;
    while ((n = k->read(pfd[0], buf, sizeof buf)) > 0) total += n;
    unsigned long c = k->tsc() - t0; k->thread_join(t); k->close(pfd[0]);
    line("pipe", "%lu MiB/s  (1 MiB through a 4 KiB pipe, 2 threads)", (total >> 10) * 1000 / 1024 / (ms_of(c) ? ms_of(c) : 1), 0);
}
static void b_disk(void){
    static char buf[16384]; unsigned long total = 0, t0 = k->tsc();
    for (int r = 0; r < 4; r++) { int fd = k->open("/data/blob.bin", O_RDONLY); if (fd < 0) { puts("disk: /data/blob.bin missing\n"); return; } long n; while ((n = k->read(fd, buf, sizeof buf)) > 0) total += n; k->close(fd); }
    unsigned long c = k->tsc() - t0;
    line("disk read", "%lu KiB/s  (ATA PIO, %lu KiB in 16 KiB reads)", (total >> 10) * 1000 / (ms_of(c) ? ms_of(c) : 1), total >> 10);
}
static void b_fs(void){
    const int N = 5000; unsigned long t0 = k->tsc();
    for (int i = 0; i < N; i++) { int fd = k->open("/etc/motd", O_RDONLY); k->close(fd); }
    unsigned long c = k->tsc() - t0;
    line("open+close", "%lu ns each  (hash lookup, path /etc/motd)", ns_of(c) / N, N);
}
static void b_spawn(void){
    const int N = 100; char *av[3] = { "bench", "--noop", 0 }; unsigned long t0 = k->tsc();
    for (int i = 0; i < N; i++) { int pid = k->spawn("/os/prog/bench", av, -1, -1, -1); if (pid < 0) { printf("spawn failed: %s\n", k->strerror(pid)); return; } int st; k->wait(pid, &st); }
    unsigned long c = k->tsc() - t0;
    line("spawn+wait", "%lu us each  (read ELF from disk, relocate, run, reap)", ns_of(c) / N / 1000, N);
}
int main(int argc, char **argv){
    if (argc > 1 && !u_strcmp(argv[1], "--noop")) return 0;
    khz = k->tsc_khz();
    struct { const char *n; void (*f)(void); } t[] = { {"cpu", b_cpu}, {"mem", b_mem}, {"alloc", b_alloc}, {"call", b_call}, {"ctx", b_ctx}, {"pipe", b_pipe}, {"disk", b_disk}, {"fs", b_fs}, {"spawn", b_spawn} };
    printf(ESC "[93mPebble bench" ESC "[0m   tsc %lu MHz\n", khz / 1000);
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        int run = argc < 2; for (int a = 1; a < argc; a++) if (!u_strcmp(argv[a], t[i].n)) run = 1;
        if (run) t[i].f();
    }
    return 0;
}
