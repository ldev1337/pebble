#include "ulib.h"
int main(int argc, char **argv){
    const char *f = (argc > 1 && !u_strcmp(argv[1], "-t")) ? "/proc/tasks" : "/proc/procs";
    char *b = u_slurp(f, 0); if (!b) { puts("ps: cannot read /proc\n"); return 1; }
    char *p = b, *l; int first = 1;
    if (f[6] == 't') { l = u_nextline(&p); (void)l; }         /* skip the "tsc .. khz .." line */
    while ((l = u_nextline(&p))) { if (first) printf(ESC "[7m%s" ESC "[0m\n", l); else printf("%s\n", l); first = 0; }
    k->free(b); return 0;
}
