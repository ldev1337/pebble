#include "ulib.h"
/* top: per-task CPU% from TSC cycle counters in /proc/tasks. q quits. `top -n N` = N refreshes then exit. */
#define MAXT 48
struct row { int tid, pid; char st; unsigned long cy, prev; char name[16]; };
static struct row rows[MAXT]; static int nrows;
static unsigned long tsc_now, tsc_prev, khz;
static unsigned long prevcy[MAXT];

static void snapshot(void){
    char *b = u_slurp("/proc/tasks", 0); if (!b) return;
    char *p = b, *l; l = u_nextline(&p);
    { char *q = l; u_tok(&q); tsc_now = u_atoul(u_tok(&q), 10); u_tok(&q); khz = u_atoul(u_tok(&q), 10); }
    u_nextline(&p);                                            /* header */
    nrows = 0;
    while ((l = u_nextline(&p)) && nrows < MAXT) {
        char *q = l; struct row *r = &rows[nrows++];
        r->tid = u_atoi(u_tok(&q)); r->pid = u_atoi(u_tok(&q)); r->st = *u_tok(&q); r->cy = u_atoul(u_tok(&q), 10);
        char *nm = u_tok(&q); int i = 0; while (nm && nm[i] && i < 15) { r->name[i] = nm[i]; i++; } r->name[i] = 0;
        r->prev = r->tid < MAXT ? prevcy[r->tid] : 0;
    }
    for (int i = 0; i < nrows; i++) if (rows[i].tid < MAXT) prevcy[rows[i].tid] = rows[i].cy;
    k->free(b);
}
static unsigned long field(const char *path, const char *key){
    char *b = u_slurp(path, 0); unsigned long v = 0; if (!b) return 0;
    char *p = b, *l; while ((l = u_nextline(&p))) { char *q = l; char *kn = u_tok(&q); if (kn && !u_strcmp(kn, key)) { char *x = u_tok(&q); if (x) v = u_atoul(x, 10); break; } }
    k->free(b); return v;
}
int main(int argc, char **argv){
    int iters = -1; if (argc > 2 && !u_strcmp(argv[1], "-n")) iters = u_atoi(argv[2]);
    snapshot(); tsc_prev = tsc_now;
    int w, h; printf(ESC "[?25l" CLS);
    for (int it = 0; iters < 0 || it < iters; it++) {
        for (int i = 0; i < 10; i++) { int key = k->pollkey(); if (key == 'q' || key == 'Q') goto out; k->sleep_ms(iters > 0 ? 40 : 100); }
        snapshot();
        unsigned long dt = tsc_now - tsc_prev; tsc_prev = tsc_now; if (!dt) dt = 1;
        k->tty_size(&w, &h);
        unsigned long idle = 0, total = 0;
        for (int i = 0; i < nrows; i++) { unsigned long d = rows[i].cy - rows[i].prev; if (rows[i].tid == 0) idle = d; total += d; }
        unsigned long mu = field("/proc/mem", "heap_used"), mt = field("/proc/mem", "heap_total"), cs = field("/proc/cpu", "ctx_switches");
        int busy = (int)(100 - idle * 100 / dt); if (busy < 0) busy = 0;
        printf(ESC "[H" ESC "[7m top - cpu %3d%%  heap %lu/%lu KiB  ctxsw %lu  tasks %d  (q quits)" ESC "[K" ESC "[0m\n", busy, mu >> 10, mt >> 10, cs, nrows);
        printf(ESC "[1m  TID  PID S   CPU%%  NAME" ESC "[K" ESC "[0m\n");
        int order[MAXT]; for (int i = 0; i < nrows; i++) order[i] = i;
        for (int i = 1; i < nrows; i++) { int kx = order[i], j = i - 1; while (j >= 0 && rows[order[j]].cy - rows[order[j]].prev < rows[kx].cy - rows[kx].prev) { order[j + 1] = order[j]; j--; } order[j + 1] = kx; }
        for (int i = 0; i < nrows && i < h - 3; i++) {
            struct row *r = &rows[order[i]]; unsigned long d = r->cy - r->prev; unsigned long pc10 = d * 1000 / dt;
            printf(" %4d %4d %c %3lu.%lu  %s" ESC "[K\n", r->tid, r->pid, r->st, pc10 / 10, pc10 % 10, r->tid == 0 ? "idle" : r->name);
        }
        printf(ESC "[J");
    }
out:
    printf(ESC "[?25h" ESC "[0m" CLS);
    return 0;
}
