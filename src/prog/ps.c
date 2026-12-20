#include "ulib.h"
static int addpids(const char *s, int *v, int *n) {
    if (!s || !*s) return 0;
    while (*s) {
        unsigned long x = 0;
        if ((unsigned)(*s - '0') >= 10) return 0;
        do {
            unsigned d = (unsigned)(*s++ - '0');
            if (x > (2147483647UL - d) / 10) return 0;
            x = x * 10 + d;
        } while ((unsigned)(*s - '0') < 10);
        if (*n == 32) return 0;
        v[(*n)++] = (int)x;
        if (*s == ',') {
            if (!*++s) return 0;
        } else if (*s) return 0;
    }
    return 1;
}
int main(int argc, char **argv) {
    int tasks = 0, nohdr = 0, plain = 0, pids[32], np = 0, i = 1;
    const char *cmd = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 't' || *p == 'T' || *p == 'L') tasks = 1;
            else if (*p == 'e' || *p == 'A') {
            } else if (*p == 'n') nohdr = 1;
            else if (*p == 'b') plain = 1;
            else if (*p == 'p' || *p == 'C') {
                char op = *p;
                const char *a = p[1] ? p + 1 : i + 1 < argc ? argv[++i] : 0;
                if (op == 'p') {
                    if (!addpids(a, pids, &np)) return die(2, "ps: invalid pid list\n");
                } else if (!a || !*a) return die(2, "ps: missing command name\n");
                else cmd = a;
                break;
            } else return die(2, "usage: ps [-eAtTnb] [-p pid,...] [-C command]\n");
    }
    if (i < argc) return die(2, "usage: ps [-eAtTnb] [-p pid,...] [-C command]\n");
    char *b = slurp(tasks ? "/proc/tasks" : "/proc/procs", 0);
    if (!b) { return die(1, "ps: cannot read /proc\n"); }
    char *p = b, *l;
    int first = 1, shown = 0;
    if (tasks) nextline(&p);
    while ((l = nextline(&p))) {
        if (first) {
            first = 0;
            if (!nohdr) printf(plain ? "%s\n" : ESC "[7m%s" ESC "[0m\n", l);
            continue;
        }
        if (np || cmd) {
            char tmp[256], *cols[16], *q = tmp, *t;
            int nc = 0, len = (int)strlen(l);
            if (len > 255) len = 255;
            memcpy(tmp, l, (usize)len);
            tmp[len] = 0;
            while (nc < 16 && (t = tok(&q))) cols[nc++] = t;
            if (np) {
                int pid = nc > (tasks ? 1 : 0) ? atoi(cols[tasks ? 1 : 0]) : -1, ok = 0;
                for (int j = 0; j < np; j++)
                    if (pids[j] == pid) ok = 1;
                if (!ok) continue;
            }
            if (cmd && (!nc || strcmp(cols[nc - 1], cmd))) continue;
        }
        printf("%s\n", l);
        shown++;
    }
    free(b);
    return (np || cmd) && !shown ? 1 : 0;
}
