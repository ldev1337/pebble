#include "ulib.h"
/* bench [cpu mem alloc call ctx pipe disk fs spawn]   (default: all) */
static unsigned long khz;
static unsigned long ns_of(unsigned long cyc) { return cyc * 1000000UL / khz; }
static unsigned long ms_of(unsigned long cyc) { return cyc / khz; }
static void line(const char *name, const char *fmt, unsigned long a, unsigned long b) {
    printf(ESC "[96m%-10s" ESC "[0m ", name);
    printf(fmt, a, b);
    putchar('\n');
}

static void b_cpu(void) {
    unsigned long t0 = clock_ticks(), x = 88172645463325252UL;
    volatile unsigned long sink;
    const long N = 100000000L;
    for (long i = 0; i < N; i++) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    sink = x;
    (void)sink;
    unsigned long c = clock_ticks() - t0;
    line("cpu", "%lu M iter/s  (%lu ms for 100M xorshift)", N / 1000 / (ms_of(c) ? ms_of(c) : 1), ms_of(c));
}
static void fastcopy(void *d, const void *s, unsigned long n) {
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory");
}
static void b_mem(void) {
    unsigned long sz = 1UL << 20;
    char *a = malloc(sz), *b = malloc(sz);
    if (!a || !b) {
        free(a);
        free(b);
        puts("mem: out of memory\n");
        return;
    }
    for (unsigned long i = 0; i < sz; i++) a[i] = (char)i;
    unsigned long t0 = clock_ticks();
    for (int i = 0; i < 128; i++) fastcopy(b, a, sz);
    unsigned long c = clock_ticks() - t0;
    line("memcpy", "%lu MiB/s", 128000UL / (ms_of(c) ? ms_of(c) : 1), 0);
    free(a);
    free(b);
}
static void b_alloc(void) {
    const int N = 100000;
    void *p[16] = {0};
    int ops = 0;
    unsigned long t0 = clock_ticks();
    for (int i = 0; i < N; i++) {
        int s = i & 15;
        free(p[s]);
        p[s] = malloc(64 + (i & 7) * 32);
        if (!p[s]) break;
        ops++;
    }
    unsigned long c = clock_ticks() - t0;
    for (int i = 0; i < 16; i++) free(p[i]);
    if (!ops) {
        puts("alloc: out of memory\n");
        return;
    }
    line("malloc", "%lu ns per malloc+free (%lu ops)", ns_of(c) / ops, ops);
}
static void b_call(void) {
    static volatile int s;
    const int N = 1000000;
    unsigned long t0 = clock_ticks();
    for (int i = 0; i < N; i++) sem_post(&s);
    unsigned long c = clock_ticks() - t0;
    line("kernel call", "%lu ns per call  (cli/sti critical section)", ns_of(c) / N, 0);
}
static volatile int ping, pong;
static int rounds;
static void ponger(void *a) {
    (void)a;
    for (int i = 0; i < rounds; i++) {
        sem_wait(&ping);
        sem_post(&pong);
    }
}
static void b_ctx(void) {
    rounds = 20000;
    ping = pong = 0;
    int t = thread_create(ponger, 0);
    unsigned long t0 = clock_ticks();
    for (int i = 0; i < rounds; i++) {
        sem_post(&ping);
        sem_wait(&pong);
    }
    unsigned long c = clock_ticks() - t0;
    thread_join(t);
    line("ctx switch", "%lu ns per switch  (%lu round trips)", ns_of(c) / (2UL * rounds), rounds);
}
static int pfd[2];
static void writer(void *a) {
    (void)a;
    static char buf[4096];
    for (int i = 0; i < 4096; i++) buf[i] = (char)i;
    for (int i = 0; i < 256; i++) write(pfd[1], buf, 4096);
    close(pfd[1]);
}
static void b_pipe(void) {
    pipe(pfd);
    int t = thread_create(writer, 0);
    static char buf[4096];
    unsigned long total = 0, t0 = clock_ticks();
    long n;
    while ((n = read(pfd[0], buf, sizeof buf)) > 0) total += n;
    unsigned long c = clock_ticks() - t0;
    thread_join(t);
    close(pfd[0]);
    line("pipe", "%lu MiB/s  (1 MiB through a 4 KiB pipe, 2 threads)",
         (total >> 10) * 1000 / 1024 / (ms_of(c) ? ms_of(c) : 1), 0);
}
static void b_disk(void) {
    static char buf[16384];
    unsigned long total = 0, t0 = clock_ticks();
    for (int r = 0; r < 4; r++) {
        int fd = open("/data/blob.bin", O_RDONLY);
        if (fd < 0) {
            puts("disk: /data/blob.bin missing\n");
            return;
        }
        long n;
        while ((n = read(fd, buf, sizeof buf)) > 0) total += n;
        close(fd);
    }
    unsigned long c = clock_ticks() - t0;
    line("disk read", "%lu KiB/s  (ATA PIO, %lu KiB in 16 KiB reads)", (total >> 10) * 1000 / (ms_of(c) ? ms_of(c) : 1),
         total >> 10);
}
static void b_fs(void) {
    const int N = 5000;
    unsigned long t0 = clock_ticks();
    for (int i = 0; i < N; i++) {
        int fd = open("/etc/motd", O_RDONLY);
        close(fd);
    }
    unsigned long c = clock_ticks() - t0;
    line("open+close", "%lu ns each  (hash lookup, path /etc/motd)", ns_of(c) / N, N);
}
static void b_spawn(void) {
    const int N = 100;
    char *av[3] = {"bench", "--noop", 0};
    unsigned long t0 = clock_ticks();
    for (int i = 0; i < N; i++) {
        int pid = spawn("/os/prog/bench", av, -1, -1, -1);
        if (pid < 0) {
            printf("spawn failed: %s\n", strerror(pid));
            return;
        }
        int st;
        wait(pid, &st);
    }
    unsigned long c = clock_ticks() - t0;
    line("spawn+wait", "%lu us each  (read ELF from disk, relocate, run, reap)", ns_of(c) / N / 1000, N);
}
static void snm(char *b, int i) {
    const char *p = "/home/s";
    int n = 0;
    while (*p) b[n++] = *p++;
    if (i > 9) b[n++] = '0' + i / 10;
    b[n++] = '0' + i % 10;
    b[n] = 0;
}
static void b_stress(void) {
    enum {
        N = 48
    };
    static char buf[4096], rb[64];
    char nm[16];
    unsigned long t0, c, ms, ops, tot;
    for (int i = 0; i < 4096; i++) buf[i] = (char)(i * 7);
    t0 = clock_ticks();
    for (int i = 0; i < N; i++) {
        snm(nm, i);
        int fd = open(nm, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0) {
            puts("stress: create failed\n");
            return;
        }
        write(fd, buf, 4096);
        if (close(fd) < 0) {
            puts("stress: commit failed\n");
            return;
        }
    }
    c = clock_ticks() - t0;
    ms = ms_of(c) ? ms_of(c) : 1;
    line("fs write", "%lu files/s  (%lu KiB/s, 4 KiB files)", N * 1000UL / ms, N * 4 * 1000UL / ms);
    tot = 0;
    t0 = clock_ticks();
    for (int i = 0; i < N; i++) {
        snm(nm, i);
        int fd = open(nm, O_RDONLY);
        long n;
        if (fd < 0) break;
        while ((n = read(fd, rb, 64)) > 0) tot += n;
        close(fd);
    }
    c = clock_ticks() - t0;
    ms = ms_of(c) ? ms_of(c) : 1;
    line("fs read64", "%lu KiB/s  (64-byte reads, %lu KiB)", (tot >> 10) * 1000 / ms, tot >> 10);
    snm(nm, 0);
    ops = 0;
    t0 = clock_ticks();
    for (int r = 0; r < 20; r++) {
        int fd = open(nm, O_RDONLY);
        char ch;
        if (fd < 0) break;
        while (read(fd, &ch, 1) == 1) ops++;
        close(fd);
    }
    c = clock_ticks() - t0;
    line("fs read1", "%lu ns per 1-byte read  (%lu reads)", ops ? ns_of(c) / ops : 0, ops);
    t0 = clock_ticks();
    for (int r = 0; r < 20; r++)
        for (int i = 0; i < 8; i++) {
            snm(nm, i);
            int fd = open(nm, O_WRONLY | O_CREAT | O_TRUNC);
            if (fd < 0) {
                puts("stress: churn open failed\n");
                return;
            }
            write(fd, buf, 4096);
            write(fd, buf, 4096);
            if (close(fd) < 0) {
                puts("stress: churn commit failed\n");
                return;
            }
        }
    c = clock_ticks() - t0;
    ms = ms_of(c) ? ms_of(c) : 1;
    line("fs churn", "%lu rewrites/s  (160 x 8 KiB; now run: disk compact)", 160000UL / ms, 0);
    for (int i = 0; i < N; i++) {
        snm(nm, i);
        unlink(nm);
    }
}
int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--noop")) return 0;
    khz = clock_khz();
    struct {
        const char *n;
        void (*f)(void);
    } t[] = {{"cpu", b_cpu},   {"mem", b_mem},   {"alloc", b_alloc}, {"call", b_call},   {"ctx", b_ctx},
             {"pipe", b_pipe}, {"disk", b_disk}, {"fs", b_fs},       {"spawn", b_spawn}, {"stress", b_stress}};
    printf(ESC "[93mPebble bench" ESC "[0m   tsc %lu MHz\n", khz / 1000);
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        int run = argc < 2;
        for (int a = 1; a < argc; a++)
            if (!strcmp(argv[a], t[i].n)) run = 1;
        if (run) t[i].f();
    }
    return 0;
}
