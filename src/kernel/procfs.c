#include "../linux/linux.h"
/* /proc: read-only text files generated on open. Everything is plain "key value" or table text so
 * the monitoring tools (ps, top, free, uptime) are ordinary programs that just parse these files.
 */
static char crash_buf[512];
void procfs_note_crash(const char *s) {
    strlcpy(crash_buf, s, sizeof crash_buf);
    klog("%s", s);
}

static const char *const names[] = {"version", "uptime", "cpu", "mem", "tasks", "procs", "mounts", "log", "crash", "meminfo"};
#define NNAME ((int)(sizeof names / sizeof names[0]))

static int p_lookup(struct mount *m, const char *rel, struct vnode *o) {
    if (rel[0] == '/' && !rel[1]) {
        *o = (struct vnode){m, 0, 0, 0, 0, 1, 0555, -1, KT_DIR};
        return 0;
    }
    for (int i = 0; i < NNAME; i++)
        if (!strcmp(rel + 1, names[i])) {
            *o = (struct vnode){m, 0, 0, 0, 0, (u32)(i + 2), 0444, i, KT_FILE};
            return 0;
        }
    return E_NOENT;
}
static int p_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d) {
    (void)m;
    if (!(rel[0] == '/' && !rel[1])) return E_NOTDIR;
    if (idx < 0 || idx >= NNAME) return E_NOENT;
    strlcpy(d->name, names[idx], sizeof d->name);
    d->size = 0;
    d->type = KT_FILE;
    return 0;
}
static const char stch[] = "?RSBZ";

static char *p_snapshot(const char *rel, usize *len) {
    usize cap = !strcmp(rel + 1, "tasks") ? 128 + task_cap * 80 : !strcmp(rel + 1, "procs") ? 128 + proc_cap * 112 : !strcmp(rel + 1, "mounts") ? 4096 : 8192;
    char *b = kmalloc(cap);
    if (!b) return 0;
    usize o = 0;
    const char *nm = rel + 1;
#define OUT(...)                                                                                                                                                                                                                                              \
    do {                                                                                                                                                                                                                                                      \
        if (o < cap) {                                                                                                                                                                                                                                        \
            int z = ksnprintf(b + o, cap - o, __VA_ARGS__);                                                                                                                                                                                                   \
            o = z >= (int)(cap - o) ? cap - 1 : o + (usize)z;                                                                                                                                                                                                 \
        }                                                                                                                                                                                                                                                     \
    } while (0)
    if (!strcmp(nm, "version")) OUT("Pebble 0.2 (preemptive, single core)\n");
    else if (!strcmp(nm, "uptime")) {
        u64 ms = uptime_ms();
        OUT("%lu.%03lu\n", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000));
    } else if (!strcmp(nm, "cpu")) {
        char v[13], br[49];
        arch_cpu_identify(v, br);
        const char *bp = br;
        while (*bp == ' ') bp++;
        OUT("vendor %s\nbrand %s\nclock_khz %lu\nctx_switches %lu\nsyscalls %lu\nirqs %lu\nticks "
            "%lu\n",
            v, bp, (unsigned long)clock_khz, (unsigned long)ctx_switches, (unsigned long)sys_calls, (unsigned long)irq_count, (unsigned long)tick_count);
    } else if (!strcmp(nm, "mem")) {
        usize u, f, bl;
        heap_stats(&u, &f, &bl);
        OUT("heap_total %lu\nheap_used %lu\nheap_free %lu\nheap_blocks %lu\n", (unsigned long)(u + f), (unsigned long)u, (unsigned long)f, (unsigned long)bl);
    } else if (!strcmp(nm, "meminfo")) { /* Linux format: memory available to Linux programs */
        u64 total, avail;
        frames_stat(&total, &avail);
        OUT("MemTotal: %lu kB\nMemFree: %lu kB\nMemAvailable: %lu kB\nBuffers: 0 kB\nCached: 0 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n", (unsigned long)(total >> 10),
            (unsigned long)(avail >> 10), (unsigned long)(avail >> 10));
    } else if (!strcmp(nm, "tasks")) {
        OUT("clock_ticks %lu khz %lu\n", (unsigned long)(clock_counter() - boot_ticks), (unsigned long)clock_khz);
        OUT("TID PID S CYCLES NAME\n");
        for (usize i = 0; i < task_cap; i++) {
            struct task *t = tasks[i];
            if (!t || t->state == T_FREE) continue;
            OUT("%d %d %c %lu %s\n", t->tid, t->proc ? t->proc->pid : 0, stch[t->state], (unsigned long)t->cycles, t->name);
        }
    } else if (!strcmp(nm, "procs")) {
        OUT("PID PPID PGID TTY THR S UPTIME_MS NAME\n");
        for (usize i = 0; i < proc_cap; i++) {
            struct proc *p = procs[i];
            if (!p || p->state == P_FREE) continue;
            OUT("%d %d %d %d %d %c %lu %s\n", p->pid, p->ppid, p->pgid, p->term, p->nthreads, p->state == P_ZOMBIE ? 'Z' : 'R', (unsigned long)((clock_counter() - p->start_ticks) / clock_khz), p->name);
        }
    } else if (!strcmp(nm, "mounts")) o = vfs_mountinfo(b, cap);
    else if (!strcmp(nm, "log")) {
        usize n = klog_len;
        if (n > cap - 1) n = cap - 1;
        memcpy(b, klog_buf + klog_len - n, n);
        o = n;
    } else if (!strcmp(nm, "crash")) OUT("%s", crash_buf[0] ? crash_buf : "(none)\n");
    *len = o;
    return b;
#undef OUT
}
const struct fsops proc_ops = {.lookup = p_lookup, .readdir = p_readdir, .snapshot = p_snapshot};
