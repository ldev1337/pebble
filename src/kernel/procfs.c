#include "kernel.h"
/* /proc: read-only text files generated on open. Everything is plain "key value" or table text so
 * the monitoring tools (ps, top, free, uptime) are ordinary programs that just parse these files. */
static char crash_buf[512];
void procfs_note_crash(const char *s){ strlcpy(crash_buf, s, sizeof crash_buf); klog("%s", s); }

static const char *const names[] = { "version", "uptime", "cpu", "mem", "tasks", "procs", "mounts", "log", "crash", "disks", "partitions" };
#define NNAME ((i32)(sizeof names / sizeof names[0]))

static i32 p_lookup(struct mount *m, const char *rel, struct vnode *o){
    if (rel[0] == '/' && !rel[1]) { *o = (struct vnode){ m, 0, 0, -1, KT_DIR }; return 0; }
    for (i32 i = 0; i < NNAME; i++) if (!strcmp(rel + 1, names[i])) { *o = (struct vnode){ m, 0, 0, i, KT_FILE }; return 0; }
    return E_NOENT;
}
static i32 p_readdir(struct mount *m, const char *rel, i32 idx, struct kdirent *d){
    (void)m; if (!(rel[0] == '/' && !rel[1])) return E_NOTDIR;
    if (idx < 0 || idx >= NNAME) return E_NOENT;
    strlcpy(d->name, names[idx], sizeof d->name); d->size = 0; d->type = KT_FILE; return 0;
}
static const char stch[] = "?RSBZ";

static char *p_snapshot(const char *rel, usize *len){
    usize cap = !strcmp(rel + 1, "tasks") ? 128 + task_cap * 80 : !strcmp(rel + 1, "procs") ? 128 + proc_cap * 112 : 8192;
    char *b = kmalloc(cap); if (!b) return 0;
    usize o = 0; const char *nm = rel + 1;
#define OUT(...) do { if (o < cap) { i32 z = ksnprintf(b + o, cap - o, __VA_ARGS__); o = z >= (i32)(cap - o) ? cap - 1 : o + (usize)z; } } while (0)
    if (!strcmp(nm, "version")) OUT("Pebble 0.2 (preemptive, single core)\n");
    else if (!strcmp(nm, "uptime")) { u64 ms = uptime_ms(); OUT("%lu.%03lu\n", (u64)(ms / 1000), (u64)(ms % 1000)); }
    else if (!strcmp(nm, "cpu")) {
        char v[13], br[49]; arch_cpu_identify(v, br);
        const char *bp = br; while (*bp == ' ') bp++;
        OUT("vendor %s\nbrand %s\nclock_khz %lu\nctx_switches %lu\nsyscalls %lu\nirqs %lu\nticks %lu\n",
            v, bp, (u64)clock_khz, (u64)ctx_switches, (u64)sys_calls, (u64)irq_count, (u64)tick_count);
    } else if (!strcmp(nm, "mem")) {
        usize u, f, bl; heap_stats(&u, &f, &bl);
        OUT("heap_total %lu\nheap_used %lu\nheap_free %lu\nheap_blocks %lu\n", (u64)(u + f), (u64)u, (u64)f, (u64)bl);
    } else if (!strcmp(nm, "tasks")) {
        OUT("clock_ticks %lu khz %lu\n", (u64)(clock_counter() - boot_ticks), (u64)clock_khz);
        OUT("TID PID S CYCLES NAME\n");
        for (usize i = 0; i < task_cap; i++) {
            struct task *t = tasks[i]; if (!t || t->state == T_FREE) continue;
            OUT("%d %d %c %lu %s\n", t->tid, t->proc ? t->proc->pid : 0, stch[t->state], (u64)t->cycles, t->name);
        }
    } else if (!strcmp(nm, "procs")) {
        OUT("PID PPID PGID TTY THR S UPTIME_MS NAME\n");
        for (usize i = 0; i < proc_cap; i++) {
            struct proc *p = procs[i]; if (!p || p->state == P_FREE) continue;
            OUT("%d %d %d %d %d %c %lu %s\n", p->pid, p->ppid, p->pgid, p->term, p->nthreads, p->state == P_ZOMBIE ? 'Z' : 'R',
                (u64)((clock_counter() - p->start_ticks) / clock_khz), p->name);
        }
    } else if (!strcmp(nm, "mounts")) { u32 fr, tot; slab_space(&fr, &tot);
        OUT("/ slabfs rw total_kib %u free_kib %u\n/tmp ramfs rw\n/proc procfs ro\n/dev devfs ro\n", tot / 2, fr / 2); }
    else if (!strcmp(nm, "disks")) {
        OUT("ID PRESENT MODEL SECTOR_COUNT SIZE_BYTES ROOT\n");
        for (i32 i=0;i<BLOCK_MAX;i++) OUT("%d %d %s %u %lu %d\n",i,block_devs[i].present,block_devs[i].model,block_devs[i].sectors,(u64)((u64)block_devs[i].sectors*512),block_devs[i].root);
    } else if (!strcmp(nm, "partitions")) {
        OUT("DISK PART TYPE BOOT START SECTOR_COUNT\n");
        for(i32 i=0;i<BLOCK_MAX;i++)for(i32 p=0;p<PART_MAX;p++)if(block_devs[i].part[p].present){struct block_part *q=&block_devs[i].part[p];OUT("%d %d %02x %d %u %u\n",i,p+1,q->type,q->bootable,q->start,q->count);}
    }
    else if (!strcmp(nm, "log")) { usize n = klog_len; if (n > cap - 1) n = cap - 1; memcpy(b, klog_buf + klog_len - n, n); o = n; }
    else if (!strcmp(nm, "crash")) OUT("%s", crash_buf[0] ? crash_buf : "(none)\n");
    *len = o; return b;
#undef OUT
}
const struct fsops proc_ops = { .lookup = p_lookup, .readdir = p_readdir, .snapshot = p_snapshot };
