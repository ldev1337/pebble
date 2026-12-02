#include "ulib.h"
static unsigned long field(const char *path, const char *key){
    char *b = slurp(path, 0); unsigned long v = 0; if (!b) return 0;
    char *p = b, *l; while ((l = nextline(&p))) { char *q = l; char *kn = tok(&q); if (kn && !strcmp(kn, key)) { char *x = tok(&q); if (x) v = atoul(x, 10); break; } }
    k->free(b); return v;
}
int main(int argc, char **argv){
    (void)argc; (void)argv;
    unsigned long t = field("/proc/mem", "heap_total"), u = field("/proc/mem", "heap_used"), f = field("/proc/mem", "heap_free"), bl = field("/proc/mem", "heap_blocks");
    printf("          total       used       free\n");
    printf("heap %9lu  %9lu  %9lu KiB   (%lu blocks, %lu%% used)\n", t >> 10, u >> 10, f >> 10, bl, t ? u * 100 / t : 0);
    char *mt = slurp("/proc/mounts", 0);
    if (mt) {
        char *p = mt, *l;
        while ((l = nextline(&p))) if (strstr(l, "total_kib")) {
            char *q = l; tok(&q); tok(&q); tok(&q); tok(&q); char *tv = tok(&q); tok(&q); char *fv = tok(&q);
            unsigned long dt = tv ? atoul(tv, 10) : 0, df = fv ? atoul(fv, 10) : 0;
            printf("disk %9lu  %9lu  %9lu KiB   (%lu%% used, log-structured)\n", dt, dt - df, df, dt ? (dt - df) * 100 / dt : 0);
        }
        k->free(mt);
    }
    return 0;
}
