#include "linux.h"
/* Signals: per-process dispositions, per-thread masks. A caught signal is delivered on the way back
 * to ring 3 with a Linux-layout frame; blocking syscalls give up with EINTR so it can get there. */
#define BIT(s) (1UL << (s))
#define UNBLOCKABLE (BIT(9) | BIT(19))

int lx_pending(void) { return (cur->proc->sigpend & ~cur->lx->mask) != 0; }
int lx_signal(struct proc *p, int sig) {
    if (!sig) return 0;
    u64 h = p->act[sig][0];
    if (h == 1) return 0; /* SIG_IGN */
    if (h) {
        p->sigpend |= BIT(sig);
        for (usize i = 1; i < task_cap; i++) /* kick blocked threads; their wait loops re-check */
            if (tasks[i] && tasks[i]->proc == p && tasks[i]->state == T_BLOCK) wake(tasks[i]->chan);
        return 0;
    }
    if ((0x10000000UL | 0xFEUL << 16) >> sig & 1) return 0; /* default ignore: CHLD CONT STOP TTY URG WINCH */
    return proc_kill_pid(p->pid, 128 + sig);
}
long lx_kill(int pid, int sig) {
    if (sig < 0 || sig > 63) return E_INVAL;
    if (pid > 0) {
        struct proc *p = proc_by_pid(pid);
        return p && p->state == P_RUN ? lx_signal(p, sig) : E_SRCH;
    }
    if (pid == -1) return 0;
    int pg = pid ? -pid : cur->proc->pgid, n = 0, self = 0;
    for (usize i = 1; i < proc_cap; i++) {
        struct proc *p = procs[i];
        if (!p || p->state != P_RUN || p->pgid != pg) continue;
        n++;
        if (p == cur->proc) self = 1;
        else lx_signal(p, sig);
    }
    if (self) lx_signal(cur->proc, sig); /* last: it may not return */
    return n ? 0 : E_SRCH;
}
/* terminal ^C: SIGINT to the foreground group, unless a Linux program turned ISIG off (returns 0) */
int lx_interrupt(int t, int pgid) {
    struct proc *p = proc_by_pid(pgid);
    if (p && p->mm && !lx_tty_isig(t)) return 0;
    lx_kill(-pgid, 2);
    return 1;
}
long lx_sigaction(int sig, u64 act, u64 old) {
    u64 n[4];
    if (sig < 1 || sig > 63 || (act && (sig == 9 || sig == 19))) return E_INVAL;
    if (act && cin(n, act, sizeof n)) return E_FAULT;
    if (old && cout(old, cur->proc->act[sig], sizeof n)) return E_FAULT;
    if (act) memcpy(cur->proc->act[sig], n, sizeof n);
    return 0;
}
/* the user's sigset_t has signal N in bit N-1 */
long lx_sigmask(struct lx *l, int how, u64 set, u64 old) {
    u64 s = 0, prev = l->mask >> 1;
    if (set && cin(&s, set, 8)) return E_FAULT;
    s = (s << 1) & ~UNBLOCKABLE;
    if (set) l->mask = how == 0 ? l->mask | s : how == 1 ? l->mask & ~s : s;
    return old && cout(old, &prev, 8) ? E_FAULT : 0;
}
void lx_tmpmask(u64 set) { /* sigsuspend, ppoll, pselect: mask lasts until a handler returns */
    struct lx *l = cur->lx;
    u64 s;
    if (!set || cin(&s, set, 8)) return;
    l->oldmask = l->mask;
    l->mask = (s << 1) & ~UNBLOCKABLE;
    l->suspended = 1;
}
/* ucontext as u64[]: flags, link, stack[3], then sigcontext: r8-r15 rdi rsi rbp rbx rdx rax rcx rsp
 * rip eflags selectors err trapno oldmask cr2 fpstate reserved[8]; then sigmask */
#define UC_N 38
static const u8 regmap[18] = {7, 6, 5, 4, 3, 2, 1, 0, 8, 9, 10, 11, 12, 14, 13, 20, 17, 19}; /* index in struct regs */
void lx_deliver(struct lx *l) {
    struct proc *p = cur->proc;
    u64 ready = p->sigpend & ~l->mask;
    if (!ready) {
        if (l->suspended) l->mask = l->oldmask, l->suspended = 0;
        l->restart = -1;
        return;
    }
    int sig = __builtin_ctzl(ready);
    u64 *act = p->act[sig], uc[UC_N] = {0}, info[16] = {(u32)sig}, *r = (u64 *)&l->r;
    p->sigpend &= ~BIT(sig);
    if (act[0] < 2) return;
    if (l->restart >= 0 && (act[1] & 0x10000000)) l->r.rax = (u64)l->restart, l->r.rip -= 2; /* SA_RESTART */
    l->restart = -1;
    u64 fp = (l->r.rsp - 128 - 512) & ~63UL, si = fp - sizeof info, ucp = (si - sizeof uc) & ~15UL, sp = ucp - 8;
    for (int i = 0; i < 18; i++) uc[5 + i] = r[regmap[i]];
    uc[28] = fp;
    uc[37] = (l->suspended ? l->oldmask : l->mask) >> 1;
    l->suspended = 0;
    if (mm_copy(p->mm, fp, l->fx, 512, 1) || cout(si, info, sizeof info) || cout(ucp, uc, sizeof uc) || cout(sp, &act[2], 8) || act[0] >= UHI)
        proc_exit(139);
    l->mask |= (act[3] << 1) | ((act[1] & 0x40000000) ? 0 : BIT(sig)); /* SA_NODEFER */
    l->mask &= ~UNBLOCKABLE;
    if (act[1] & 0x80000000) act[0] = 0; /* SA_RESETHAND */
    l->r.rip = act[0];
    l->r.rsp = sp;
    l->r.rdi = (u64)sig;
    l->r.rsi = si;
    l->r.rdx = ucp;
    l->r.rax = 0;
    l->r.rflags &= ~0x400UL;
}
long lx_sigreturn(struct lx *l) {
    u64 uc[UC_N], *r = (u64 *)&l->r;
    if (cin(uc, l->r.rsp, sizeof uc)) proc_exit(139);
    for (int i = 0; i < 18; i++) r[regmap[i]] = uc[5 + i];
    l->r.rflags = (l->r.rflags & 0xCD5) | 0x202; /* never trust IF/IOPL from user memory */
    if (l->r.rip >= UHI) proc_exit(139);         /* IRETQ would fault in the kernel */
    l->mask = (uc[37] << 1) & ~UNBLOCKABLE;
    if (uc[28] && !cin(l->fx, uc[28], 512)) *(u32 *)(l->fx + 24) &= 0xFFBF; /* reserved MXCSR bits #GP */
    return (long)l->r.rax;
}
