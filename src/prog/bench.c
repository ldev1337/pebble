#include "ulib.h"
/* bench [cpu mem alloc call ctx pipe disk fs spawn]   (default: all) */
static u64 khz;
static u64 ns_of(u64 cyc){ return cyc * 1000000UL / khz; }
static u64 ms_of(u64 cyc){ return cyc / khz; }
static void line(const char *name, const char *fmt, u64 a, u64 b){
    printf(ESC "[96m%-10s" ESC "[0m ", name); printf(fmt, a, b); putchar('\n');
}

static void b_cpu(void){
    u64 t0 = clock_ticks(), x = 88172645463325252UL; volatile u64 sink;
    const i64 N = 100000000L;
    for (i64 i = 0; i < N; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; }
    sink = x; (void)sink;
    u64 c = clock_ticks() - t0;
    line("cpu", "%lu M iter/s  (%lu ms for 100M xorshift)", N / 1000 / (ms_of(c) ? ms_of(c) : 1), ms_of(c));
}
static void fastcopy(void *d, const void *s, u64 n){ __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory"); }
static void b_mem(void){
    u64 sz = 1UL << 20; char *a = malloc(sz), *b = malloc(sz); if(!a||!b){free(a);free(b);puts("mem: out of memory\n");return;}
    for (u64 i = 0; i < sz; i++) a[i] = (char)i;
    u64 t0 = clock_ticks(); for (i32 i = 0; i < 128; i++) fastcopy(b, a, sz); u64 c = clock_ticks() - t0;
    line("memcpy", "%lu MiB/s", 128000UL / (ms_of(c) ? ms_of(c) : 1), 0);
    free(a); free(b);
}
static void b_alloc(void){
    const i32 N=100000;void *p[16]={0};i32 ops=0;
    u64 t0=clock_ticks();
    for(i32 i=0;i<N;i++){
        i32 s=i&15;
        free(p[s]);
        p[s]=malloc(64+(i&7)*32);
        if(!p[s])break;
        ops++;
    }
    u64 c=clock_ticks()-t0;
    for(i32 i=0;i<16;i++)free(p[i]);
    if(!ops){puts("alloc: out of memory\n");return;}
    line("malloc","%lu ns per malloc+free (%lu ops)",ns_of(c)/ops,ops);
}
static void b_call(void){
    static volatile i32 s; const i32 N = 1000000; u64 t0 = clock_ticks();
    for (i32 i = 0; i < N; i++) sem_post(&s);
    u64 c = clock_ticks() - t0;
    line("kernel call", "%lu ns per call  (cli/sti critical section)", ns_of(c) / N, 0);
}
static volatile i32 ping, pong; static i32 rounds;
static void ponger(void *a){ (void)a; for (i32 i = 0; i < rounds; i++) { sem_wait(&ping); sem_post(&pong); } }
static void b_ctx(void){
    rounds = 20000; ping = pong = 0; i32 t = thread_create(ponger, 0); u64 t0 = clock_ticks();
    for (i32 i = 0; i < rounds; i++) { sem_post(&ping); sem_wait(&pong); }
    u64 c = clock_ticks() - t0; thread_join(t);
    line("ctx switch", "%lu ns per switch  (%lu round trips)", ns_of(c) / (2UL * rounds), rounds);
}
static i32 pfd[2];
static void writer(void *a){ (void)a; static char buf[4096]; for (i32 i = 0; i < 4096; i++) buf[i] = (char)i; for (i32 i = 0; i < 256; i++) write(pfd[1], buf, 4096); close(pfd[1]); }
static void b_pipe(void){
    pipe(pfd); i32 t = thread_create(writer, 0); static char buf[4096]; u64 total = 0, t0 = clock_ticks(); i64 n;
    while ((n = read(pfd[0], buf, sizeof buf)) > 0) total += n;
    u64 c = clock_ticks() - t0; thread_join(t); close(pfd[0]);
    line("pipe", "%lu MiB/s  (1 MiB through a 4 KiB pipe, 2 threads)", (total >> 10) * 1000 / 1024 / (ms_of(c) ? ms_of(c) : 1), 0);
}
static void b_disk(void){
    static char buf[16384]; u64 total = 0, t0 = clock_ticks();
    for (i32 r = 0; r < 4; r++) { i32 fd = open("/data/blob.bin", O_RDONLY); if (fd < 0) { puts("disk: /data/blob.bin missing\n"); return; } i64 n; while ((n = read(fd, buf, sizeof buf)) > 0) total += n; close(fd); }
    u64 c = clock_ticks() - t0;
    line("disk read", "%lu KiB/s  (ATA PIO, %lu KiB in 16 KiB reads)", (total >> 10) * 1000 / (ms_of(c) ? ms_of(c) : 1), total >> 10);
}
static void b_fs(void){
    const i32 N = 5000; u64 t0 = clock_ticks();
    for (i32 i = 0; i < N; i++) { i32 fd = open("/etc/motd", O_RDONLY); close(fd); }
    u64 c = clock_ticks() - t0;
    line("open+close", "%lu ns each  (hash lookup, path /etc/motd)", ns_of(c) / N, N);
}
static void b_spawn(void){
    const i32 N = 100; char *av[3] = { "bench", "--noop", 0 }; u64 t0 = clock_ticks();
    for (i32 i = 0; i < N; i++) { i32 pid = spawn("/os/prog/bench", av, -1, -1, -1); if (pid < 0) { printf("spawn failed: %s\n", strerror(pid)); return; } i32 st; wait(pid, &st); }
    u64 c = clock_ticks() - t0;
    line("spawn+wait", "%lu us each  (read ELF from disk, relocate, run, reap)", ns_of(c) / N / 1000, N);
}
static void snm(char *b, i32 i){ const char *p = "/home/s"; i32 n = 0; while (*p) b[n++] = *p++; if (i > 9) b[n++] = '0' + i / 10; b[n++] = '0' + i % 10; b[n] = 0; }
static void b_stress(void){
    enum { N = 48 }; static char buf[4096], rb[64]; char nm[16]; u64 t0, c, ms, ops, tot;
    for (i32 i = 0; i < 4096; i++) buf[i] = (char)(i * 7);
    t0 = clock_ticks();
    for (i32 i = 0; i < N; i++) { snm(nm, i); i32 fd = open(nm, O_WRONLY | O_CREAT | O_TRUNC); if (fd < 0) { puts("stress: create failed\n"); return; }
        write(fd, buf, 4096); if (close(fd) < 0) { puts("stress: commit failed\n"); return; } }
    c = clock_ticks() - t0; ms = ms_of(c) ? ms_of(c) : 1;
    line("fs write", "%lu files/s  (%lu KiB/s, 4 KiB files)", N * 1000UL / ms, N * 4 * 1000UL / ms);
    tot = 0; t0 = clock_ticks();
    for (i32 i = 0; i < N; i++) { snm(nm, i); i32 fd = open(nm, O_RDONLY); i64 n; if (fd < 0) break; while ((n = read(fd, rb, 64)) > 0) tot += n; close(fd); }
    c = clock_ticks() - t0; ms = ms_of(c) ? ms_of(c) : 1;
    line("fs read64", "%lu KiB/s  (64-byte reads, %lu KiB)", (tot >> 10) * 1000 / ms, tot >> 10);
    snm(nm, 0); ops = 0; t0 = clock_ticks();
    for (i32 r = 0; r < 20; r++) { i32 fd = open(nm, O_RDONLY); char ch; if (fd < 0) break; while (read(fd, &ch, 1) == 1) ops++; close(fd); }
    c = clock_ticks() - t0;
    line("fs read1", "%lu ns per 1-byte read  (%lu reads)", ops ? ns_of(c) / ops : 0, ops);
    t0 = clock_ticks();
    for (i32 r = 0; r < 20; r++) for (i32 i = 0; i < 8; i++) { snm(nm, i); i32 fd = open(nm, O_WRONLY | O_CREAT | O_TRUNC); if (fd < 0) { puts("stress: churn open failed\n"); return; }
        write(fd, buf, 4096); write(fd, buf, 4096); if (close(fd) < 0) { puts("stress: churn commit failed\n"); return; } }
    c = clock_ticks() - t0; ms = ms_of(c) ? ms_of(c) : 1;
    line("fs churn", "%lu rewrites/s  (160 x 8 KiB; now run: disk compact)", 160000UL / ms, 0);
    for (i32 i = 0; i < N; i++) { snm(nm, i); unlink(nm); }
}
int main(i32 argc, char **argv){
    if (argc > 1 && !strcmp(argv[1], "--noop")) return 0;
    khz = clock_khz();
    struct { const char *n; void (*f)(void); } t[] = { {"cpu", b_cpu}, {"mem", b_mem}, {"alloc", b_alloc}, {"call", b_call}, {"ctx", b_ctx}, {"pipe", b_pipe}, {"disk", b_disk}, {"fs", b_fs}, {"spawn", b_spawn}, {"stress", b_stress}};
    printf(ESC "[93mPebble bench" ESC "[0m   tsc %lu MHz\n", khz / 1000);
    for (u32 i = 0; i < sizeof t / sizeof t[0]; i++) {
        i32 run = argc < 2; for (i32 a = 1; a < argc; a++) if (!strcmp(argv[a], t[i].n)) run = 1;
        if (run) t[i].f();
    }
    return 0;
}
