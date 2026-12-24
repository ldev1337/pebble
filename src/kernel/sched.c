#include "../linux/linux.h"
/* Preemptive RR scheduler (kernel critical sections, preemptible users; clock tick accounting). */
struct task **tasks;
usize task_cap;
struct proc **procs;
usize proc_cap;
struct task *cur;
static struct task idle;
static struct proc kernel_proc;
u64 clock_khz = 2000000, boot_ticks, ctx_switches, sys_calls;
static u32 next_tid = 1, next_pid = 1;
static int need_reap;
static struct task *rq_h, **rq_t = &rq_h, *sleep_h;
static u64 slice_start, clock_khz_mul;
#define CANARY 0xC0FFEE5AFEC0DEULL
static int do_kill(struct proc *p, int code);
#define WBUCKETS 16
#define WIDX(c) (((uptr)(c) >> 4) & (WBUCKETS - 1))
static struct task *wq[WBUCKETS];

/* registries are arrays of heap pointers, doubled on demand; slot() returns a reusable/new entry or
 * 0 */
static void *grow(void *a, usize *cap, usize init) {
    usize n = *cap ? *cap * 2 : init;
    void *p = krealloc(a, n * sizeof(void *));
    if (!p) return 0;
    memset((void **)p + *cap, 0, (n - *cap) * sizeof(void *));
    *cap = n;
    return p;
}
#define SLOT(arr, cap, init, reusable)                                                                                                                                                                                                                        \
    for (;;) {                                                                                                                                                                                                                                                \
        for (usize i = 1; i < cap; i++) {                                                                                                                                                                                                                     \
            if (!arr[i]) return arr[i] = kcalloc(1, sizeof *arr[i]);                                                                                                                                                                                          \
            if (reusable(arr[i])) return arr[i];                                                                                                                                                                                                              \
        }                                                                                                                                                                                                                                                     \
        void *g = grow(arr, &cap, init);                                                                                                                                                                                                                      \
        if (!g) return 0;                                                                                                                                                                                                                                     \
        arr = g;                                                                                                                                                                                                                                              \
    }
static int proc_referenced(struct proc *p) {
    for (usize i = 0; i < task_cap; i++)
        if (tasks[i] && tasks[i]->state != T_FREE && (tasks[i]->proc == p || tasks[i]->wait_proc == p)) return 1;
    return 0;
}
#define TASK_REUSE(t) ((t)->state == T_FREE)
#define PROC_REUSE(p) ((p)->state == P_FREE && !proc_referenced(p))
static struct task *task_slot(void) { SLOT(tasks, task_cap, 16, TASK_REUSE) }
static struct proc *proc_slot(void) { SLOT(procs, proc_cap, 8, PROC_REUSE) }
/* Fast internal push for wake() and schedule() where t is known valid & unqueued */
static inline void rq_push_fast(struct task *t) {
    t->queued = 1;
    t->rq_next = 0;
    *rq_t = t;
    rq_t = &t->rq_next;
}
/* Safe public push */
static inline void rq_push(struct task *t) {
    if (__builtin_expect(!t || !t->tid || t->queued, 0)) return;
    rq_push_fast(t);
}
static void rq_remove(struct task *t) {
    if (!t->queued) return;
    struct task **pp = &rq_h;
    while (*pp && *pp != t) pp = &(*pp)->rq_next;
    if (*pp) {
        if (rq_t == &t->rq_next) rq_t = pp;
        *pp = t->rq_next;
    }
    t->queued = 0;
    t->rq_next = 0;
}
static void sleep_del(struct task *t) {
    struct task **pp = &sleep_h;
    while (*pp && *pp != t) pp = &(*pp)->rq_next;
    if (*pp) *pp = t->rq_next;
    t->rq_next = 0;
}

u64 uptime_ms(void) { return (u64)(((__uint128_t)(clock_counter() - boot_ticks) * clock_khz_mul) >> 84); }
void sched_init(void) {
    clock_khz_mul = ((1ULL << 63) / clock_khz) << 21;
    task_cap = proc_cap = 0;
    tasks = 0;
    procs = 0;
    if (!(tasks = grow(0, &task_cap, 16)) || !(procs = grow(0, &proc_cap, 8))) panic("scheduler registry allocation failed");
    tasks[0] = cur = &idle;
    procs[0] = &kernel_proc;
    boot_ticks = slice_start = clock_counter();
    idle.state = T_RUN;
    idle.proc = &kernel_proc;
    strlcpy(idle.name, "idle", 16);
    kernel_proc = (struct proc){.state = P_RUN, .nthreads = 1, .start_ticks = boot_ticks, .name = "kernel", .cwd = "/"};
}
int sched_load(void) {
    static u64 pi, pt;
    u64 now = clock_counter(), i = idle.cycles + (cur == &idle ? now - slice_start : 0), t = now - boot_ticks;
    u64 di = i - pi, dt = t - pt;
    pi = i;
    pt = t;
    int busy = dt ? (int)(100 - di * 100 / dt) : 0;
    return busy < 0 ? 0 : busy > 100 ? 100 : busy;
}

static void task_clear(struct task *t) {
    rq_remove(t);
    for (usize i = 0; i < task_cap; i++)
        if (tasks[i] && tasks[i]->joiner == t) tasks[i]->joiner = 0;
    for (usize i = 0; i < proc_cap; i++)
        if (procs[i] && procs[i]->waiter == t) procs[i]->waiter = 0;
    if (t->stack) kfree(t->stack);
    memset(t, 0, sizeof *t);
}
static void reap(void) {
    if (!need_reap) return;
    need_reap = 0;
    for (usize i = 1; i < task_cap; i++) {
        struct task *t = tasks[i];
        if (!t) continue;
        if (t->state != T_ZOMBIE) continue;
        if (t == cur) {
            need_reap = 1;
            continue;
        }
        if (t->proc->state == P_FREE) task_clear(t);
        else if (t->stack) {
            kfree(t->stack);
            t->stack = 0;
        }
    }
}

void schedule(void) {
    u64 now = clock_counter();
    struct task *old = cur;
    old->cycles += now - slice_start;
    slice_start = now;
    while (sleep_h && now >= sleep_h->wake_ticks) {
        struct task *t = sleep_h;
        sleep_h = t->rq_next;
        t->rq_next = 0;
        t->state = T_RUN;
        rq_push(t);
    }
    if (old->stack && *(u64 *)old->stack != CANARY && old->state != T_ZOMBIE) {
        klog("stack overflow in %s (tid %d): killing\n", old->name, old->tid);
        if (old->proc->pid > 0) do_kill(old->proc, 139);
    }
    struct task *nx = 0;
    while (rq_h) {
        struct task *t = rq_h;
        if (!(rq_h = t->rq_next)) rq_t = &rq_h;
        t->queued = 0;
        t->rq_next = 0;
        if (__builtin_expect(t->state == T_RUN, 1)) {
            nx = t;
            break;
        }
    }
    if (!nx) nx = (old != &idle && old->state == T_RUN) ? old : &idle;
    if (nx == old) return;
    if (old != &idle && old->state == T_RUN) rq_push_fast(old);
    cur = nx;
    ctx_switches++;
    arch_context_switch(&old->saved_sp, nx->saved_sp);
    reap();
}

void block_on(const void *chan) {
    cur->chan = chan;
    cur->state = T_BLOCK;
    struct task **b = &wq[WIDX(chan)];
    cur->rq_next = *b;
    *b = cur;
    schedule();
}
void wake(const void *chan) {
    struct task **pp = &wq[WIDX(chan)], *t;
    while ((t = *pp)) {
        if (t->chan == chan) {
            *pp = t->rq_next;
            t->state = T_RUN;
            rq_push_fast(t);
        } else pp = &t->rq_next;
    }
}
/* deadline in TSC ticks; split so ns * khz cannot overflow. Wake latency = timer period (1 ms). */
void sleep_ns(u64 ns) {
    if (!ns) {
        schedule();
        return;
    }
    u64 w = clock_counter() + ns / 1000000 * clock_khz + ns % 1000000 * clock_khz / 1000000;
    cur->wake_ticks = w;
    cur->state = T_SLEEP;
    struct task **pp = &sleep_h;
    while (*pp && (*pp)->wake_ticks <= w) pp = &(*pp)->rq_next;
    cur->rq_next = *pp;
    *pp = cur;
    schedule();
}

static void task_boot(void) {
    reap();
    if (cur->user) interrupts_enable();
    cur->fn(cur->arg);
    interrupts_disable();
    task_exit(0);
}
static struct task *task_new(struct proc *p, void (*fn)(void *), void *arg, int user, const char *name, int *err) {
    if (next_tid > INT32_MAX) {
        *err = E_NOSPC;
        return 0;
    }
    struct task *t = task_slot();
    if (!t) {
        *err = E_NOMEM;
        return 0;
    }
    usize sz = user ? p->stack : STACK_KERN;
    u8 *stk = kmalloc(sz);
    if (!stk) {
        *err = E_NOMEM;
        return 0;
    }
    memset(t, 0, sizeof *t);
    t->tid = (int)next_tid++;
    t->user = user;
    t->stack = stk;
    t->fn = fn;
    t->arg = arg;
    t->proc = p;
    strlcpy(t->name, name, 16);
    *(u64 *)stk = CANARY;
    arch_context_init(&t->saved_sp, (uptr)stk + sz, task_boot);
    p->nthreads++;
    t->state = T_RUN;
    rq_push(t);
    *err = 0;
    return t;
}

struct proc *proc_by_pid(int pid);
static void proc_free(struct proc *p) {
    for (usize i = 1; i < task_cap; i++)
        if (tasks[i] && tasks[i]->proc == p && tasks[i]->state != T_FREE && tasks[i] != cur) task_clear(tasks[i]);
    memset(p, 0, sizeof *p);
    need_reap++;
}
static void proc_finish(struct proc *p, int code) {
    for (int i = 0; i < NFD; i++)
        if (p->fd[i]) {
            fo_put(p->fd[i]);
            p->fd[i] = 0;
        }
    if (p->argblk) kfree(p->argblk);
    if (p->image) kfree(p->image);
    p->argblk = p->image = 0;
    if (p->mm) {
        wake(p->mm); /* vfork parent */
        mm_put(p->mm);
        p->mm = 0;
    }
    p->state = P_ZOMBIE;
    p->status = code;
    for (usize i = 1; i < proc_cap; i++)
        if (procs[i] && procs[i]->state != P_FREE && procs[i]->ppid == p->pid) {
            procs[i]->ppid = 0;
            if (procs[i]->state == P_ZOMBIE) proc_free(procs[i]);
        }
    wake(p);
    struct proc *parent = proc_by_pid(p->ppid);
    if (parent) {
        if (parent->act[17][0] > 1) parent->sigpend |= 1UL << 17; /* SIGCHLD */
        wake(parent);                                             /* wait for any child */
    }
    if (!p->ppid) proc_free(p);
}
static void task_retire(struct task *t, int code) {
    if (t->state == T_SLEEP) sleep_del(t);
    if (t->state == T_BLOCK) { /* unlink, or a reused slot corrupts the wait chain */
        struct task **pp = &wq[WIDX(t->chan)];
        while (*pp && *pp != t) pp = &(*pp)->rq_next;
        if (*pp) *pp = t->rq_next;
    }
    kfree(t->lx);
    t->lx = 0;
    t->state = T_ZOMBIE;
    t->exit_code = code;
    need_reap++;
    wake(t);
    if (--t->proc->nthreads == 0) proc_finish(t->proc, code);
}
void task_exit(int code) {
    task_retire(cur, code);
    schedule();
    for (;;);
}
void proc_exit(int code) {
    do_kill(cur->proc, code);
    schedule();
    for (;;);
}

struct proc *proc_by_pid(int pid) {
    for (usize i = 0; i < proc_cap; i++)
        if (procs[i] && procs[i]->state != P_FREE && procs[i]->pid == pid) return procs[i];
    return 0;
}
static int do_kill(struct proc *p, int code) {
    int self = 0;
    for (usize i = 1; i < task_cap; i++) {
        struct task *t = tasks[i];
        if (!t) continue;
        if (t->proc != p || t->state == T_ZOMBIE || t->state == T_FREE) continue;
        if (t == cur) self = 1;
        else task_retire(t, code);
    }
    if (self) task_retire(cur, code);
    return self;
}
int proc_kill_pid(int pid, int code) {
    struct proc *p = proc_by_pid(pid);
    if (!p || p->state != P_RUN || p->pid <= 0) return E_SRCH;
    if (do_kill(p, code)) schedule();
    return 0;
}
int proc_kill_pgid(int pgid, int code) {
    int n = 0, self = 0;
    for (usize i = 1; i < proc_cap; i++)
        if (procs[i] && procs[i]->state == P_RUN && procs[i]->pgid == pgid && procs[i]->pid > 0) {
            self |= do_kill(procs[i], code);
            n++;
        }
    if (self) schedule();
    return n;
}

static void kproc_main(void *arg) {
    struct proc *p = arg;
    proc_exit(p->kfn(p->argc, p->argv));
}

int proc_spawn(const struct spawn *sp) {
    struct proc *par = cur->proc;
    if (next_pid > INT32_MAX) return E_NOSPC;
    struct proc *p = proc_slot();
    if (!p) return E_NOMEM;
    u8 *img = 0;
    usize stk = 0;
    u64 entry = 0;
    struct mm *mm = 0;
    struct lx *lx = 0;
    if (sp->path) {
        static char *env[] = {"PATH=/usr/local/bin:/usr/bin:/bin:/os/prog", "HOME=/home", "USER=root", "TERM=linux", "PAGER=cat", 0};
        struct args a = {.argv = sp->argv, .argc = sp->argc, .envp = env, .envc = 5};
        struct regs regs;
        int r = lx_load(sp->path, &a, &mm, &regs);
        if (r == 1) r = arch_elf_load(sp->path, &img, &stk, &entry);
        else if (!r) {
            if (!(lx = lx_new())) return mm_put(mm), E_NOMEM;
            lx->r = regs;
        }
        if (r) return r;
    }
    memset(p, 0, sizeof *p);
    p->mm = mm;
    p->umask = par->mm ? par->umask : 022;
    p->pid = (int)next_pid++;
    p->ppid = par->pid;
    p->pgid = sp->pgid ? sp->pgid : p->pid;
    p->spawn_pgid = sp->pgid;
    p->term = par->term;
    p->image = img;
    p->entry = entry;
    p->stack = stk < STACK_MIN ? STACK_MIN : (stk + 15) & ~15UL;
    p->kfn = sp->kfn;
    strlcpy(p->cwd, par->cwd, sizeof p->cwd);
    strlcpy(p->name, sp->name, sizeof p->name);
    p->start_ticks = clock_counter();
    p->argc = sp->argc;
    usize need = (usize)(sp->argc + 1) * sizeof(char *);
    for (int i = 0; i < sp->argc; i++) need += strlen(sp->argv[i]) + 1;
    if (!(p->argblk = kmalloc(need))) {
        if (img) kfree(img);
        mm_put(mm);
        kfree(lx);
        memset(p, 0, sizeof *p);
        return E_NOMEM;
    }
    p->argv = p->argblk;
    char *s = (char *)(p->argv + sp->argc + 1);
    for (int i = 0; i < sp->argc; i++) {
        p->argv[i] = s;
        usize l = strlen(sp->argv[i]) + 1;
        memcpy(s, sp->argv[i], l);
        s += l;
    }
    p->argv[sp->argc] = 0;
    for (int i = 0; i < 3; i++) {
        struct fobj *f = sp->io[i] ? sp->io[i] : par->fd[i];
        if (f) p->fd[i] = fo_ref(f);
    }
    if (p->fd[0] && p->fd[0]->type == F_TTY) p->term = p->fd[0]->term;
    p->state = P_RUN;
    int err = 0;
    if (lx) {
        lx->tid = p->pid;
        if (!par->mm) lx_tty_reset(p->term);
    }
    if (!(lx ? task_new(p, lx_main, lx, 0, sp->name, &err) : task_new(p, sp->path ? api_proc_main : kproc_main, p, sp->path != 0, sp->name, &err))) {
        kfree(lx);
        p->ppid = 0;
        p->nthreads = 0;
        proc_finish(p, 1);
        return err;
    }
    return p->pid;
}
int proc_fork(struct mm *mm, struct lx *lx) {
    struct proc *par = cur->proc, *p;
    if (next_pid > INT32_MAX || !(p = proc_slot())) return E_NOMEM;
    *p = *par;
    p->pid = (int)next_pid++;
    p->ppid = par->pid;
    p->nthreads = 0;
    p->mm = mm;
    p->image = 0;
    p->argblk = p->argv = 0;
    p->argc = 0;
    p->waiter = 0;
    p->sigpend = 0;
    p->start_ticks = clock_counter();
    int err = 0;
    if (!task_new(p, lx_main, lx, 0, p->name, &err)) return p->state = P_FREE, err;
    for (int i = 0; i < NFD; i++)
        if (p->fd[i]) fo_ref(p->fd[i]);
    return p->pid;
}
void proc_kill_others(void) { /* execve: only the calling thread survives */
    for (usize i = 1; i < task_cap; i++) {
        struct task *t = tasks[i];
        if (t && t != cur && t->proc == cur->proc && t->state != T_ZOMBIE && t->state != T_FREE) task_retire(t, 0);
    }
}
int proc_wait(int pid, int *status, int nohang) {
    struct proc *p = proc_by_pid(pid);
    if (!p || p->ppid != cur->proc->pid || (p->waiter && p->waiter != cur)) return E_SRCH;
    if (p->state != P_ZOMBIE && nohang) return 0;
    p->waiter = cur;
    cur->wait_proc = p;
    while (p->pid == pid && p->state != P_ZOMBIE) block_on(p);
    if (p->pid != pid || p->state != P_ZOMBIE) {
        cur->wait_proc = 0;
        return E_SRCH;
    }
    cur->wait_proc = 0;
    if (status) *status = p->status;
    int r = p->pid;
    proc_free(p);
    return r;
}
int thread_create(void (*fn)(void *), void *arg) {
    int err = 0;
    struct task *t = task_new(cur->proc, fn, arg, cur->user, cur->proc->name, &err);
    return t ? t->tid : err;
}
int thread_join(int tid) {
    struct task *t = 0;
    for (usize i = 1; i < task_cap; i++)
        if (tasks[i] && tasks[i]->tid == tid && tasks[i]->state != T_FREE) {
            t = tasks[i];
            break;
        }
    if (!t || tid <= 0 || t->proc != cur->proc || t == cur || (t->joiner && t->joiner != cur)) return E_SRCH;
    t->joiner = cur;
    while (t->tid == tid && t->state != T_ZOMBIE) block_on(t);
    if (t->tid != tid || t->state != T_ZOMBIE) return E_SRCH;
    int rc = t->exit_code;
    task_clear(t);
    return rc;
}
void sem_wait(volatile int *s) {
    while (*s <= 0) block_on((const void *)s);
    (*s)--;
}
void sem_post(volatile int *s) {
    (*s)++;
    if (wq[WIDX(s)]) wake((const void *)s);
}
