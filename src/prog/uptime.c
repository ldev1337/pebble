#include "ulib.h"
int main(int argc, char **argv){
    (void)argc; (void)argv;
    char *u = u_slurp("/proc/uptime", 0), *c = u_slurp("/proc/cpu", 0), *pr = u_slurp("/proc/procs", 0);
    if (!u || !c || !pr) return 1;
    unsigned long secs = u_atoul(u, 10);
    int procs = -1; for (char *p = pr; *p; p++) if (*p == '\n') procs++;
    unsigned long ctx = 0; char *p = c, *l;
    while ((l = u_nextline(&p))) { char *q = l; char *kn = u_tok(&q); if (kn && !u_strcmp(kn, "ctx_switches")) ctx = u_atoul(u_tok(&q), 10); }
    printf("up %lu:%02lu:%02lu, %d processes, %lu context switches\n", secs / 3600, secs / 60 % 60, secs % 60, procs, ctx);
    return 0;
}
