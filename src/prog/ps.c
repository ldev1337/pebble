#include "ulib.h"

static int die(const char *s) { write(2, s, strlen(s)); return 2; }

static int add_pids(const char *s, int *pids, int *np) {
    if (!s || !*s) return 0;
    while (*s) {
        if ((unsigned)(*s - '0') >= 10) return 0;
        int v = 0;
        while ((unsigned)(*s - '0') < 10) v = v * 10 + (*s++ - '0');
        if (*np < 32) pids[(*np)++] = v;
        if (*s == ',') { if (!*++s) return 0; }
        else if (*s) return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    int tasks = 0, nohdr = 0, plain = 0, pids[32], npids = 0, i = 1;
    const char *cmd = 0;

    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *f = argv[i] + 1; *f; f++) {
            if (*f == 't' || *f == 'T' || *f == 'L') tasks = 1;
            else if (*f == 'e' || *f == 'A' || *f == 'a' || *f == 'x' || *f == 'f' || *f == 'l') continue;
            else if (*f == 'n') nohdr = 1;
            else if (*f == 'b') plain = 1;
            else if (*f == 'p' || *f == 'C') {
                char opt = *f;
                const char *arg = f[1] ? f + 1 : (i + 1 < argc ? argv[++i] : 0);
                if (opt == 'p') { if (!add_pids(arg, pids, &npids)) return die("ps: invalid pid list\n"); }
                else if (!arg || !*arg) return die("ps: missing command name\n");
                else cmd = arg;
                break;
            } else return die("usage: ps [-eAaxfltTLnb] [-p pid,...] [-C cmd]\n");
        }
    }
    if (i < argc) return die("usage: ps [-eAaxfltTLnb] [-p pid,...] [-C cmd]\n");

    char *b = slurp(tasks ? "/proc/tasks" : "/proc/procs", 0);
    if (!b) { write(2, "ps: cannot read /proc\n", 22); return 1; }

    char *p = b, *l;
    int first = 1, shown = 0;
    if (tasks) nextline(&p);

    while ((l = nextline(&p))) {
        if (first) {
            first = 0;
            if (!nohdr) printf(plain ? "%s\n" : ESC "[7m%s" ESC "[0m\n", l);
            continue;
        }
        if (npids || cmd) {
            char tmp[256], *cols[16], *q = tmp, *t;
            int nc = 0, len = (int)strlen(l);
            if (len > 255) len = 255;
            memcpy(tmp, l, (usize)len); tmp[len] = 0;
            while (nc < 16 && (t = tok(&q))) cols[nc++] = t;
            if (npids) {
                int pid = nc > (tasks ? 1 : 0) ? atoi(cols[tasks ? 1 : 0]) : -1, ok = 0;
                for (int j = 0; j < npids; j++) if (pids[j] == pid) ok = 1;
                if (!ok) continue;
            }
            if (cmd && (!nc || strcmp(cols[nc - 1], cmd))) continue;
        }
        printf("%s\n", l);
        shown++;
    }
    free(b);
    return (npids || cmd) && !shown ? 1 : 0;
}