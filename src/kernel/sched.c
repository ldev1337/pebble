#include "kernel.h"
/* Preemptive round-robin scheduler.
 *  - A task = thread (own stack). A proc = address-space-sharing group of threads + fd table + cwd.
 *  - Kernel code always runs with IF=0 (no kernel reentrancy => no locks). Program code runs with IF=1
 *    and is preempted by the 100 Hz timer; kernel tasks (shells, builtins) are cooperative and block on events.
 *  - CPU accounting is by TSC at each switch, so it stays exact even if a tick is delayed.            */
struct task tasks[NTASK];
struct proc procs[NPROC];
struct task *cur;
static struct task *idle;
u64 tsc_khz = 2000000, boot_tsc, ctx_switches, sys_calls;
static int next_pid = 1;
static u64 slice_start;
#define CANARY 0xC0FFEE5AFEC0DEULL
extern void ctx_switch(u64 *old, u64 nrsp);
static int do_kill(struct proc *p, int code);

u64 uptime_ms(void){ return (rdtsc() - boot_tsc) / tsc_khz; }

void sched_init(void){
    memset(tasks, 0, sizeof tasks); memset(procs, 0, sizeof procs);
    boot_tsc = rdtsc();
    idle = &tasks[0]; idle->state = T_RUN; strlcpy(idle->name, "idle", 16); idle->proc = &procs[0];
    procs[0].state = P_RUN; procs[0].nthreads = 1; strlcpy(procs[0].name, "kernel", 24);
    strlcpy(procs[0].cwd, "/", 128); procs[0].start_tsc = boot_tsc;
    cur = idle; slice_start = boot_tsc;
}
void sched_idle_cycles(u64 *i, u64 *t){ *i = idle->cycles; *t = rdtsc() - boot_tsc; }
int sched_load(void){
    static u64 pi, pt; u64 i, t; sched_idle_cycles(&i, &t);
    u64 di = i - pi, dt = t - pt; pi = i; pt = t;
    if (!dt) return 0;
    if (cur == idle) { /* idle's current slice not yet accounted */ }
    int busy = (int)(100 - di * 100 / dt); return busy < 0 ? 0 : busy > 100 ? 100 : busy;
}

static void task_free(struct task *t){ if (t->stack) kfree(t->stack); memset(t, 0, sizeof *t); }
static void reap(void){
    for (int i = 1; i < NTASK; i++) {
        struct task *t = &tasks[i];
        if (t->state != T_ZOMBIE || t == cur) continue;
        if (t->stack) { kfree(t->stack); t->stack = 0; }
        if (t->proc->state == P_FREE) memset(t, 0, sizeof *t);       /* its process was already reaped */
    }
}

void schedule(void){
    u64 now = rdtsc(); struct task *old = cur;
    old->cycles += now - slice_start; slice_start = now;
    for (int i = 1; i < NTASK; i++) {
        struct task *t = &tasks[i];
        if (t->state == T_SLEEP && now >= t->wake_tsc) t->state = T_RUN;
    }
    if (old->stack && *(u64 *)old->stack != CANARY && old->state != T_ZOMBIE) {
        klog("stack overflow in %s (tid %d): killing\n", old->name, old->tid);
        if (old->proc->pid > 0) do_kill(old->proc, 139);
    }
    struct task *nx = 0;
    for (int i = 1; i <= NTASK; i++) {
        struct task *t = &tasks[(old->tid + i) % NTASK];
        if (t != idle && t->state == T_RUN) { nx = t; break; }
    }
    if (!nx) nx = idle;
    if (nx == old) return;
    cur = nx; ctx_switches++;
    ctx_switch(&old->rsp, nx->rsp);
    reap();
}

void block_on(const void *chan){ cur->chan = chan; cur->state = T_BLOCK; schedule(); }
void wake(const void *chan){
    for (int i = 1; i < NTASK; i++)
        if (tasks[i].state == T_BLOCK && tasks[i].chan == chan) tasks[i].state = T_RUN;
}
void sleep_ms(u64 ms){
    if (!ms) { schedule(); return; }
    cur->wake_tsc = rdtsc() + ms * tsc_khz; cur->state = T_SLEEP; schedule();
}

/* ---------- tasks ---------- */
static void task_boot(void){
    reap();
    struct task *t = cur;
    if (t->user) sti();
    t->fn(t->arg);
    cli(); task_exit(0);
}
static struct task *task_new(struct proc *p, void (*fn)(void *), void *arg, int user, const char *name){
    struct task *t = 0;
    for (int i = 1; i < NTASK; i++) if (tasks[i].state == T_FREE) { t = &tasks[i]; break; }
    if (!t) return 0;
    size_t sz = user ? STACK_USER : STACK_KERN;
    u8 *stk = kmalloc(sz); if (!stk) return 0;
    memset(t, 0, sizeof *t);
    t->tid = (int)(t - tasks); t->user = user; t->stack = stk; t->stack_sz = sz; t->fn = fn; t->arg = arg;
    t->proc = p; strlcpy(t->name, name, 16);
    *(u64 *)stk = CANARY;
    u64 *sp = (u64 *)(((uintptr_t)stk + sz) & ~15UL) - 8;
    for (int i = 0; i < 8; i++) sp[i] = 0;
    sp[6] = (u64)(uintptr_t)task_boot;
    t->rsp = (u64)(uintptr_t)sp;
    p->nthreads++;
    t->state = T_RUN;
    return t;
}

static void proc_free(struct proc *p){
    for (int i = 1; i < NTASK; i++) if (tasks[i].proc == p && tasks[i].state != T_FREE && &tasks[i] != cur) task_free(&tasks[i]);
    memset(p, 0, sizeof *p);
}
static void proc_finish(struct proc *p, int code){
    for (int i = 0; i < NFD; i++) if (p->fd[i]) { fo_put(p->fd[i]); p->fd[i] = 0; }
    if (p->argblk) { kfree(p->argblk); p->argblk = 0; }
    if (p->image) { kfree(p->image); p->image = 0; }
    p->state = P_ZOMBIE; p->status = code;
    for(int i=1;i<NPROC;i++){
      struct proc *c=&procs[i];
      if(c->state!=P_FREE&&c->ppid==p->pid){
        c->ppid=0;
        if(c->state==P_ZOMBIE) proc_free(c);
      }
    }  /* orphans */
    wake(p);
    if (p->ppid == 0) proc_free(p);                       /* nobody will wait for it */
}
static void task_retire(struct task *t, int code){
    t->state = T_ZOMBIE; t->exit_code = code; wake(t);
    struct proc *p = t->proc;
    if (--p->nthreads == 0) proc_finish(p, code);
}
void task_exit(int code){ task_retire(cur, code); schedule(); for (;;) ; }
void proc_exit(int code){
    struct proc *p = cur->proc;
    for (int i = 1; i < NTASK; i++) {
        struct task *t = &tasks[i];
        if (t->proc == p && t != cur && t->state != T_ZOMBIE && t->state != T_FREE) task_retire(t, code);
    }
    task_exit(code);
}
struct proc *proc_by_pid(int pid){
    for (int i = 0; i < NPROC; i++) if (procs[i].state != P_FREE && procs[i].pid == pid) return &procs[i];
    return 0;
}
static int do_kill(struct proc *p, int code){      /* returns 1 if the caller's own task was retired */
    struct task *self = 0;
    for (int i = 1; i < NTASK; i++) {
        struct task *t = &tasks[i];
        if (t->proc != p || t->state == T_ZOMBIE || t->state == T_FREE) continue;
        if (t == cur) { self = t; continue; }
        task_retire(t, code);
    }
    if (self) task_retire(self, code);
    return self != 0;
}
int proc_kill_pid(int pid, int code){
    struct proc *p = proc_by_pid(pid);
    if (!p || p->state != P_RUN || p->pid <= 0) return E_SRCH;
    if (do_kill(p, code)) schedule();
    return 0;
}
int proc_kill_pgid(int pgid, int code){
    int n = 0, self = 0;
    for (int i = 1; i < NPROC; i++)
        if (procs[i].state == P_RUN && procs[i].pgid == pgid && procs[i].pid > 0) { self |= do_kill(&procs[i], code); n++; }
    if (self) schedule();                                    /* we interrupted a victim: never returns to it */
    return n;
}

/* ---------- processes ---------- */
void api_proc_main(void *arg);
static void kproc_main(void *arg){ struct proc *p = arg; int rc = p->kfn(p->argc, p->argv); proc_exit(rc); }

int proc_spawn(const struct spawn *sp){
    struct proc *par = cur->proc, *p = 0;
    for (int i = 1; i < NPROC; i++) if (procs[i].state == P_FREE) { p = &procs[i]; break; }
    if (!p) return E_NOSPC;
    u8 *img = 0; size_t isz = 0; u64 entry = 0;
    if (sp->path) { int r = elf_load(sp->path, &img, &isz, &entry); if (r) return r; }
    memset(p, 0, sizeof *p);
    p->pid = next_pid++; p->ppid = par->pid; p->pgid = sp->pgid ? sp->pgid : p->pid;
    p->term = par->term; p->sh = par->sh; p->image = img; p->image_sz = isz; p->entry = entry; p->kfn = sp->kfn;
    strlcpy(p->cwd, par->cwd, sizeof p->cwd); strlcpy(p->name, sp->name, sizeof p->name);
    p->start_tsc = rdtsc(); p->argc = sp->argc;
    size_t need = (size_t)(sp->argc + 1) * sizeof(char *);
    for (int i = 0; i < sp->argc; i++) need += strlen(sp->argv[i]) + 1;
    p->argblk = kmalloc(need);
    if (!p->argblk) { if (img) kfree(img); memset(p, 0, sizeof *p); return E_NOMEM; }
    p->argv = p->argblk; char *s = (char *)(p->argv + sp->argc + 1);
    for (int i = 0; i < sp->argc; i++) { p->argv[i] = s; size_t l = strlen(sp->argv[i]) + 1; memcpy(s, sp->argv[i], l); s += l; }
    p->argv[sp->argc] = 0;
    for (int i = 0; i < 3; i++) { struct fobj *f = sp->io[i] ? sp->io[i] : par->fd[i]; if (f) p->fd[i] = fo_ref(f); }
    p->state = P_RUN;
    struct task *t = task_new(p, sp->path ? api_proc_main : kproc_main, p, sp->path != 0, sp->name);
    if (!t) { p->ppid = 0; p->nthreads = 0; proc_finish(p, 1); return E_NOSPC; }
    return p->pid;
}
int proc_wait(int pid, int *status, int nohang){
    struct proc *p = proc_by_pid(pid);
    if (!p || p->ppid != cur->proc->pid) return E_SRCH;
    while (p->state != P_ZOMBIE) { if (nohang) return 0; block_on(p); }
    if (status) *status = p->status;
    int r = p->pid; proc_free(p); return r;
}

/* ---------- threads / sync ---------- */
int thread_create(void (*fn)(void *), void *arg){
    struct task *t = task_new(cur->proc, fn, arg, cur->user, cur->proc->name);
    return t ? t->tid : E_NOSPC;
}
int thread_join(int tid){
    if (tid <= 0 || tid >= NTASK) return E_SRCH;
    struct task *t = &tasks[tid];
    if (t->proc != cur->proc || t == cur) return E_SRCH;
    while (t->state != T_ZOMBIE) { if (t->state == T_FREE) return E_SRCH; block_on(t); }
    int rc = t->exit_code; if (t->stack) { kfree(t->stack); t->stack = 0; }
    t->state = T_FREE; return rc;
}
void thread_exit(void){
    int n = 0; for (int i = 1; i < NTASK; i++) if (tasks[i].proc == cur->proc && tasks[i].state != T_ZOMBIE && tasks[i].state != T_FREE) n++;
    if (n <= 1) proc_exit(0);
    task_exit(0);
}
void sem_wait(volatile int *s){ for (;;) { if (*s > 0) { (*s)--; return; } block_on((const void *)s); } }
void sem_post(volatile int *s){ (*s)++; wake((const void *)s); }

