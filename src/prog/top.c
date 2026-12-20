#include "ulib.h"
#define MAXT 48
struct row {
    int tid, pid;
    char st;
    unsigned long cy, prev;
    char name[16];
};
static struct row rows[MAXT], old_rows[MAXT];
static int nrows, old_nrows;
static unsigned long tsc_now, tsc_prev;
static void snapshot(void) {
    char *b = slurp("/proc/tasks", 0);
    if (!b) return;
    memcpy(old_rows, rows, (usize)nrows * sizeof *rows);
    old_nrows = nrows;
    char *p = b, *l = nextline(&p), *t;
    if (l) {
        tok(&l);
        if ((t = tok(&l))) tsc_now = atoul(t, 10);
    }
    nextline(&p);
    nrows = 0;
    while ((l = nextline(&p)) && nrows < MAXT) {
        struct row *r = &rows[nrows++];
        char *t1 = tok(&l), *t2 = tok(&l), *t3 = tok(&l), *t4 = tok(&l), *nm = tok(&l);
        r->tid = t1 ? atoi(t1) : 0;
        r->pid = t2 ? atoi(t2) : 0;
        r->st = t3 ? *t3 : '?';
        r->cy = t4 ? atoul(t4, 10) : 0;
        r->prev = 0;
        int j = 0;
        while (nm && nm[j] && j < 15) {
            r->name[j] = nm[j];
            j++;
        }
        r->name[j] = 0;
        for (int k = 0; k < old_nrows; k++)
            if (old_rows[k].tid == r->tid) {
                r->prev = old_rows[k].cy;
                break;
            }
    }
    free(b);
}
static unsigned long field(const char *path, const char *key) {
    char *b = slurp(path, 0);
    unsigned long v = 0;
    if (!b) return 0;
    for (char *p = b, *l, *kn, *x; (l = nextline(&p));)
        if ((kn = tok(&l)) && !strcmp(kn, key)) {
            if ((x = tok(&l))) v = atoul(x, 10);
            break;
        }
    free(b);
    return v;
}
int main(int argc, char **argv) {
    int iters = -1, batch = 0, dms = 1000, fpid = -1, noidle = 0, i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            if (i < argc) return die(2, "usage: top [-bi] [-n iter] [-d sec] [-p pid]\n");
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'b') batch = 1;
            else if (*p == 'i') noidle = 1;
            else if (*p == 'n' || *p == 'd' || *p == 'p') {
                char op = *p;
                const char *a = p[1] ? p + 1 : i + 1 < argc ? argv[++i] : 0;
                unsigned long v;
                if (!a || !parse_ulong(a, 10, &v) || v > 2147483647UL || (op == 'd' && v > 2147483UL))
                    return die(2, "top: invalid option value\n");
                if (op == 'n') iters = (int)v;
                else if (op == 'd') dms = (int)v * 1000;
                else fpid = (int)v;
                break;
            } else return die(2, "usage: top [-bi] [-n iter] [-d sec] [-p pid]\n");
    }
    if (i < argc) return die(2, "usage: top [-bi] [-n iter] [-d sec] [-p pid]\n");
    if (dms < 50) dms = 50;
    snapshot();
    tsc_prev = tsc_now;
    int w = 80, h = 24, step = dms / 10 < 10 ? 10 : dms / 10;
    if (!batch) printf(ESC "[?25l" CLS);
    for (int it = 0; iters < 0 || it < iters; it++) {
        for (int i = 0; i < 10; i++) {
            if (!batch) {
                int k = pollkey();
                if (k == 'q' || k == 'Q') goto out;
                if (k == 'i' || k == 'I') noidle = !noidle;
            }
            nanosleep(MSEC(step), 0);
        }
        snapshot();
        unsigned long dt = tsc_now - tsc_prev;
        tsc_prev = tsc_now;
        if (!dt) dt = 1;
        if (!batch) tty_size(&w, &h);
        unsigned long idle = 0, mu = field("/proc/mem", "heap_used"), mt = field("/proc/mem", "heap_total"),
                      cs = field("/proc/cpu", "ctx_switches");
        int nrun = 0;
        for (int i = 0; i < nrows; i++) {
            if (!rows[i].tid) idle = rows[i].cy - rows[i].prev;
            if (rows[i].st == 'R') nrun++;
        }
        int busy = (int)(100 - idle * 100 / dt);
        busy = busy < 0 ? 0 : busy > 100 ? 100 : busy;
        if (!batch) printf(ESC "[H");
        printf("top - cpu: %3d%% us/sy, %3d%% id | ctxsw: %lu\nTasks: %3d total, %3d running, %3d "
               "sleeping\nMem:   %lu KiB total, %lu KiB used, %lu KiB free\n\n",
               busy, 100 - busy, cs, nrows, nrun, nrows - nrun, mt >> 10, mu >> 10, (mt >= mu ? mt - mu : 0) >> 10);
        printf(batch ? "  PID   TID S  %%CPU COMMAND\n" : ESC "[7m  PID   TID S  %%CPU COMMAND" ESC "[K" ESC "[0m\n");
        int ord[MAXT];
        for (int i = 0; i < nrows; i++) ord[i] = i;
        for (int i = 1; i < nrows; i++) {
            int x = ord[i], j = i - 1;
            while (j >= 0 && rows[ord[j]].cy - rows[ord[j]].prev < rows[x].cy - rows[x].prev) {
                ord[j + 1] = ord[j];
                j--;
            }
            ord[j + 1] = x;
        }
        for (int i = 0, shown = 0, lim = batch ? nrows : h - 5; i < nrows && shown < lim; i++) {
            struct row *r = &rows[ord[i]];
            if ((noidle && !r->tid) || (fpid >= 0 && r->pid != fpid)) continue;
            unsigned long pc10 = (r->cy - r->prev) * 1000 / dt;
            printf(batch ? "%5d %5d %c %3lu.%lu %s\n" : "%5d %5d %c %3lu.%lu %s" ESC "[K\n", r->pid, r->tid, r->st,
                   pc10 / 10, pc10 % 10, r->tid ? r->name : "idle");
            shown++;
        }
        if (!batch) printf(ESC "[J");
        else if (iters < 0 || it + 1 < iters) printf("\n");
    }
out:
    if (!batch) printf(ESC "[?25h" ESC "[0m" CLS);
    return 0;
}
