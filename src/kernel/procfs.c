#include "kernel.h"
/* /proc: read-only text files generated on open. Everything is plain "key value" or table text so
 * the monitoring tools (ps, top, free, uptime) are ordinary programs that just parse these files. */
static char crash_buf[512];
void procfs_note_crash(const char *s){ strlcpy(crash_buf, s, sizeof crash_buf); klog("%s", s); }

static const char *const names[] = { "version", "uptime", "cpu", "mem", "tasks", "procs", "mounts", "log", "crash", "irq" };
#define NNAME ((int)(sizeof names / sizeof names[0]))

static int p_lookup(struct mount *m, const char *rel, struct vnode *o){
    if (rel[0] == '/' && !rel[1]) { *o = (struct vnode){ m, 0, 0, -1, KT_DIR }; return 0; }
    for (int i = 0; i < NNAME; i++) if (!strcmp(rel + 1, names[i])) { *o = (struct vnode){ m, 0, 0, i, KT_FILE }; return 0; }
    return E_NOENT;
}
static int p_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d){
    (void)m; if (!(rel[0] == '/' && !rel[1])) return E_NOTDIR;
    if (idx < 0 || idx >= NNAME) return E_NOENT;
    strlcpy(d->name, names[idx], sizeof d->name); d->size = 0; d->type = KT_FILE; return 0;
}
static void cpuid(unsigned l, unsigned *a, unsigned *b, unsigned *c, unsigned *d){
#ifdef HOSTTEST
    *a = *b = *c = *d = 0; (void)l;
#else
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(l),"c"(0));
#endif
}
static const char stch[] = "?RSBZ";

static char *p_snapshot(const char *rel, size_t *len){
    size_t cap = 8192; char *b = kmalloc(cap); if (!b) return 0;
    size_t o = 0; const char *nm = rel + 1;
#define OUT(...) do { if (o < cap) o += ksnprintf(b + o, cap - o, __VA_ARGS__); } while (0)
    if (!strcmp(nm, "version")) OUT("Pebble 0.2 x86_64 (preemptive, single core)\n");
    else if (!strcmp(nm, "uptime")) { u64 ms = uptime_ms(); OUT("%lu.%03lu\n", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000)); }
    else if (!strcmp(nm, "cpu")) {
        unsigned a, bb, c, d; char v[13];
        cpuid(0, &a, &bb, &c, &d); memcpy(v, &bb, 4); memcpy(v + 4, &d, 4); memcpy(v + 8, &c, 4); v[12] = 0;
        char br[49]; memset(br, 0, sizeof br);
        for (unsigned i = 0; i < 3; i++) { cpuid(0x80000002 + i, &a, &bb, &c, &d); memcpy(br + i * 16, &a, 4); memcpy(br + i * 16 + 4, &bb, 4); memcpy(br + i * 16 + 8, &c, 4); memcpy(br + i * 16 + 12, &d, 4); }
        const char *bp = br; while (*bp == ' ') bp++;
        OUT("vendor %s\nbrand %s\ntsc_khz %lu\nctx_switches %lu\nsyscalls %lu\nirqs %lu\nticks %lu\n",
            v, bp, (unsigned long)tsc_khz, (unsigned long)ctx_switches, (unsigned long)sys_calls, (unsigned long)irq_count, (unsigned long)tick_count);
    } else if (!strcmp(nm, "mem")) {
        size_t u, f, bl; heap_stats(&u, &f, &bl);
        OUT("heap_total %lu\nheap_used %lu\nheap_free %lu\nheap_blocks %lu\nheap_base %lx\n", (unsigned long)(u + f), (unsigned long)u, (unsigned long)f, (unsigned long)bl, HEAP_BASE);
    } else if (!strcmp(nm, "tasks")) {
        OUT("tsc %lu khz %lu\n", (unsigned long)(rdtsc() - boot_tsc), (unsigned long)tsc_khz);
        OUT("TID PID S CYCLES NAME\n");
        for (int i = 0; i < NTASK; i++) {
            struct task *t = &tasks[i]; if (t->state == T_FREE) continue;
            u64 cy = t->cycles;
            OUT("%d %d %c %lu %s\n", t->tid, t->proc ? t->proc->pid : 0, stch[t->state], (unsigned long)cy, t->name);
        }
    } else if (!strcmp(nm, "procs")) {
        OUT("PID PPID PGID TTY THR S UPTIME_MS NAME\n");
        for (int i = 0; i < NPROC; i++) {
            struct proc *p = &procs[i]; if (p->state == P_FREE) continue;
            OUT("%d %d %d %d %d %c %lu %s\n", p->pid, p->ppid, p->pgid, p->term, p->nthreads, p->state == P_ZOMBIE ? 'Z' : 'R',
                (unsigned long)((rdtsc() - p->start_tsc) / tsc_khz), p->name);
        }
    } else if (!strcmp(nm, "mounts")) { u32 fr, tot; slab_space(&fr, &tot);
        OUT("/ slabfs rw total_kib %u free_kib %u\n/tmp ramfs rw\n/proc procfs ro\n", tot / 2, fr / 2); }
    else if (!strcmp(nm, "log")) { size_t n = klog_len; if (n > cap - 1) n = cap - 1; memcpy(b, klog_buf + klog_len - n, n); o = n; }
    else if (!strcmp(nm, "crash")) OUT("%s", crash_buf[0] ? crash_buf : "(none)\n");
    else if (!strcmp(nm, "irq")) OUT("total %lu\n", (unsigned long)irq_count);
    *len = o; return b;
#undef OUT
}
const struct fsops proc_ops = { .lookup = p_lookup, .readdir = p_readdir, .snapshot = p_snapshot };
