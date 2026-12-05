#include "ulib.h"
int main(i32 argc, char **argv){
    (void)argc; (void)argv;
    char *u = slurp("/proc/uptime", 0), *c = slurp("/proc/cpu", 0), *pr = slurp("/proc/procs", 0);
    if (!u || !c || !pr) return 1;
    u64 secs = atoul(u, 10);
    i32 procs = -1; for (char *p = pr; *p; p++) if (*p == '\n') procs++;
    u64 ctx = 0; char *p = c, *l;
    while ((l = nextline(&p))) { char *q = l; char *kn = tok(&q); if (kn && !strcmp(kn, "ctx_switches")) ctx = atoul(tok(&q), 10); }
    printf("up %lu:%02lu:%02lu, %d processes, %lu context switches\n", secs / 3600, secs / 60 % 60, secs % 60, procs, ctx);
    return 0;
}
