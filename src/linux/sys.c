#include "linux.h"
/* Trap loop, processes/threads, memory and time. */
#define TIDBASE 100000 /* non-leader thread ids must not collide with pids */
void user_enter(struct regs *r, u64 *pml4);
void isr_dispatch(struct regs *r);

static void wrmsr(u32 m, u64 v) { __asm__ volatile("wrmsr" ::"c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
struct lx *lx_new(void) {
    struct lx *l = kcalloc(1, sizeof *l);
    if (l) l->restart = -1;
    if (l) *(u16 *)l->fx = 0x37F, *(u32 *)(l->fx + 24) = 0x1F80; /* FCW, MXCSR */
    return l;
}
void lx_main(void *arg) {
    struct lx *l = cur->lx = arg;
    interrupts_disable();
    for (;;) {
        lx_deliver(l);
        wrmsr(0xC0000100, l->fs);
        __asm__ volatile("fxrstor64 %0" ::"m"(l->fx));
        user_enter(&l->r, cur->proc->mm->pml4);
        __asm__ volatile("fxsave64 %0" : "=m"(l->fx));
        u64 cr2;
        __asm__ volatile("mov %%cr2,%0" : "=r"(cr2));
        if (l->r.vec == 128) {
            sys_calls++;
            const u64 a[6] = {l->r.rdi, l->r.rsi, l->r.rdx, l->r.r10, l->r.r8, l->r.r9};
            long nr = (long)l->r.rax;
            l->r.rax = (u64)lx_syscall(l, nr, a);
            if ((long)l->r.rax == E_INTR && (nr == 0 || nr == 19 || nr == 61)) l->restart = nr;
        } else if (l->r.vec != 14 || !mm_fault(cur->proc->mm, cr2)) isr_dispatch(&l->r); /* IRQ or fatal fault */
    }
}
static void args_free(struct args *a) {
    kfree(a->argv);
    kfree(a->buf);
}
#define ARG_BYTES (128 << 10)
#define ARG_MAX_N 8192
static int args_get(struct args *a, u64 argv, u64 envp) {
    *a = (struct args){.argv = kmalloc(ARG_MAX_N * sizeof(char *)), .buf = kmalloc(ARG_BYTES)};
    if (!a->argv || !a->buf) return E_NOMEM;
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {
        u64 v = pass ? envp : argv, p;
        if (pass) a->argc = n, a->argv[n++] = 0, a->envp = a->argv + n;
        for (; v; v += 8, n++) {
            if (cin(&p, v, 8)) return E_FAULT;
            if (!p) break;
            if (n >= ARG_MAX_N - 2 || a->len >= ARG_BYTES) return -7; /* E2BIG */
            int l = cstr(a->buf + a->len, p, ARG_BYTES - a->len);
            if (l < 0) return l;
            a->argv[n] = a->buf + a->len;
            a->len += (usize)l + 1;
        }
    }
    a->envc = n - a->argc - 1;
    a->argv[n] = 0;
    return 0;
}
static long do_exec(struct lx *l, u64 upath, u64 argv, u64 envp) {
    struct proc *p = cur->proc;
    struct args a;
    struct mm *m;
    struct regs r;
    char raw[KPATH_MAX], path[KPATH_MAX];
    int e = cstr(raw, upath, sizeof raw);
    if (e < 0) return e;
    if (!strcmp(raw, "/bin/sh") && !lx_walk("/", "/usr/bin/sh", 1, path)) {
        struct vnode vn;
        if (!vfs_stat(path, &vn)) strlcpy(raw, path, sizeof raw);
    }
    if ((e = lx_walk(p->cwd, raw, 1, path))) return e;
    e = args_get(&a, argv, envp);
    if (!e) e = lx_load(path, &a, &m, &r);
    if (e == 1) { /* native Pebble program: run it as a child and take over its exit status */
        struct spawn sp = {.path = path, .name = a.argc ? a.argv[0] : path, .argc = a.argc, .argv = a.argv, .pgid = p->pgid};
        int pid = proc_spawn(&sp), st = 126;
        args_free(&a);
        if (pid < 0) return pid;
        proc_wait(pid, &st, 0);
        proc_exit(st);
    }
    args_free(&a);
    if (e) return e;
    proc_kill_others();
    struct mm *old = p->mm;
    p->mm = m;
    wake(old); /* releases a vfork parent */
    mm_put(old);
    for (int i = 0; i < NFD; i++)
        if (p->cloexec >> i & 1) io_close(i);
    p->cloexec = 0;
    const char *b = path;
    for (const char *q = path; *q; q++)
        if (*q == '/') b = q + 1;
    strlcpy(p->name, b, sizeof p->name);
    l->r = r;
    l->fs = l->ctid = 0;
    for (int i = 0; i < 64; i++) /* caught signals revert to default; ignored ones stay ignored */
        if (p->act[i][0] != 1) memset(p->act[i], 0, sizeof p->act[i]);
    p->sigpend = 0;
    return 0; /* becomes rax of the new image */
}
static long do_clone(struct lx *l, u64 flags, u64 sp, u64 ptid, u64 ctid, u64 tls) {
    struct proc *p = cur->proc;
    struct lx *c = kmalloc(sizeof *c);
    if (!c) return E_NOMEM;
    *c = *l;
    c->r.rax = 0;
    if (sp) c->r.rsp = sp;
    if ((flags & 0x80000) && tls < UHI) c->fs = tls; /* SETTLS */
    c->ctid = (flags & 0x200000) ? ctid : 0;         /* CHILD_CLEARTID */
    int id, shared = (flags & 0x4000) != 0;          /* VFORK */
    struct mm *m = p->mm;
    if (flags & 0x10000) { /* THREAD */
        id = thread_create(lx_main, c);
        if (id < 0) return kfree(c), id;
        c->tid = id = id + TIDBASE;
    } else {
        if (shared) m->ref++;
        else if (!(m = mm_fork(m))) return kfree(c), E_NOMEM;
        id = proc_fork(m, c);
        if (id < 0) return mm_put(m), kfree(c), id;
        c->tid = id;
    }
    if (flags & 0x100000) cout(ptid, &id, 4);           /* PARENT_SETTID */
    if (flags & 0x1000000) mm_copy(m, ctid, &id, 4, 1); /* CHILD_SETTID */
    if (shared && !(flags & 0x10000))
        for (struct proc *q = proc_by_pid(id); q && q->pid == id && q->state == P_RUN && q->mm == m;) block_on(m);
    return id;
}
static long do_wait(int pid, u64 ustatus, int options) {
    struct proc *me = cur->proc;
    for (;;) {
        int kids = 0;
        for (usize i = 1; i < proc_cap; i++) {
            struct proc *p = procs[i];
            if (!p || p->state == P_FREE || p->ppid != me->pid) continue;
            if ((pid > 0 && p->pid != pid) || (pid == 0 && p->pgid != me->pgid) || (pid < -1 && p->pgid != -pid)) continue;
            kids++;
            if (p->state != P_ZOMBIE) continue;
            int id = p->pid, code, r = proc_wait(id, &code, 1);
            if (r <= 0) continue;
            /* Pebble records signal deaths as 128+sig */
            int st = code == 130 || code == 134 || code == 137 || code == 139 || code == 141 || code == 143 ? code - 128 : (code & 255) << 8;
            if (ustatus && cout(ustatus, &st, 4)) return E_FAULT;
            return id;
        }
        if (!kids) return -10; /* ECHILD */
        if (options & 1) return 0;
        if (lx_pending()) return E_INTR;
        block_on(me);
    }
}
static long do_mmap(u64 addr, u64 len, int prot, int flags, int fd, u64 off) {
    struct mm *m = cur->proc->mm;
    struct fobj *f = 0;
    if (!len || len > UHI / 4) return len ? E_NOMEM : E_INVAL;
    len = PG_UP(len);
    if (!(flags & 0x20)) { /* file mapping: a private copy */
        f = fd >= 0 && fd < NFD ? cur->proc->fd[fd] : 0;
        if (!f) return E_BADF;
        if (f->type != F_FILE || ((flags & 1) && (prot & 2))) return E_NODEV; /* no shared write-back */
    }
    if (flags & 0x10) { /* MAP_FIXED */
        if ((addr & (UPAGE - 1)) || mm_unmap(m, addr, addr + len)) return E_INVAL;
    } else addr = m->next, m->next += len + UPAGE;
    int r = mm_map(m, addr, addr + len);
    if (!r && f) r = mm_load(m, addr, &f->vn, off, len);
    return r ? r : (long)addr;
}
static long do_brk(u64 want) {
    struct mm *m = cur->proc->mm;
    if (want >= m->brk0 && want < m->brk0 + (1UL << 32)) {
        u64 a = PG_UP(m->brk), b = PG_UP(want);
        if (b > a ? !mm_map(m, a, b) : b == a || !mm_unmap(m, b, a)) m->brk = want;
    }
    return (long)m->brk;
}
static long do_futex(u64 ua, int op, u32 val, u64 uts) {
    u8 *k = mm_page(cur->proc->mm, ua);
    if (!k || (ua & 3)) return E_FAULT;
    op &= 0x7F;
    if (op == 1 || op == 10) return wake(k), (long)val; /* WAKE: spurious wakeups are permitted */
    if (op != 0 && op != 9) return E_NOSYS;
    if (*(volatile u32 *)k != val) return E_AGAIN;
    if (!uts) return block_on(k), 0;
    u64 ts[2];
    if (cin(ts, uts, 16)) return E_FAULT;
    u64 ms = ts[0] * 1000 + ts[1] / 1000000, now = uptime_ms();
    if (op == 9) { /* WAIT_BITSET: absolute deadline */
        u64 base = unix_time() * 1000;
        ms = ts[0] > 1000000000 ? (ms > base ? ms - base : 0) : (ms > now ? ms - now : 0);
    }
    while (*(volatile u32 *)k == val && uptime_ms() < now + ms) sleep_ns(1000000);
    return *(volatile u32 *)k == val ? E_TIMEDOUT : 0;
}
static void now_ts(int clock, u64 ts[2]) {
    u64 ms = uptime_ms();
    ts[0] = clock == 0 || clock == 5 ? unix_time() : ms / 1000;
    ts[1] = ms % 1000 * 1000000;
}
static long do_sleep(u64 ureq, int absolute, int clock) {
    u64 t[2], n[2] = {0, 0};
    if (cin(t, ureq, 16)) return E_FAULT;
    if (absolute) now_ts(clock, n);
    long long ns = (long long)(t[0] - n[0]) * 1000000000 + (long long)(t[1] - n[1]);
    for (u64 end = uptime_ms() + (ns > 0 ? (u64)ns / 1000000 : 0); ns > 0;) { /* slices, so signals interrupt */
        if (lx_pending()) return E_INTR;
        u64 left = (u64)ns < 10000000 ? (u64)ns : 10000000;
        sleep_ns(left);
        ns = uptime_ms() < end ? (long long)(end - uptime_ms()) * 1000000 : 0;
    }
    return 0;
}
static long put(u64 u, const void *k, usize n) { return cout(u, k, n) ? E_FAULT : 0; }

long lx_syscall(struct lx *l, long nr, const u64 a[6]) {
    struct proc *p = cur->proc;
    int handled = 1;
    long r = lx_file(nr, a, &handled);
    if (handled) return r;
    switch (nr) {
    case 9: return do_mmap(a[0], a[1], (int)a[2], (int)a[3], (int)a[4], a[5]);
    case 10: return 0; /* mprotect: all user pages stay RWX */
    case 11: return mm_unmap(p->mm, PG_DN(a[0]), PG_UP(a[0] + a[1]));
    case 12: return do_brk(a[0]);
    case 13: return lx_sigaction((int)a[0], a[1], a[2]);
    case 14: return lx_sigmask(l, (int)a[0], a[1], a[2]);
    case 15: return lx_sigreturn(l);
    case 127: {
        u64 s = p->sigpend >> 1;
        return put(a[0], &s, 8);
    }
    case 130: /* rt_sigsuspend */
        lx_tmpmask(a[0]);
        while (!lx_pending()) block_on(p);
        return E_INTR;
    case 24: schedule(); return 0;
    case 25: return E_NOMEM; /* mremap: libc falls back to malloc+copy */
    case 28:
        if (a[2] == 4 && a[0] >= ULO && a[0] < UHI && a[1] <= UHI - a[0]) mm_drop(p->mm, PG_DN(a[0]), PG_UP(a[0] + a[1]));
        return 0;
    case 35: return do_sleep(a[0], 0, 1);
    case 26:
    case 37:
    case 38:
    case 105:
    case 106:
    case 113:
    case 114:
    case 116:
    case 117:
    case 119:
    case 122:
    case 123:
    case 131:
    case 157:
    case 160:
    case 162: return 0;
    case 39: return p->pid;
    case 56: return do_clone(l, a[0], a[1], a[2], a[3], a[4]);
    case 57: return do_clone(l, 17, 0, 0, 0, 0);
    case 58: return do_clone(l, 0x4100 | 17, 0, 0, 0, 0);
    case 59: return do_exec(l, a[0], a[1], a[2]);
    case 60:
    case 231:
        if (nr == 60 && p->nthreads > 1) {
            u32 zero = 0;
            u8 *k = l->ctid ? mm_page(p->mm, l->ctid) : 0;
            if (k) cout(l->ctid, &zero, 4), wake(k);
            task_exit((int)a[0] & 255);
        }
        proc_exit((int)a[0] & 255);
    case 61: return do_wait((int)a[0], a[1], (int)a[2]);
    case 62: return lx_kill((int)a[0], (int)a[1]);
    case 200: return lx_kill(p->pid, (int)a[1]);
    case 234: return lx_kill((int)a[0], (int)a[2]);
    case 63: {
        char u[6][65] = {"Linux", "pebble", "6.1.0-pebble", "#1", "x86_64", "(none)"};
        return put(a[0], u, sizeof u);
    }
    case 96: {
        u64 t[2];
        now_ts(0, t);
        t[1] /= 1000;
        return a[0] ? put(a[0], t, 16) : 0;
    }
    case 97:
    case 302: { /* getrlimit, prlimit64 */
        u64 res = nr == 97 ? a[0] : a[1], out = nr == 97 ? a[1] : a[3], lim[2] = {~0UL, ~0UL};
        if (res == 3) lim[0] = 8 << 20;
        if (res == 7) lim[0] = lim[1] = NFD;
        return out ? put(out, lim, 16) : 0;
    }
    case 98:
    case 100: { /* getrusage, times: no accounting */
        u8 z[144] = {0};
        if (nr == 100) return a[0] && cout(a[0], z, 32) ? E_FAULT : (long)(uptime_ms() / 10);
        return put(a[1], z, sizeof z);
    }
    case 99: { /* sysinfo */
        u64 s[14] = {uptime_ms() / 1000};
        frames_stat(&s[4], &s[5]);
        ((u32 *)s)[26] = 1; /* mem_unit */
        return put(a[0], s, 112);
    }
    case 102:
    case 104:
    case 107:
    case 108: return 0; /* uid/gid: root */
    case 115: return 0;
    case 118:
    case 120: { /* getresuid, getresgid */ u32 root = 0; return put(a[0], &root, 4) || put(a[1], &root, 4) || put(a[2], &root, 4) ? E_FAULT : 0;
    }
    case 109: {
        struct proc *q = a[0] ? proc_by_pid((int)a[0]) : p;
        if (!q) return E_SRCH;
        q->pgid = a[1] ? (int)a[1] : q->pid;
        return 0;
    }
    case 110: return p->ppid;
    case 111: return p->pgid;
    case 112: return p->pgid = p->pid;
    case 121: {
        struct proc *q = a[0] ? proc_by_pid((int)a[0]) : p;
        return q ? q->pgid : E_SRCH;
    }
    case 158:                                                                /* arch_prctl: SET_FS / GET_FS */
        if (a[0] == 0x1002) return a[1] < UHI ? (l->fs = a[1], 0) : E_INVAL; /* WRMSR would fault */
        if (a[0] == 0x1003) return put(a[1], &l->fs, 8);
        return E_INVAL;
    case 186: return l->tid;
    case 201: {
        u64 t = unix_time();
        return a[0] && cout(a[0], &t, 8) ? E_FAULT : (long)t;
    }
    case 202: return do_futex(a[0], (int)a[1], (u32)a[2], a[3]);
    case 204: {
        u64 mask = 1;
        return cout(a[2], &mask, 8) ? E_FAULT : 8;
    }
    case 218: return l->ctid = a[0], l->tid;
    case 228:
    case 229: {
        u64 t[2] = {0, 1000000};
        if (nr == 228) now_ts((int)a[0], t);
        return a[1] ? put(a[1], t, 16) : 0;
    }
    case 230: return do_sleep(a[2], a[1] & 1, (int)a[0]);
    case 273: return 0; /* set_robust_list */
    case 318: {         /* getrandom: NOT cryptographically secure */
        static u64 s;
        for (u64 i = 0; i < a[1]; i++) {
            s ^= s ? 0 : clock_counter();
            s ^= s << 13, s ^= s >> 7, s ^= s << 17;
            u8 c = (u8)s;
            if (cout(a[0] + i, &c, 1)) return E_FAULT;
        }
        return (long)a[1];
    }
    /* quietly unsupported: callers have fallbacks (statx, rseq, clone3, sockets, copy_file_range ...) */
    case 40:
    case 41:
    case 42:
    case 53:
    case 213:
    case 253:
    case 283:
    case 290:
    case 291:
    case 294:
    case 319:
    case 326:
    case 332:
    case 334:
    case 435:
    case 436:
    case 441: return E_NOSYS;
    }
    static u64 seen[8]; /* report each missing call once: this is the porting to-do list */
    if (nr >= 0 && nr < 512 && !(seen[nr / 64] >> (nr % 64) & 1)) {
        seen[nr / 64] |= 1UL << (nr % 64);
        klog("linux: %s: syscall %d not implemented\n", p->name, (int)nr);
    }
    return E_NOSYS;
}
