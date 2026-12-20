#include "ulib.h"
int main(int argc, char **argv) {
    int pretty = 0;
    if (argc > 2) return die(2, "usage: uptime [-p]\n");
    if (argc == 2) {
        if (strcmp(argv[1], "-p")) return die(2, "usage: uptime [-p]\n");
        pretty = 1;
    }
    char *u = slurp("/proc/uptime", 0), *c = slurp("/proc/cpu", 0), *pr = slurp("/proc/procs", 0);
    if (!u || !c || !pr) {
        if (!u) errmsg("uptime", "/proc/uptime", "cannot read");
        if (!c) errmsg("uptime", "/proc/cpu", "cannot read");
        if (!pr) errmsg("uptime", "/proc/procs", "cannot read");
        free(u);
        free(c);
        free(pr);
        return 1;
    }
    unsigned long secs = atoul(u, 10), d = secs / 86400, h = secs / 3600 % 24, m = secs / 60 % 60;
    int procs = -1;
    for (char *p = pr; *p; p++)
        if (*p == '\n') procs++;
    unsigned long ctx = 0;
    char *p = c, *l;
    while ((l = nextline(&p))) {
        char *q = l, *kn = tok(&q);
        if (kn && !strcmp(kn, "ctx_switches")) ctx = atoul(tok(&q), 10);
    }
    if (pretty) {
        printf("up ");
        if (d) printf("%lu day%s, ", d, d == 1 ? "" : "s");
        if (h) printf("%lu hour%s, ", h, h == 1 ? "" : "s");
        printf("%lu minute%s\n", m, m == 1 ? "" : "s");
    } else {
        printf("up ");
        if (d) printf("%lu day%s, ", d, d == 1 ? "" : "s");
        printf("%lu:%02lu:%02lu, %d processes, %lu context switches\n", h, m, secs % 60, procs, ctx);
    }
    free(u);
    free(c);
    free(pr);
    return 0;
}
