#include "kernel.h"
/* Preemptive RR scheduler (kernel critical sections, preemptible users; clock tick accounting). */
struct task **tasks; size_t task_cap;
struct proc **procs; size_t proc_cap;
struct task *cur;
static struct task *idle;
static struct task idle_task;
static struct proc kernel_proc;
u64 clock_khz = 2000000, boot_ticks, ctx_switches, sys_calls;
static u32 next_tid = 1, next_pid = 1;
static size_t nsleep;
static int need_reap;
static struct task *rq_h, *rq_t;
static u64 slice_start, next_wake;
#define CANARY 0xC0FFEE5AFEC0DEULL
static int do_kill(struct proc *p, int code);

static int task_registry_grow(void){
    size_t old = task_cap, cap = old ? old * 2 : 16;
    if (cap < old || cap > (size_t)-1 / sizeof *tasks) return 0;
    struct task **p = krealloc(tasks, cap * sizeof *p); if (!p) return 0;
    memset(p + old, 0, (cap - old) * sizeof *p); tasks = p; task_cap = cap; return 1;
}
static int proc_registry_grow(void){
    size_t old = proc_cap, cap = old ? old * 2 : 8;
    if (cap < old || cap > (size_t)-1 / sizeof *procs) return 0;
    struct proc **p = krealloc(procs, cap * sizeof *p); if (!p) return 0;
    memset(p + old, 0, (cap - old) * sizeof *p); procs = p; proc_cap = cap; return 1;
}
static struct task *task_slot(void){
    for (;;) {
        for (size_t i = 1; i < task_cap; i++) {
            if (!tasks[i]) { tasks[i] = kcalloc(1, sizeof **tasks); return tasks[i]; }
            if (tasks[i]->state == T_FREE) return tasks[i];
        }
        if (!task_registry_grow()) return 0;
    }
}
static int proc_referenced(struct proc *p){
    for (size_t i = 0; i < task_cap; i++)
        if (tasks[i] && tasks[i]->state != T_FREE && (tasks[i]->proc == p || tasks[i]->wait_proc == p)) return 1;
    return 0;
}
static struct proc *proc_slot(void){
    for (;;) {
        for (size_t i = 1; i < proc_cap; i++) {
            if (!procs[i]) { procs[i] = kcalloc(1, sizeof **procs); return procs[i]; }
            if (procs[i]->state == P_FREE && !proc_referenced(procs[i])) return procs[i];
        }
        if (!proc_registry_grow()) return 0;
    }
}
static inline void rq_push(struct task *t){
    if (!t || !t->tid || t->queued) return;
    t->queued = 1; t->rq_next = 0;
    if (rq_t) rq_t->rq_next = t; else rq_h = t;
    rq_t = t;
}
static void rq_remove(struct task *t){
    if (!t->queued) return;
    struct task *prev = 0, *it = rq_h;
    while (it && it != t) { prev = it; it = it->rq_next; }
    if (it) { if (prev) prev->rq_next = it->rq_next; else rq_h = it->rq_next; if (rq_t == it) rq_t = prev; }
    t->queued = 0; t->rq_next = 0;
}

u64 uptime_ms(void){ return (clock_counter() - boot_ticks) / clock_khz; }

void sched_init(void){
    task_cap = proc_cap = 0; tasks = 0; procs = 0;
    if (!task_registry_grow() || !proc_registry_grow()) panic("scheduler registry allocation failed");
    memset(&idle_task, 0, sizeof idle_task); memset(&kernel_proc, 0, sizeof kernel_proc);
    tasks[0] = &idle_task; procs[0] = &kernel_proc;
    next_tid = next_pid = 1; nsleep = 0; need_reap = 0; rq_h = rq_t = 0; next_wake = ~0ULL;
    boot_ticks = slice_start = clock_counter();
    cur = idle = tasks[0]; idle->state = T_RUN; idle->proc = procs[0]; strlcpy(idle->name, "idle", 16);
    procs[0]->state = P_RUN; procs[0]->nthreads = 1; procs[0]->start_ticks = boot_ticks;
    strlcpy(procs[0]->name, "kernel", 24); strlcpy(procs[0]->cwd, "/", 128);
}
void sched_idle_cycles(u64 *i, u64 *t){
    u64 now = clock_counter();
    *i = idle->cycles + (cur == idle ? now - slice_start : 0);
    *t = now - boot_ticks;
}
int sched_load(void){
    static u64 pi, pt; u64 i, t; sched_idle_cycles(&i, &t);
    u64 di = i - pi, dt = t - pt; pi = i; pt = t;
    int busy = dt ? (int)(100 - di * 100 / dt) : 0;
    return busy < 0 ? 0 : busy > 100 ? 100 : busy;
}

static void task_clear(struct task *t){
    rq_remove(t);
    for (size_t i = 0; i < task_cap; i++) if (tasks[i] && tasks[i]->joiner == t) tasks[i]->joiner = 0;
    for (size_t i = 0; i < proc_cap; i++) if (procs[i] && procs[i]->waiter == t) procs[i]->waiter = 0;
    if (t->stack) kfree(t->stack);
    memset(t, 0, sizeof *t);
}
static void reap(void){
    if (!need_reap) return;
    need_reap = 0;
    for (size_t i = 1; i < task_cap; i++) {
        struct task *t = tasks[i]; if (!t) continue;
        if (t->state != T_ZOMBIE) continue;
        if (t == cur) { need_reap = 1; continue; }
        if (t->proc->state == P_FREE) task_clear(t);
        else if (t->stack) { kfree(t->stack); t->stack = 0; }
    }
}

void schedule(void){
    u64 now = clock_counter(); struct task *old = cur;
    old->cycles += now - slice_start; slice_start = now;
    if (nsleep && now >= next_wake) {
        nsleep = 0; next_wake = ~0ULL;
        for (size_t i = 1; i < task_cap; i++) {
            struct task *t = tasks[i]; if (!t) continue;
            if (t->state != T_SLEEP) continue;
            if (now >= t->wake_ticks) { t->state = T_RUN; rq_push(t); }
            else if (++nsleep && t->wake_ticks < next_wake) next_wake = t->wake_ticks;
        }
    }
    if (old->stack && *(u64 *)old->stack != CANARY && old->state != T_ZOMBIE) {
        klog("stack overflow in %s (tid %d): killing\n", old->name, old->tid);
        if (old->proc->pid > 0) do_kill(old->proc, 139);
    }
    struct task *nx = 0;
    while (rq_h) {
        struct task *t = rq_h; rq_h = t->rq_next; if (!rq_h) rq_t = 0;
        t->queued = 0; t->rq_next = 0;
        if (t->state == T_RUN) { nx = t; break; }
    }
    if (!nx) nx = (old != idle && old->state == T_RUN) ? old : idle;
    if (nx == old) return;
    if (old != idle && old->state == T_RUN) rq_push(old);
    cur = nx; ctx_switches++;
    arch_context_switch(&old->saved_sp, nx->saved_sp);
    reap();
}

void block_on(const void *chan){ cur->chan = chan; cur->state = T_BLOCK; schedule(); }
void wake(const void *chan){
    for (size_t i = 1; i < task_cap; i++)
        if (tasks[i] && tasks[i]->state == T_BLOCK && tasks[i]->chan == chan) { tasks[i]->state = T_RUN; rq_push(tasks[i]); }
}
void sleep_ms(u64 ms){
    if (!ms) { schedule(); return; }
    u64 w = clock_counter() + ms * clock_khz;
    cur->wake_ticks = w; cur->state = T_SLEEP;
    if (!nsleep++ || w < next_wake) next_wake = w;
    schedule();
}

static void task_boot(void){ reap(); if (cur->user) interrupts_enable(); cur->fn(cur->arg); interrupts_disable(); task_exit(0); }
static struct task *task_new(struct proc *p, void (*fn)(void *), void *arg, int user, const char *name, int *err){
    if (next_tid > INT32_MAX) { *err = E_NOSPC; return 0; }
    struct task *t = task_slot(); if (!t) { *err = E_NOMEM; return 0; }
    size_t sz = user ? STACK_USER : STACK_KERN;
    u8 *stk = kmalloc(sz); if (!stk) { *err = E_NOMEM; return 0; }
    memset(t, 0, sizeof *t);
    t->tid = (int)next_tid++; t->user = user; t->stack = stk; t->fn = fn; t->arg = arg;
    t->proc = p; strlcpy(t->name, name, 16);
    *(u64 *)stk = CANARY;
    arch_context_init(&t->saved_sp, (uintptr_t)stk + sz, task_boot);
    p->nthreads++; t->state = T_RUN; rq_push(t); *err = 0;
    return t;
}

static void proc_free(struct proc *p){
    for (size_t i = 1; i < task_cap; i++)
        if (tasks[i] && tasks[i]->proc == p && tasks[i]->state != T_FREE && tasks[i] != cur) task_clear(tasks[i]);
    memset(p, 0, sizeof *p); need_reap++;
}
static void proc_finish(struct proc *p, int code){
    for (int i = 0; i < NFD; i++) if (p->fd[i]) { fo_put(p->fd[i]); p->fd[i] = 0; }
    if (p->argblk) kfree(p->argblk);
    if (p->image) kfree(p->image);
    p->argblk = p->image = 0; p->state = P_ZOMBIE; p->status = code;
    for (size_t i = 1; i < proc_cap; i++)
        if (procs[i] && procs[i]->state != P_FREE && procs[i]->ppid == p->pid) { procs[i]->ppid = 0; if (procs[i]->state == P_ZOMBIE) proc_free(procs[i]); }
    wake(p);
    if (!p->ppid) proc_free(p);
}
static void task_retire(struct task *t, int code){
    if (t->state == T_SLEEP && nsleep > 0) nsleep--;
    t->state = T_ZOMBIE; t->exit_code = code; need_reap++; wake(t);
    if (--t->proc->nthreads == 0) proc_finish(t->proc, code);
}
void task_exit(int code){ task_retire(cur, code); schedule(); for (;;) ; }
void proc_exit(int code){ do_kill(cur->proc, code); schedule(); for (;;) ; }

struct proc *proc_by_pid(int pid){
    for (size_t i = 0; i < proc_cap; i++) if (procs[i] && procs[i]->state != P_FREE && procs[i]->pid == pid) return procs[i];
    return 0;
}
static int do_kill(struct proc *p, int code){
    int self = 0;
    for (size_t i = 1; i < task_cap; i++) {
        struct task *t = tasks[i]; if (!t) continue;
        if (t->proc != p || t->state == T_ZOMBIE || t->state == T_FREE) continue;
        if (t == cur) self = 1; else task_retire(t, code);
    }
    if (self) task_retire(cur, code);
    return self;
}
int proc_kill_pid(int pid, int code){
    struct proc *p = proc_by_pid(pid);
    if (!p || p->state != P_RUN || p->pid <= 0) return E_SRCH;
    if (do_kill(p, code)) schedule();
    return 0;
}
int proc_kill_pgid(int pgid, int code){
    int n = 0, self = 0;
    for (size_t i = 1; i < proc_cap; i++)
        if (procs[i] && procs[i]->state == P_RUN && procs[i]->pgid == pgid && procs[i]->pid > 0) { self |= do_kill(procs[i], code); n++; }
    if (self) schedule();
    return n;
}

static void kproc_main(void *arg){ struct proc *p = arg; proc_exit(p->kfn(p->argc, p->argv)); }

int proc_spawn(const struct spawn *sp){
    struct proc *par = cur->proc;
    if (next_pid > INT32_MAX) return E_NOSPC;
    struct proc *p = proc_slot(); if (!p) return E_NOMEM;
    u8 *img = 0; size_t isz = 0; u64 entry = 0;
    if (sp->path) { int r = arch_elf_load(sp->path, &img, &isz, &entry); if (r) return r; }
    memset(p, 0, sizeof *p);
    p->pid = (int)next_pid++; p->ppid = par->pid; p->pgid = sp->pgid ? sp->pgid : p->pid; p->spawn_pgid = sp->pgid;
    p->term = par->term; p->image = img; p->image_sz = isz; p->entry = entry; p->kfn = sp->kfn;
    strlcpy(p->cwd, par->cwd, sizeof p->cwd); strlcpy(p->name, sp->name, sizeof p->name);
    p->start_ticks = clock_counter(); p->argc = sp->argc;
    size_t need = (size_t)(sp->argc + 1) * sizeof(char *);
    for (int i = 0; i < sp->argc; i++) need += strlen(sp->argv[i]) + 1;
    if (!(p->argblk = kmalloc(need))) { if (img) kfree(img); memset(p, 0, sizeof *p); return E_NOMEM; }
    p->argv = p->argblk; char *s = (char *)(p->argv + sp->argc + 1);
    for (int i = 0; i < sp->argc; i++) { p->argv[i] = s; size_t l = strlen(sp->argv[i]) + 1; memcpy(s, sp->argv[i], l); s += l; }
    p->argv[sp->argc] = 0;
    for (int i = 0; i < 3; i++) { struct fobj *f = sp->io[i] ? sp->io[i] : par->fd[i]; if (f) p->fd[i] = fo_ref(f); }
    if (p->fd[0] && p->fd[0]->type == F_TTY) p->term = p->fd[0]->term;
    p->state = P_RUN;
    int err = 0;
    if (!task_new(p, sp->path ? api_proc_main : kproc_main, p, sp->path != 0, sp->name, &err)) {
        p->ppid = 0; p->nthreads = 0; proc_finish(p, 1); return err;
    }
    return p->pid;
}
int proc_wait(int pid, int *status, int nohang){
    struct proc *p = proc_by_pid(pid);
    if (!p || p->ppid != cur->proc->pid || (p->waiter && p->waiter != cur)) return E_SRCH;
    if (p->state != P_ZOMBIE && nohang) return 0;
    p->waiter = cur; cur->wait_proc = p;
    while (p->pid == pid && p->state != P_ZOMBIE) block_on(p);
    if (p->pid != pid || p->state != P_ZOMBIE) { cur->wait_proc = 0; return E_SRCH; }
    cur->wait_proc = 0;
    if (status) *status = p->status;
    int r = p->pid; proc_free(p); return r;
}

int thread_create(void (*fn)(void *), void *arg){
    int err = 0; struct task *t = task_new(cur->proc, fn, arg, cur->user, cur->proc->name, &err);
    return t ? t->tid : err;
}
int thread_join(int tid){
    struct task *t = 0;
    for (size_t i = 1; i < task_cap; i++) if (tasks[i] && tasks[i]->tid == tid && tasks[i]->state != T_FREE) { t = tasks[i]; break; }
    if (!t || tid <= 0 || t->proc != cur->proc || t == cur || (t->joiner && t->joiner != cur)) return E_SRCH;
    t->joiner = cur;
    while (t->tid == tid && t->state != T_ZOMBIE) block_on(t);
    if (t->tid != tid || t->state != T_ZOMBIE) return E_SRCH;
    int rc = t->exit_code; task_clear(t); return rc;
}
void thread_exit(void){ task_exit(0); }
void sem_wait(volatile int *s){ while (*s <= 0) block_on((const void *)s); (*s)--; }
void sem_post(volatile int *s){ (*s)++; wake((const void *)s); }
