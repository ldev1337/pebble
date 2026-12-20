#include "ulib.h"
static void pcol(unsigned long v, int u) {
    if (u != 'h') {
        printf("%11lu", v >> (u == 'b' ? 0 : u == 'm' ? 20 : u == 'g' ? 30 : 10));
        return;
    }
    static const char *s[] = {"B", "Ki", "Mi", "Gi"};
    int i = 0;
    unsigned long rem = 0;
    while (v >= 1024 && i < 3) {
        rem = v & 1023;
        v >>= 10;
        i++;
    }
    if (!i) printf("%10luB", v);
    else if (v < 10) printf("%7lu.%lu%s", v, (rem * 10) >> 10, s[i]);
    else printf("%9lu%s", v, s[i]);
}
static int run(int u, int total) {
    char *b = slurp("/proc/mem", 0);
    if (!b) { return die(1, "free: cannot read /proc/mem\n"); }
    unsigned long t = 0, used = 0, f = 0, blocks = 0;
    for (char *p = b, *l, *k, *v; (l = nextline(&p));)
        if ((k = tok(&l)) && (v = tok(&l))) {
            unsigned long n = atoul(v, 10);
            if (!strcmp(k, "heap_total")) t = n;
            else if (!strcmp(k, "heap_used")) used = n;
            else if (!strcmp(k, "heap_free")) f = n;
            else if (!strcmp(k, "heap_blocks")) blocks = n;
        }
    free(b);
    printf("         %11s%11s%11s\n", "total", "used", "free");
    printf("Mem:     ");
    pcol(t, u);
    pcol(used, u);
    pcol(f, u);
    printf("   (%lu blocks, %lu%% used)\n", blocks, t ? used * 100 / t : 0);
    unsigned long tt = t, tu = used, tf = f;
    b = slurp("/proc/mounts", 0);
    if (b) {
        for (char *p = b, *l; (l = nextline(&p));)
            if (strstr(l, "total_kib")) {
                tok(&l);
                tok(&l);
                tok(&l);
                tok(&l);
                char *tv = tok(&l);
                tok(&l);
                char *fv = tok(&l);
                unsigned long dt = (tv ? atoul(tv, 10) : 0) << 10, df = (fv ? atoul(fv, 10) : 0) << 10,
                              du = dt >= df ? dt - df : 0;
                printf("Disk:    ");
                pcol(dt, u);
                pcol(du, u);
                pcol(df, u);
                printf("   (%lu%% used, log-structured)\n", dt ? du * 100 / dt : 0);
                tt += dt;
                tu += du;
                tf += df;
            }
        free(b);
    }
    if (total) {
        printf("Total:   ");
        pcol(tt, u);
        pcol(tu, u);
        pcol(tf, u);
        putchar('\n');
    }
    return 0;
}
int main(int argc, char **argv) {
    int unit = 'k', total = 0, i = 1, have_count = 0;
    unsigned long sec = 0, count = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'b' || *p == 'k' || *p == 'm' || *p == 'g' || *p == 'h') unit = *p;
            else if (*p == 't') total = 1;
            else if (*p == 's' || *p == 'c') {
                char op = *p;
                const char *a = p[1] ? p + 1 : i + 1 < argc ? argv[++i] : 0;
                unsigned long v;
                if (!a || !parse_ulong(a, 10, &v) || (op == 'c' && !v))
                    return die(2, "usage: free [-bkmght] [-s sec] [-c count]\n");
                if (op == 's') {
                    if (v > (~(u64)0) / 1000000000ULL) return die(2, "free: interval out of range\n");
                    sec = v;
                    if (!have_count) count = 0;
                } else {
                    count = v;
                    have_count = 1;
                }
                break;
            } else return die(2, "usage: free [-bkmght] [-s sec] [-c count]\n");
    }
    if (i < argc) return die(2, "usage: free [-bkmght] [-s sec] [-c count]\n");
    if (count > 1 && !sec) sec = 1;
    for (unsigned long n = 0; !count || n < count; n++) {
        if (n) {
            putchar('\n');
            nanosleep(MSEC(sec * 1000UL), 0);
        }
        if (run(unit, total)) return 1;
    }
    return 0;
}
