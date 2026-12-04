#include "kernel.h"
/* Preemptive RR scheduler (kernel critical sections, preemptible users; clock tick accounting). */
struct task **tasks; size_t task_cap;
struct proc **procs; size_t proc_cap;
struct task *cur;
static struct task idle;
static struct proc kernel_proc;
u64 clock_khz = 2000000, boot_ticks, ctx_switches, sys_calls;
static u32 next_tid = 1, next_pid = 1;
static size_t nsleep;
static int need_reap;
static struct task *rq_h, *rq_t;
static u64 slice_start, next_wake;
#define CANARY 0xC0FFEE5AFEC0DEULL
static int do_kill(struct proc *p, int code);

/* registries are arrays of heap pointers, doubled on demand; slot() returns a reusable/new entry or 0 */
static void *grow(void *a, size_t *cap, size_t init){
    size_t n = *cap ? *cap * 2 : init; void *p = krealloc(a, n * sizeof(void *));
    if (!p) return 0;
    memset((void **)p + *cap, 0, (n - *cap) * sizeof(void *)); *cap = n; return p;
}
#define SLOT(arr, cap, init, reusable) for (;;) { \
    for (size_t i = 1; i < cap; i++) { \
        if (!arr[i]) return arr[i] = kcalloc(1, sizeof *arr[i]); \
        if (reusable(arr[i])) return arr[i]; \
    } \
    void *g = grow(arr, &cap, init); if (!g) return 0; arr = g; }
static int proc_referenced(struct proc *p){
    for (size_t i = 0; i < task_cap; i++)
        if (tasks[i] && tasks[i]->state != T_FREE && (tasks[i]->proc == p || tasks[i]->wait_proc == p)) return 1;
    return 0;
}
#define TASK_REUSE(t) ((t)->state == T_FREE)
#define PROC_REUSE(p) ((p)->state == P_FREE && !proc_referenced(p))
static struct task *task_slot(void){ SLOT(tasks, task_cap, 16, TASK_REUSE) }
static struct proc *proc_slot(void){ SLOT(procs, proc_cap, 8, PROC_REUSE) }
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
    task_cap = proc_cap = 0; tasks = 0; procs = 0; next_wake = ~0ULL;
    if (!(tasks = grow(0, &task_cap, 16)) || !(procs = grow(0, &proc_cap, 8))) panic("scheduler registry allocation failed");
    tasks[0] = cur = &idle; procs[0] = &kernel_proc;
    boot_ticks = slice_start = clock_counter();
    idle.state = T_RUN; idle.proc = &kernel_proc; strlcpy(idle.name, "idle", 16);
    kernel_proc = (struct proc){ .state = P_RUN, .nthreads = 1, .start_ticks = boot_ticks, .name = "kernel", .cwd = "/" };
}
int sched_load(void){
    static u64 pi, pt; u64 now = clock_counter(), i = idle.cycles + (cur == &idle ? now - slice_start : 0), t = now - boot_ticks;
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
    if (!nx) nx = (old != &idle && old->state == T_RUN) ? old : &idle;
    if (nx == old) return;
    if (old != &idle && old->state == T_RUN) rq_push(old);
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
    size_t sz = user ? p->stack : STACK_KERN;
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
    struct proc *par = proc_by_pid(p->ppid); if (par) wake(par);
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

static int proc_args(struct proc *p, int argc, char **argv){
    if (argc < 0 || argc > 128) return E_INVAL;
    size_t n = (size_t)(argc + 1) * sizeof(char *);
    for (int i = 0; i < argc; i++) {
        if (!argv || !argv[i]) return E_INVAL;
        size_t z = strlen(argv[i]) + 1; if (z > (size_t)-1 - n) return E_NOMEM; n += z;
    }
    p->argblk = kmalloc(n); if (!p->argblk) return E_NOMEM;
    p->arglen = n; p->argc = argc; p->argv = p->argblk;
    char *s = (char *)(p->argv + argc + 1);
    for (int i = 0; i < argc; i++) { p->argv[i] = s; size_t z = strlen(argv[i]) + 1; memcpy(s, argv[i], z); s += z; }
    p->argv[argc] = 0; return 0;
}

int proc_spawn(const struct spawn *sp){
    struct proc *par = cur->proc;
    if (next_pid > INT32_MAX) return E_NOSPC;
    struct proc *p = proc_slot(); if (!p) return E_NOMEM;
    memset(p, 0, sizeof *p);
    if (sp->path) {
        int r = arch_elf_load(sp->path, &p->image, &p->base, &p->stack, &p->entry, &p->image_lo, &p->image_hi, &p->dyn);
        if (r) { memset(p, 0, sizeof *p); return r; }
        p->entry_off = p->entry - (u64)(uintptr_t)p->base;
    }
    p->pid = (int)next_pid++; p->ppid = par->pid; p->pgid = sp->pgid ? sp->pgid : p->pid; p->spawn_pgid = sp->pgid;
    p->term = par->term; p->stack = p->stack < STACK_MIN ? STACK_MIN : (p->stack + 15) & ~15UL; p->kfn = sp->kfn;
    strlcpy(p->cwd, par->cwd, sizeof p->cwd); strlcpy(p->name, sp->name, sizeof p->name);
    p->start_ticks = clock_counter();
    int r = proc_args(p, sp->argc, sp->argv);
    if (r) { p->ppid = 0; proc_finish(p, 1); return r; }
    for (int i = 0; i < 3; i++) { struct fobj *f = sp->io[i] ? sp->io[i] : par->fd[i]; if (f) p->fd[i] = fo_ref(f); }
    if (p->fd[0] && p->fd[0]->type == F_TTY) p->term = p->fd[0]->u.term;
    p->state = P_RUN;
    int err = 0;
    if (!task_new(p, sp->path ? api_proc_main : kproc_main, p, sp->path != 0, sp->name, &err)) {
        p->ppid = 0; p->nthreads = 0; proc_finish(p, 1); return err;
    }
    return p->pid;
}

struct fork_map { uintptr_t old, new; size_t len; };
static uintptr_t fork_fix(uintptr_t v, const struct fork_map *m, int n){
    for (int i = 0; i < n; i++) if (v >= m[i].old && v - m[i].old <= m[i].len) return m[i].new + (v - m[i].old);
    return v;
}
int proc_fork(void){
    struct proc *par = cur->proc;
    if (!cur->user || !par->image || par->nthreads != 1) return E_BUSY;
    if (next_pid > INT32_MAX) return E_NOSPC;
    struct proc *p = proc_slot(); if (!p) return E_NOMEM;
    memset(p, 0, sizeof *p);
    int r = arch_elf_clone(par, &p->image, &p->base);
    if (r) { memset(p, 0, sizeof *p); return r; }
    p->image_lo = par->image_lo; p->image_hi = par->image_hi; p->dyn = par->dyn; p->entry_off = par->entry_off;
    p->entry = (u64)(uintptr_t)p->base + p->entry_off; p->stack = par->stack;
    p->pid = (int)next_pid++; p->ppid = par->pid; p->pgid = par->pgid; p->spawn_pgid = par->spawn_pgid;
    p->term = par->term; p->state = P_RUN; p->start_ticks = clock_counter();
    strlcpy(p->cwd, par->cwd, sizeof p->cwd); strlcpy(p->name, par->name, sizeof p->name);
    if ((r = proc_args(p, par->argc, par->argv))) { p->ppid = 0; proc_finish(p, 1); return r; }
    for (int i = 0; i < NFD; i++) if (par->fd[i]) p->fd[i] = fo_ref(par->fd[i]);
    int err = 0; struct task *t = task_new(p, api_proc_main, p, 1, p->name, &err);
    if (!t) { p->ppid = 0; proc_finish(p, 1); return err; }
    uintptr_t child_rsp, parent_rsp;
    int branch = arch_fork_stack(&t->saved_sp, &child_rsp, &parent_rsp, t->stack, cur->stack, p->stack);
    if (!branch) return 0;
    size_t active = (size_t)((uintptr_t)cur->stack + par->stack - parent_rsp);
    struct fork_map m[] = {
        { (uintptr_t)cur->stack, (uintptr_t)t->stack, p->stack },
        { (uintptr_t)par->base + par->image_lo, (uintptr_t)p->base + p->image_lo, (size_t)(par->image_hi - par->image_lo) },
        { (uintptr_t)par->argblk, (uintptr_t)p->argblk, par->arglen },
        { (uintptr_t)par, (uintptr_t)p, sizeof *p },
        { (uintptr_t)cur, (uintptr_t)t, sizeof *t }
    };
    for (uintptr_t q = child_rsp; q < child_rsp + active; q += sizeof(uintptr_t)) *(uintptr_t *)q = fork_fix(*(uintptr_t *)q, m, 5);
    uintptr_t *ctx = (uintptr_t *)t->saved_sp; for (int i = 0; i < 6; i++) ctx[i] = fork_fix(ctx[i], m, 5);
    return p->pid;
}

struct exec_ctx { u8 *old_stack, *old_image, *new_stack; void *old_args; size_t stack; };
static void exec_enter(void *arg){
    struct exec_ctx c = *(struct exec_ctx *)arg; struct proc *p = cur->proc;
    cur->stack = c.new_stack; cur->user = 1; cur->fn = api_proc_main; cur->arg = p;
    kfree(c.old_stack); if (c.old_image) kfree(c.old_image); if (c.old_args) kfree(c.old_args); kfree(arg);
    interrupts_enable();
    int (*entry)(int, char **, const struct kapi *) = (void *)(uintptr_t)p->entry;
    proc_exit(entry(p->argc, p->argv, &kapi_table));
}
int proc_exec(const char *path, char **argv){
    struct proc tmp = {0}; int argc = 0;
    if (argv) { while (argv[argc] && argc < 128) argc++; if (argc == 128 && argv[argc]) return E_INVAL; }
    int r = arch_elf_load(path, &tmp.image, &tmp.base, &tmp.stack, &tmp.entry, &tmp.image_lo, &tmp.image_hi, &tmp.dyn);
    if (r) return r;
    tmp.entry_off = tmp.entry - (u64)(uintptr_t)tmp.base;
    if ((r = proc_args(&tmp, argc, argv))) { kfree(tmp.image); return r; }
    size_t sz = tmp.stack < STACK_MIN ? STACK_MIN : (tmp.stack + 15) & ~15UL;
    u8 *stk = kmalloc(sz); struct exec_ctx *ctx = kmalloc(sizeof *ctx);
    if (!stk || !ctx) { kfree(stk); kfree(ctx); kfree(tmp.image); kfree(tmp.argblk); return E_NOMEM; }
    *(u64 *)stk = CANARY;
    *ctx = (struct exec_ctx){ cur->stack, cur->proc->image, stk, cur->proc->argblk, sz };
    struct proc *p = cur->proc;
    for (size_t i = 1; i < task_cap; i++) if (tasks[i] && tasks[i] != cur && tasks[i]->proc == p && tasks[i]->state != T_FREE && tasks[i]->state != T_ZOMBIE) task_retire(tasks[i], 0);
    p->image = tmp.image; p->base = tmp.base; p->entry = tmp.entry; p->entry_off = tmp.entry_off;
    p->image_lo = tmp.image_lo; p->image_hi = tmp.image_hi; p->dyn = tmp.dyn; p->stack = sz;
    p->argblk = tmp.argblk; p->arglen = tmp.arglen; p->argv = tmp.argv; p->argc = tmp.argc; p->kfn = 0;
    const char *name = path; for (const char *q = path; *q; q++) if (*q == '/') name = q + 1;
    strlcpy(p->name, name, sizeof p->name); strlcpy(cur->name, name, sizeof cur->name);
    arch_call_stack((uintptr_t)stk + sz, exec_enter, ctx);
}
int proc_wait(int pid, int *status, int options){
    struct proc *parent=cur->proc, *p=0; int rc;
    if(pid==INT32_MIN || (options&~WNOHANG))return E_INVAL;
    if(parent->waiter && parent->waiter!=cur)return E_BUSY;
    parent->waiter=cur;cur->wait_proc=parent;
    if(pid<=0){
        int pgid=pid==0?parent->pgid:pid<-1?-pid:0;
        for(;;){
            for(size_t i=1;i<proc_cap;i++)if(procs[i]&&procs[i]->state!=P_FREE&&procs[i]->ppid==parent->pid&&(!pgid||procs[i]->pgid==pgid)){
                if(procs[i]->state==P_ZOMBIE){p=procs[i];break;}
                if(!p)p=procs[i];
            }
            if(!p){rc=E_CHILD;goto out;}
            if(p->state==P_ZOMBIE)break;
            if(options&WNOHANG){rc=0;goto out;}
            p=0;block_on(parent);
        }
    }else{
        p=proc_by_pid(pid);
        if(!p||p->ppid!=parent->pid){rc=E_CHILD;goto out;}
        if(p->state!=P_ZOMBIE&&(options&WNOHANG)){rc=0;goto out;}
        while(p->pid==pid&&p->state!=P_ZOMBIE)block_on(p);
        if(p->pid!=pid||p->state!=P_ZOMBIE){rc=E_CHILD;goto out;}
    }
    rc=p->pid;if(status)*status=p->status;
    parent->waiter=0;cur->wait_proc=0;proc_free(p);return rc;
out:
    parent->waiter=0;cur->wait_proc=0;return rc;
}
int proc_setpgid(int pid, int pgid){
    struct proc *p = pid ? proc_by_pid(pid) : cur->proc;
    if (!p || p != cur->proc) return E_SRCH;
    if (!pgid) pgid = p->pid;
    if (pgid != p->pid) { struct proc *g = proc_by_pid(pgid); if (!g || g->pgid != pgid || g->term != p->term) return E_SRCH; }
    p->pgid = p->spawn_pgid = pgid; return 0;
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
void sem_wait(volatile int *s){ while (*s <= 0) block_on((const void *)s); (*s)--; }
void sem_post(volatile int *s){ (*s)++; wake((const void *)s); }
