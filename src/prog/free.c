#include "ulib.h"

static int die(const char *s) { write(2, s, strlen(s)); return 2; }

static int puint(const char *s, unsigned long *o) {
    if (!s || (unsigned)(*s - '0') >= 10) return 0;
    unsigned long v = 0;
    while ((unsigned)(*s - '0') < 10) v = v * 10 + (unsigned)(*s++ - '0');
    if (*s) return 0;
    *o = v;
    return 1;
}

static void pcol(unsigned long v, int u) {
    if (u != 'h') {
        int s = u == 'b' ? 0 : u == 'm' ? 20 : u == 'g' ? 30 : 10;
        printf("%11lu", v >> s);
        return;
    }
    static const char *suf[] = {"B", "Ki", "Mi", "Gi"};
    int i = 0;
    unsigned long rem = 0;
    while (v >= 1024 && i < 3) { rem = v & 1023; v >>= 10; i++; }
    if (!i) printf("%10luB", v);
    else if (v < 10) printf("%7lu.%lu%s", v, (rem * 10) >> 10, suf[i]);
    else printf("%9lu%s", v, suf[i]);
}

static int run(int u, int tot) {
    char *b = slurp("/proc/mem", 0);
    if (!b) { write(2, "free: cannot read /proc/mem\n", 28); return 1; }
    unsigned long t = 0, used = 0, f = 0, bl = 0;
    for (char *p = b, *l, *k, *v; (l = nextline(&p)); )
        if ((k = tok(&l)) && (v = tok(&l))) {
            unsigned long n = atoul(v, 10);
            if (!strcmp(k, "heap_total")) t = n;
            else if (!strcmp(k, "heap_used")) used = n;
            else if (!strcmp(k, "heap_free")) f = n;
            else if (!strcmp(k, "heap_blocks")) bl = n;
        }
    free(b);

    printf("         %11s%11s%11s\n", "total", "used", "free");
    printf("Mem:     "); pcol(t, u); pcol(used, u); pcol(f, u);
    printf("   (%lu blocks, %lu%% used)\n", bl, t ? used * 100 / t : 0);

    unsigned long tt = t, tu = used, tf = f;
    char *mt = slurp("/proc/mounts", 0);
    if (mt) {
        for (char *p = mt, *l; (l = nextline(&p)); )
            if (strstr(l, "total_kib")) {
                tok(&l); tok(&l); tok(&l); tok(&l);
                char *tv = tok(&l); tok(&l); char *fv = tok(&l);
                unsigned long dt = (tv ? atoul(tv, 10) : 0) << 10;
                unsigned long df = (fv ? atoul(fv, 10) : 0) << 10;
                unsigned long du = dt >= df ? dt - df : 0;
                printf("Disk:    "); pcol(dt, u); pcol(du, u); pcol(df, u);
                printf("   (%lu%% used, log-structured)\n", dt ? du * 100 / dt : 0);
                tt += dt; tu += du; tf += df;
            }
        free(mt);
    }
    if (tot) {
        printf("Total:   "); pcol(tt, u); pcol(tu, u); pcol(tf, u);
        printf("\n");
    }
    return 0;
}

int main(int argc, char **argv) {
    int unit = 'k', tot = 0, i = 1;
    unsigned long sec = 0, cnt = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'b' || *p == 'k' || *p == 'm' || *p == 'g' || *p == 'h') unit = *p;
            else if (*p == 't') tot = 1;
            else if (*p == 's' || *p == 'c') {
                char opt = *p;
                const char *a = p[1] ? p + 1 : (i + 1 < argc ? argv[++i] : 0);
                unsigned long v = 0;
                if (!puint(a, &v) || (opt == 'c' && !v))
                    return die("usage: free [-bkmght] [-s sec] [-c count]\n");
                if (opt == 's') { sec = v; if (cnt == 1) cnt = 0; }
                else cnt = v;
                break;
            } else return die("usage: free [-bkmght] [-s sec] [-c count]\n");
    }
    if (i < argc) return die("usage: free [-bkmght] [-s sec] [-c count]\n");
    if (cnt > 1 && !sec) sec = 1;

    for (unsigned long it = 0; !cnt || it < cnt; it++) {
        if (it) { printf("\n"); nanosleep(MSEC(sec * 1000UL), 0); }
        if (run(unit, tot)) return 1;
    }
    return 0;
}