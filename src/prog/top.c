#include "ulib.h"
/* top: per-task CPU% from TSC cycle counters in /proc/tasks. q quits. `top -n N` = N refreshes then exit. */
#define MAXT 48
struct row { i32 tid, pid; char st; u64 cy, prev; char name[16]; };
static struct row rows[MAXT]; static i32 nrows;
static struct row old_rows[MAXT]; static i32 old_nrows;
static u64 tsc_now, tsc_prev;

static void snapshot(void){
    char *b = slurp("/proc/tasks", 0); if (!b) return;
    memcpy(old_rows, rows, nrows * sizeof *rows); old_nrows = nrows;
    char *p = b, *l; l = nextline(&p);
    { char *q = l; tok(&q); tsc_now = atoul(tok(&q), 10); }
    nextline(&p);                                            /* header */
    nrows = 0;
    while ((l = nextline(&p)) && nrows < MAXT) {
        char *q = l; struct row *r = &rows[nrows++];
        r->tid = atoi(tok(&q)); r->pid = atoi(tok(&q)); r->st = *tok(&q); r->cy = atoul(tok(&q), 10);
        char *nm = tok(&q); i32 i = 0; while (nm && nm[i] && i < 15) { r->name[i] = nm[i]; i++; } r->name[i] = 0;
        r->prev = 0;
        for (i32 i = 0; i < old_nrows; i++) if (old_rows[i].tid == r->tid) { r->prev = old_rows[i].cy; break; }
    }
    free(b);
}
static u64 field(const char *path, const char *key){
    char *b = slurp(path, 0); u64 v = 0; if (!b) return 0;
    char *p = b, *l; while ((l = nextline(&p))) { char *q = l; char *kn = tok(&q); if (kn && !strcmp(kn, key)) { char *x = tok(&q); if (x) v = atoul(x, 10); break; } }
    free(b); return v;
}
int main(i32 argc, char **argv){
    i32 iters = -1; if (argc > 2 && !strcmp(argv[1], "-n")) iters = atoi(argv[2]);
    snapshot(); tsc_prev = tsc_now;
    i32 w, h; printf(ESC "[?25l" CLS);
    for (i32 it = 0; iters < 0 || it < iters; it++) {
        for (i32 i = 0; i < 10; i++) { i32 key = pollkey(); if (key == 'q' || key == 'Q') goto out; sleep_ms(iters > 0 ? 40 : 100); }
        snapshot();
        u64 dt = tsc_now - tsc_prev; tsc_prev = tsc_now; if (!dt) dt = 1;
        tty_size(&w, &h);
        u64 idle = 0;
        for (i32 i = 0; i < nrows; i++) if (rows[i].tid == 0) idle = rows[i].cy - rows[i].prev;
        u64 mu = field("/proc/mem", "heap_used"), mt = field("/proc/mem", "heap_total"), cs = field("/proc/cpu", "ctx_switches");
        i32 busy = (i32)(100 - idle * 100 / dt); if (busy < 0) busy = 0;
        printf(ESC "[H" ESC "[7m top - cpu %3d%%  heap %lu/%lu KiB  ctxsw %lu  tasks %d  (q quits)" ESC "[K" ESC "[0m\n", busy, mu >> 10, mt >> 10, cs, nrows);
        printf(ESC "[1m  TID  PID S   CPU%%  NAME" ESC "[K" ESC "[0m\n");
        i32 order[MAXT]; for (i32 i = 0; i < nrows; i++) order[i] = i;
        for (i32 i = 1; i < nrows; i++) { i32 kx = order[i], j = i - 1; while (j >= 0 && rows[order[j]].cy - rows[order[j]].prev < rows[kx].cy - rows[kx].prev) { order[j + 1] = order[j]; j--; } order[j + 1] = kx; }
        for (i32 i = 0; i < nrows && i < h - 3; i++) {
            struct row *r = &rows[order[i]]; u64 d = r->cy - r->prev; u64 pc10 = d * 1000 / dt;
            printf(" %4d %4d %c %3lu.%lu  %s" ESC "[K\n", r->tid, r->pid, r->st, pc10 / 10, pc10 % 10, r->tid == 0 ? "idle" : r->name);
        }
        printf(ESC "[J");
    }
out:
    printf(ESC "[?25h" ESC "[0m" CLS);
    return 0;
}
