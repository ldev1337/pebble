#ifndef LINUX_H
#define LINUX_H
#include "../arch/x86_64/trap.h"
#include "kernel.h"
/* Linux x86-64 ABI layer: unmodified Linux ELFs run in ring 3, each in a private address space. The
 * kernel keeps running on its identity map (user CR3 shares only the supervisor-only first 2 MiB), so
 * user memory is reached through page-table walks, never dereferenced. Kernel paths run with IF=0.
 * Pebble's E_* values already equal -errno and are returned unchanged. */
#define UPAGE 4096UL
#define ULO 0x200000UL
#define UHI 0x800000000000UL
#define PG_UP(x) (((u64)(x) + UPAGE - 1) & ~(UPAGE - 1))
#define PG_DN(x) ((u64)(x) & ~(UPAGE - 1))
#define E_INTR (-4)
#define E_AGAIN (-11)
#define E_FAULT (-14)
#define E_NODEV (-19)
#define E_NOTTY (-25)
#define E_NOSYS (-38)
#define E_TIMEDOUT (-110)

struct vma {
    u64 lo, hi;
};
struct mm {
    u64 *pml4;
    struct vma *v;
    int nv, cap, ref;
    u64 brk0, brk, next;
    char exe[KPATH_MAX];
};
struct lx {
    u8 fx[512]; /* FXSAVE area: keep first, kmalloc gives the required 16-byte alignment */
    struct regs r;
    u64 fs, ctid, mask, oldmask; /* mask: blocked signals, bit = signal number */
    long restart;                /* syscall to re-issue if the handler has SA_RESTART */
    int tid, suspended;          /* suspended: oldmask must be restored */
};
struct args {
    char **argv, **envp;
    char *buf;
    usize len;
    int argc, envc;
};

/* mm.c */
void frames_init(u64 lo, u64 hi);
void frames_stat(u64 *total, u64 *avail);
struct mm *mm_new(void);
struct mm *mm_fork(struct mm *m);
void mm_put(struct mm *m);
int mm_map(struct mm *m, u64 lo, u64 hi);
int mm_unmap(struct mm *m, u64 lo, u64 hi);
void mm_drop(struct mm *m, u64 lo, u64 hi);
int mm_fault(struct mm *m, u64 va);
u8 *mm_page(struct mm *m, u64 va); /* kernel pointer to user byte va, 0 if unmapped */
int mm_copy(struct mm *m, u64 va, void *k, usize n, int to_user);
int mm_load(struct mm *m, u64 va, const struct vnode *vn, u64 off, u64 n);
/* exec.c: 0 = loaded, 1 = not a Linux program (native Pebble loader handles it), <0 = -errno */
int lx_load(const char *abs, const struct args *a, struct mm **mm, struct regs *r);
/* path.c */
int lx_walk(const char *base, const char *p, int follow, char *out);
/* sys.c */
long lx_syscall(struct lx *l, long nr, const u64 a[6]);
void lx_main(void *arg);
struct lx *lx_new(void);
/* signal.c */
int lx_signal(struct proc *p, int sig);
long lx_kill(int pid, int sig);
int lx_pending(void);
void lx_deliver(struct lx *l);
long lx_sigreturn(struct lx *l);
long lx_sigaction(int sig, u64 act, u64 old);
long lx_sigmask(struct lx *l, int how, u64 set, u64 old);
void lx_tmpmask(u64 set);
/* file.c */
long lx_file(long nr, const u64 a[6], int *handled);
int cin(void *k, u64 u, usize n);
int cout(u64 u, const void *k, usize n);
int cstr(char *k, u64 u, usize cap);
#endif
