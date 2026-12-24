#ifndef KERNEL_H
#define KERNEL_H
#include <pebble/kapi.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define NFD 64 /* at most 64: cloexec and select sets are one word */
#define STACK_MIN (4 * 1024)
#define STACK_KERN (32 * 1024)
#define NT 7 /* How many terminal (TTY) */

u64 irq_save(void);
void irq_restore(u64 flags);
void interrupts_enable(void);
void interrupts_disable(void);
void irq_window(void);
u64 clock_counter(void);

/* lib.c */
int kvsnprintf(char *b, usize n, const char *f, va_list ap);
int ksnprintf(char *b, usize n, const char *f, ...);
int kprintf(const char *f, ...); /* -> stdout of current process */
void klog(const char *f, ...);   /* -> kernel log ring (+ console) */
const char *kstrerror(int e);
extern char klog_buf[8192];
extern unsigned klog_len;

/* arch/x86_64/mem.c + str.c */
void *memcpy(void *d, const void *s, usize n);
void *memmove(void *d, const void *s, usize n);
void *memset(void *d, int c, usize n);
int memcmp(const void *a, const void *b, usize n);
usize strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, usize n);
char *strchr(const char *s, int c);
usize strlcpy(char *d, const char *s, usize n);

/* heap.c */
void heap_init(void *base, usize size);
void *kmalloc(usize n);
void *kcalloc(usize n, usize m);
void *krealloc(void *p, usize n);
void kfree(void *p);
void heap_stats(usize *used, usize *freeb, usize *blocks);

/* cpu.c + input.c (hardware) */
void arch_init(void);
void arch_heap_init(void);
void arch_idle(void);
void arch_halt(void);
void arch_reboot(void);
void arch_context_init(uptr *saved_sp, uptr stack_top, void (*entry)(void));
void arch_context_switch(uptr *old_sp, uptr new_sp);
void arch_cpu_identify(char vendor[13], char brand[49]);
void timer_tick(void);
void input_init(void);
void kbd_irq(void);
void serial_irq(void);
void console_init(void);
void console_cell(int index, u16 value);
void console_cursor(int position);
void console_write(const char *b, usize n);
void panic(const char *msg);
u64 unix_time(void);
extern u64 irq_count, tick_count;

/* term.c: 3 virtual terminals, ANSI subset, horizontal split (1..3 panes) */
void term_init(void);
void term_write(int t, const char *b, usize n);
void term_size(int t, int *w, int *h);
void term_push(int t, int key);
int term_pop(int t, int block); /* raw key, -1 if !block and empty */
long term_cooked_read(int t, char *buf, usize n);
int term_ready(int t);
int term_get_fg(int t);
void lx_tty_reset(int t);
int lx_tty_isig(int t);
int lx_interrupt(int t, int pgid);
void term_wait(int t);
void lx_arch_init(void);
void term_set_fg(int t, int pgid);
void input_key(int key);
void mux_tick(void);
void term_panic(const char *s);

/* block device */
struct block_ops {
    int (*read)(void *ctx, u64 lba, u32 count, void *buf);
    int (*write)(void *ctx, u64 lba, u32 count, const void *buf);
};
struct block_dev {
    char model[41];
    u64 sectors;
    u32 sector_size;
    const struct block_ops *ops;
    void *ctx;
};
extern struct block_dev *block_devs;
extern int block_ndevs;
int block_register(const char *model, u64 sectors, u32 sector_size, const struct block_ops *ops, void *ctx);
int block_init(void);
int block_read(int dev, u64 lba, u32 count, void *buf);
int block_write(int dev, u64 lba, u32 count, const void *buf);

/* vfs */
struct mount;
struct vnode;
struct fobj;
struct fsops {
    int (*lookup)(struct mount *, const char *rel, struct vnode *out);
    long (*read)(const struct vnode *, u64 off, void *buf, usize n);
    long (*write)(struct vnode *, u64 off, const void *buf, usize n);
    int (*readdir)(struct mount *, const char *rel, int idx, struct kdirent *d);
    int (*create)(struct mount *, const char *rel, struct vnode *out);
    int (*truncate)(struct vnode *, u64 size);
    int (*unlink)(struct mount *, const char *rel);
    int (*mkdir)(struct mount *, const char *rel);
    int (*rename)(struct mount *, const char *oldrel, const char *newrel);
    int (*chmod)(struct mount *, const char *rel, u32 mode);
    int (*symlink)(struct mount *, const char *target, const char *rel);
    long (*readlink)(struct mount *, const char *rel, char *buf, usize n);
    int (*sync)(struct vnode *);
    int (*commit)(struct mount *, const char *rel, const void *buf, u32 n); /* write-back on close */
    void (*close)(struct vnode *);                                          /* last close of a writer */
    char *(*snapshot)(const char *rel, usize *n);                           /* generated files */
};
struct mount {
    char path[KPATH_MAX], source[48];
    const struct fsops *ops;
    void *data;
    int dev, flags, builtin, active;
};
struct vnode {
    struct mount *mnt;
    u64 size, mtime, ctime;
    u32 lba, ino, mode;
    int idx;
    u8 type;
};
int vfs_init(void);
int vfs_abspath(const char *cwd, const char *p, char *out, usize n);
int vfs_stat(const char *abs, struct vnode *vn);
int vfs_lstat(const char *abs, struct vnode *vn);
int vfs_open(const char *abs, int flags, struct fobj **out);
int vfs_readdir(const char *abs, int idx, struct kdirent *d);
int vfs_mkdir(const char *abs);
int vfs_unlink(const char *abs);
int vfs_rename(const char *oldabs, const char *newabs);
int vfs_chmod(const char *abs, u32 mode);
int vfs_symlink(const char *target, const char *linkabs);
long vfs_readlink(const char *abs, char *buf, usize n);
int vfs_commit(struct mount *m, const char *rel, const void *buf, u32 n);
int vfs_mount(const char *source, const char *target, const char *type, int flags);
int vfs_umount(const char *target);
usize vfs_mountinfo(char *buf, usize cap);
long vfs_pread(const struct vnode *vn, u64 off, void *buf, usize n);
extern const struct fsops slab_ops, ram_ops, proc_ops;
int slabfs_attach(struct mount *m, int dev);
void slabfs_detach(struct mount *m);
long slabfs_compact(struct mount *m);
void slab_space(u32 *free_sectors, u32 *total_sectors);

/* io.c: file objects, fd tables, pipes */
enum {
    F_NONE,  F_FILE,  F_TTY,  F_PIPE_R,  F_PIPE_W,  F_MEM
};
struct pipe;
struct fobj {
    int type, ref, flags;
    struct vnode vn;
    u64 pos;           /* F_FILE */
    int term;          /* F_TTY */
    struct pipe *pipe; /* F_PIPE_* */
    u8 *buf;
    u32 size, cap;
    char *commit; /* F_MEM (commit = write-back path) */
    char *path;   /* set by the Linux layer: openat/fstat/getdents need it */
};
struct pipe {
    u8 buf[4096];
    unsigned r, w, n;
    int readers, writers;
};
struct fobj *fo_new(int type);
struct fobj *fo_ref(struct fobj *f);
struct proc;
void fo_put(struct fobj *f);
long fo_read(struct fobj *f, void *buf, usize n);
long fo_write(struct fobj *f, const void *buf, usize n);
int fo_mount_busy(const struct mount *m);
int fo_slab_busy(const struct mount *m);
long io_seek(int fd, long offset, int whence);
void io_init(void);
long io_read(int fd, void *buf, usize n);
long io_write(int fd, const void *buf, usize n);
int io_open(const char *abs, int flags);
int io_close(int fd);
int io_dup2(int o, int n);
int io_pipe(int fds[2]);
int io_fstat(int fd, struct kstat *st);
int io_ftruncate(int fd, u64 size);
int io_fsync(int fd);
int io_isatty(int fd);
int dev_isatty(const struct vnode *v);
int fd_install(struct proc *p, struct fobj *f);
void kputs(const char *s);

/* sched.c: tasks (threads) + processes */
enum {
    T_FREE,  T_RUN,  T_SLEEP,  T_BLOCK,  T_ZOMBIE
};
enum {
    P_FREE,  P_RUN,  P_ZOMBIE
};
struct proc;
struct task {
    int tid, state, user, exit_code;
    int queued;
    struct task *rq_next;
    struct task *joiner;
    struct proc *wait_proc;
    uptr saved_sp;
    u8 *stack;
    u64 wake_ticks;
    struct lx *lx; /* Linux thread state, freed on retire */
    const void *chan;
    u64 cycles;
    void (*fn)(void *);
    void *arg;
    struct proc *proc;
    char name[16];
};
struct proc {
    int pid, ppid, pgid, spawn_pgid, state, status, term, nthreads, argc;
    char name[24], cwd[KPATH_MAX];
    u8 *image;
    u64 entry;
    usize stack;
    int (*kfn)(int, char **);
    char **argv;
    void *argblk;
    struct fobj *fd[NFD];
    struct task *waiter;
    u64 start_ticks;
    struct mm *mm; /* non-NULL: Linux process */
    u64 cloexec, sigpend;
    u64 act[64][4]; /* rt_sigaction: handler, flags, restorer, mask */
    u32 umask;
};
struct spawn {
    const char *path;         /* ELF file (abs) ... */
    int (*kfn)(int, char **); /* ... or a kernel function (builtin) */
    const char *name;
    int argc;
    char **argv;
    struct fobj *io[3]; /* NULL = inherit */
    int pgid;           /* 0 = own group */
};
extern struct task **tasks;
extern usize task_cap;
extern struct proc **procs;
extern usize proc_cap;
extern struct task *cur;
extern u64 clock_khz, boot_ticks, ctx_switches, sys_calls;
void sched_init(void);
void schedule(void);
void block_on(const void *chan);
void wake(const void *chan);
void sleep_ns(u64 ns);
u64 uptime_ms(void);
int proc_spawn(const struct spawn *sp);
int proc_fork(struct mm *mm, struct lx *lx); /* consumes mm on success */
void proc_kill_others(void);
int proc_wait(int pid, int *status, int nohang);
int proc_kill_pid(int pid, int code);
int proc_kill_pgid(int pgid, int code);
void proc_exit(int code) __attribute__((noreturn));
void task_exit(int code) __attribute__((noreturn));
int thread_create(void (*fn)(void *), void *arg);
int thread_join(int tid);
void sem_wait(volatile int *s);
void sem_post(volatile int *s);
int sched_load(void); /* % busy since last call */
struct proc *proc_by_pid(int pid);

/* elf.c */
int arch_elf_load(const char *abs, u8 **image, usize *stack, u64 *entry); /* stack = PT_GNU_STACK size, 0 if absent */

/* procfs.c */
void procfs_note_crash(const char *s);

extern const struct kapi kapi_table;
void api_proc_main(void *arg);
#endif