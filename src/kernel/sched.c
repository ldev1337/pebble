#include "kernel.h"
/* Preemptive RR scheduler (kernel critical sections, preemptible users; clock tick accounting). */
struct task tasks[NTASK];
struct proc procs[NPROC];
struct task *cur;
static struct task *idle;
u64 clock_khz = 2000000, boot_ticks, ctx_switches, sys_calls;
static int next_pid = 1, hi_task, hi_proc, nsleep, need_reap, rq_h, rq_t, rq_next[NTASK];
static u64 slice_start, next_wake;
#define CANARY 0xC0FFEE5AFEC0DEULL
static int do_kill(struct proc *p, int code);

static inline void rq_push(int tid){
    if (!tid || rq_next[tid] >= 0) return;
    rq_next[tid] = 0;
    rq_h ? (rq_next[rq_t] = tid) : (rq_h = tid);
    rq_t = tid;
}

u64 uptime_ms(void){ return (clock_counter() - boot_ticks) / clock_khz; }

void sched_init(void){
    memset(tasks, 0, sizeof tasks); memset(procs, 0, sizeof procs); memset(rq_next, -1, sizeof rq_next);
    hi_task = hi_proc = nsleep = need_reap = rq_h = rq_t = 0; next_wake = ~0ULL;
    boot_ticks = slice_start = clock_counter();
    cur = idle = &tasks[0]; idle->state = T_RUN; idle->proc = &procs[0]; strlcpy(idle->name, "idle", 16);
    procs[0].state = P_RUN; procs[0].nthreads = 1; procs[0].start_ticks = boot_ticks;
    strlcpy(procs[0].name, "kernel", 24); strlcpy(procs[0].cwd, "/", 128);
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
    if (t->stack) kfree(t->stack);
    memset(t, 0, sizeof *t);
    while (hi_task > 0 && tasks[hi_task].state == T_FREE) hi_task--;
}
static void reap(void){
    if (!need_reap) return;
    need_reap = 0;
    for (int i = 1; i <= hi_task; i++) {
        struct task *t = &tasks[i];
        if (t->state != T_ZOMBIE) continue;
        if (t == cur) { need_reap = 1; continue; }
        if (t->stack) { kfree(t->stack); t->stack = 0; }
        if (t->proc->state == P_FREE) task_clear(t);
    }
}

void schedule(void){
    u64 now = clock_counter(); struct task *old = cur;
    old->cycles += now - slice_start; slice_start = now;
    if (nsleep && now >= next_wake) {
        nsleep = 0; next_wake = ~0ULL;
        for (int i = 1; i <= hi_task; i++) {
            struct task *t = &tasks[i];
            if (t->state != T_SLEEP) continue;
            if (now >= t->wake_ticks) { t->state = T_RUN; rq_push(i); }
            else if (++nsleep && t->wake_ticks < next_wake) next_wake = t->wake_ticks;
        }
    }
    if (old->stack && *(u64 *)old->stack != CANARY && old->state != T_ZOMBIE) {
        klog("stack overflow in %s (tid %d): killing\n", old->name, old->tid);
        if (old->proc->pid > 0) do_kill(old->proc, 139);
    }
    struct task *nx = 0;
    while (rq_h) {
        int tid = rq_h; rq_h = rq_next[tid]; rq_next[tid] = -1;
        if (!rq_h) rq_t = 0;
        if (tasks[tid].state == T_RUN) { nx = &tasks[tid]; break; }
    }
    if (!nx) nx = (old != idle && old->state == T_RUN) ? old : idle;
    if (nx == old) return;
    if (old != idle && old->state == T_RUN) rq_push(old->tid);
    cur = nx; ctx_switches++;
    arch_context_switch(&old->saved_sp, nx->saved_sp);
    reap();
}

void block_on(const void *chan){ cur->chan = chan; cur->state = T_BLOCK; schedule(); }
void wake(const void *chan){
    for (int i = 1; i <= hi_task; i++)
        if (tasks[i].state == T_BLOCK && tasks[i].chan == chan) { tasks[i].state = T_RUN; rq_push(i); }
}
void sleep_ms(u64 ms){
    if (!ms) { schedule(); return; }
    u64 w = clock_counter() + ms * clock_khz;
    cur->wake_ticks = w; cur->state = T_SLEEP;
    if (!nsleep++ || w < next_wake) next_wake = w;
    schedule();
}

static void task_boot(void){ reap(); if (cur->user) interrupts_enable(); cur->fn(cur->arg); interrupts_disable(); task_exit(0); }
static struct task *task_new(struct proc *p, void (*fn)(void *), void *arg, int user, const char *name){
    int tid = 0;
    for (int i = 1; i < NTASK; i++) if (tasks[i].state == T_FREE) { tid = i; break; }
    if (!tid) return 0;
    size_t sz = user ? STACK_USER : STACK_KERN;
    u8 *stk = kmalloc(sz); if (!stk) return 0;
    struct task *t = &tasks[tid]; memset(t, 0, sizeof *t);
    t->tid = tid; t->user = user; t->stack = stk; t->stack_sz = sz; t->fn = fn; t->arg = arg;
    t->proc = p; strlcpy(t->name, name, 16);
    *(u64 *)stk = CANARY;
    arch_context_init(&t->saved_sp, (uintptr_t)stk + sz, task_boot);
    if (tid > hi_task) hi_task = tid;
    p->nthreads++; t->state = T_RUN; rq_push(tid);
    return t;
}

static void proc_free(struct proc *p){
    for (int i = 1; i <= hi_task; i++)
        if (tasks[i].proc == p && tasks[i].state != T_FREE && &tasks[i] != cur) task_clear(&tasks[i]);
    memset(p, 0, sizeof *p); need_reap++;
    while (hi_proc > 0 && procs[hi_proc].state == P_FREE) hi_proc--;
}
static void proc_finish(struct proc *p, int code){
    for (int i = 0; i < NFD; i++) if (p->fd[i]) { fo_put(p->fd[i]); p->fd[i] = 0; }
    if (p->argblk) kfree(p->argblk);
    if (p->image) kfree(p->image);
    p->argblk = p->image = 0; p->state = P_ZOMBIE; p->status = code;
    for (int i = 1; i <= hi_proc; i++)
        if (procs[i].state != P_FREE && procs[i].ppid == p->pid) { procs[i].ppid = 0; if (procs[i].state == P_ZOMBIE) proc_free(&procs[i]); }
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
    for (int i = 0; i <= hi_proc; i++) if (procs[i].state != P_FREE && procs[i].pid == pid) return &procs[i];
    return 0;
}
static int do_kill(struct proc *p, int code){
    int self = 0;
    for (int i = 1; i <= hi_task; i++) {
        struct task *t = &tasks[i];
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
    for (int i = 1; i <= hi_proc; i++)
        if (procs[i].state == P_RUN && procs[i].pgid == pgid && procs[i].pid > 0) { self |= do_kill(&procs[i], code); n++; }
    if (self) schedule();
    return n;
}

static void kproc_main(void *arg){ struct proc *p = arg; proc_exit(p->kfn(p->argc, p->argv)); }

int proc_spawn(const struct spawn *sp){
    struct proc *par = cur->proc, *p = 0; int idx = 0;
    for (int i = 1; i < NPROC; i++) if (procs[i].state == P_FREE) { p = &procs[i]; idx = i; break; }
    if (!p) return E_NOSPC;
    u8 *img = 0; size_t isz = 0; u64 entry = 0;
    if (sp->path) { int r = arch_elf_load(sp->path, &img, &isz, &entry); if (r) return r; }
    memset(p, 0, sizeof *p);
    p->pid = next_pid++; p->ppid = par->pid; p->pgid = sp->pgid ? sp->pgid : p->pid; p->spawn_pgid = sp->pgid;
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
    p->state = P_RUN; if (idx > hi_proc) hi_proc = idx;
    if (!task_new(p, sp->path ? api_proc_main : kproc_main, p, sp->path != 0, sp->name)) {
        p->ppid = 0; p->nthreads = 0; proc_finish(p, 1); return E_NOSPC;
    }
    return p->pid;
}
int proc_wait(int pid, int *status, int nohang){
    struct proc *p = proc_by_pid(pid);
    if (!p || p->ppid != cur->proc->pid) return E_SRCH;
    while (p->state != P_ZOMBIE) { if (nohang) return 0; block_on(p); }
    if (status) *status = p->status;
    int r = p->pid; proc_free(p); return r;
}

int thread_create(void (*fn)(void *), void *arg){
    struct task *t = task_new(cur->proc, fn, arg, cur->user, cur->proc->name);
    return t ? t->tid : E_NOSPC;
}
int thread_join(int tid){
    if (tid <= 0 || tid >= NTASK) return E_SRCH;
    struct task *t = &tasks[tid];
    if (t->proc != cur->proc || t == cur) return E_SRCH;
    while (t->state != T_ZOMBIE) { if (t->state == T_FREE) return E_SRCH; block_on(t); }
    int rc = t->exit_code; task_clear(t); return rc;
}
void thread_exit(void){ task_exit(0); }
void sem_wait(volatile int *s){ while (*s <= 0) block_on((const void *)s); (*s)--; }
void sem_post(volatile int *s){ (*s)++; wake((const void *)s); }
