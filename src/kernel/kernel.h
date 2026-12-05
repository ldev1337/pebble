#ifndef KERNEL_H
#define KERNEL_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <kapi.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

/* heap capacity for stacks, process images, and buffers */
#define HEAP_SIZE   (60UL << 20)
#define NFD   K_NFD
#define STACK_MIN  (4 * 1024)    /* floor for user stacks; programs may ask for more via PT_GNU_STACK */
#define STACK_KERN (32 * 1024)

u64  irq_save(void);
void irq_restore(u64 flags);
void interrupts_enable(void);
void interrupts_disable(void);
void irq_window(void);
u64  clock_counter(void);

/* lib.c */
int    kvsnprintf(char *b, size_t n, const char *f, va_list ap);
int    ksnprintf(char *b, size_t n, const char *f, ...);
int    kprintf(const char *f, ...);            /* -> stdout of current process */
void   klog(const char *f, ...);               /* -> kernel log ring (+ console) */
const  char *kstrerror(int e);
extern char klog_buf[8192]; extern unsigned klog_len;

/* arch/x86_64/mem.c + str.c */
void  *memcpy(void *d, const void *s, size_t n);
void  *memmove(void *d, const void *s, size_t n);
void  *memset(void *d, int c, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *strchr(const char *s, int c);
size_t strlcpy(char *d, const char *s, size_t n);

/* heap.c */
void  heap_init(void *base, size_t size);
void *kmalloc(size_t n);
void *kcalloc(size_t n, size_t m);
void *krealloc(void *p, size_t n);
void  kfree(void *p);
void  heap_stats(size_t *used, size_t *freeb, size_t *blocks);

/* cpu.c + input.c (hardware) */
void arch_init(void);
void arch_heap_init(void);
void arch_idle(void);
void arch_halt(void);
void arch_reboot(void);
void arch_context_init(uintptr_t *saved_sp, uintptr_t stack_top, void (*entry)(void));
void arch_context_switch(uintptr_t *old_sp, uintptr_t new_sp);
void arch_cpu_identify(char vendor[13], char brand[49]);
void timer_tick(void);
void input_init(void);
void kbd_irq(void);
void serial_irq(void);
void console_init(void);
void console_cell(int index, u16 value);
void console_cursor(int position);
void console_write(const char *b, size_t n);
void panic(const char *msg);
extern u64 irq_count, tick_count;

/* term.c: 3 virtual terminals, ANSI subset, horizontal split (1..3 panes) */
void term_init(void);
void term_write(int t, const char *b, size_t n);
void term_layout(int n);
void term_size(int t, int *w, int *h);
void term_push(int t, int key);
int  term_pop(int t, int block);                /* raw key, -1 if !block and empty */
long term_cooked_read(int t, char *buf, size_t n);
void term_set_fg(int t, int pgid);
void input_key(int key);
void mux_tick(void);
void term_panic(const char *s);

/* block device */
#define BLOCK_MAX 4
#define PART_MAX 4
struct block_part { u8 type, present, bootable; u32 start, count; };
struct block_dev { char model[41]; u32 sectors; u8 present, root; struct block_part part[PART_MAX]; };
extern struct block_dev block_devs[BLOCK_MAX];
extern u32 block_sectors;
int  block_init(void);
int  block_read(u32 lba, u32 count, void *buf);
int  block_write(u32 lba, u32 count, const void *buf);
int  block_sync(void);
int  block_read_dev(int id, u32 lba, u32 count, void *buf);
int  block_write_dev(int id, u32 lba, u32 count, const void *buf);
int  block_sync_dev(int id);
int  block_present(int id);
int  block_mbr_status(int id);
#define KT_BLOCK 3

/* vfs */
struct mount; struct vnode; struct fobj;
struct fsops {
    int   (*lookup)(struct mount *, const char *rel, struct vnode *out);
    long  (*read)(const struct vnode *, u64 off, void *buf, size_t n);
    long  (*write)(struct vnode *, u64 off, const void *buf, size_t n);
    int   (*readdir)(struct mount *, const char *rel, int idx, struct kdirent *d);
    int   (*create)(struct mount *, const char *rel, struct vnode *out);
    int   (*truncate)(struct vnode *);
    int   (*unlink)(struct mount *, const char *rel);
    int   (*mkdir)(struct mount *, const char *rel);
    int   (*commit)(struct mount *, const char *rel, const void *buf, u32 n);   /* write-back on close */
    char *(*snapshot)(const char *rel, size_t *n);                             /* generated files */
};
struct mount { const char *path; const struct fsops *ops; };
struct vnode { struct mount *mnt; u64 size; u64 lba; int idx; u8 type; };
int  vfs_init(void);
int  vfs_abspath(const char *cwd, const char *p, char *out, size_t n);
int  vfs_stat(const char *abs, struct vnode *vn);
int  vfs_open(const char *abs, int flags, struct fobj **out);
int  vfs_readdir(const char *abs, int idx, struct kdirent *d);
int  vfs_mkdir(const char *abs);
int  vfs_unlink(const char *abs);
int  vfs_commit(const char *abs, const void *buf, u32 n);
long vfs_pread(const struct vnode *vn, u64 off, void *buf, size_t n);
extern const struct fsops slab_ops, ram_ops, proc_ops, dev_ops;
int  slabfs_mount(void);
long slabfs_compact(void);
void slab_space(u32 *free_sectors, u32 *total_sectors);

/* io.c: file objects, fd tables, pipes */
enum { F_NONE, F_FILE, F_TTY, F_PIPE_R, F_PIPE_W, F_MEM };
struct pipe;
struct fobj {
    int type, ref, flags;
    union {
        struct { struct vnode vn; u64 pos; } file;
        int term; 
        struct pipe *pipe;
        struct { u8 *buf; u32 pos, size, cap; char *commit; } mem;
    } u;
};
struct fobj *fo_new(int type);
struct fobj *fo_ref(struct fobj *f);
struct proc;
void  fo_put(struct fobj *f);
long  fo_read(struct fobj *f, void *buf, size_t n);
long  fo_write(struct fobj *f, const void *buf, size_t n);
int   fo_slab_busy(void);
void  io_init(void);
long  io_read(int fd, void *buf, size_t n);
long  io_write(int fd, const void *buf, size_t n);
int   io_open(const char *abs, int flags);
int   io_close(int fd);
int   io_dup(int o);
int   io_dup2(int o, int n);
long  io_lseek(int fd, long off, int whence);
int   io_pipe(int fds[2]);
int   io_isatty(int fd);
int   fd_install(struct proc *p, struct fobj *f);
void  kputs(const char *s);

/* sched.c: tasks (threads) + processes */
enum { T_FREE, T_RUN, T_SLEEP, T_BLOCK, T_ZOMBIE };
enum { P_FREE, P_RUN, P_ZOMBIE };
struct proc;
struct task {
    int tid, state, user, exit_code;
    int queued; struct task *rq_next; struct task *joiner;
    struct proc *wait_proc;
    uintptr_t saved_sp; u8 *stack;
    u64 wake_ticks; const void *chan;
    u64 cycles;
    void (*fn)(void *); void *arg;
    struct proc *proc; char name[16];
};
struct proc {
    int pid, ppid, pgid, spawn_pgid, state, status, term, nthreads, argc;
    char name[24], cwd[128];
    u8 *image, *base; u64 entry, image_lo, image_hi, dyn, entry_off; size_t stack, arglen;
    int (*kfn)(int, char **);
    char **argv; void *argblk;
    struct fobj *fd[NFD];
    struct task *waiter;
    u64 start_ticks;
};
struct spawn {
    const char *path;                            /* ELF file (abs) ... */
    int (*kfn)(int, char **);                    /* ... or a kernel function (builtin) */
    const char *name; int argc; char **argv;
    struct fobj *io[3];                          /* NULL = inherit */
    int pgid;                                    /* 0 = own group */
};
extern struct task **tasks; extern size_t task_cap;
extern struct proc **procs; extern size_t proc_cap;
extern struct task *cur;
extern u64 clock_khz, boot_ticks, ctx_switches, sys_calls;
void sched_init(void);
void schedule(void);
void block_on(const void *chan);
void wake(const void *chan);
void sleep_ms(u64 ms);
u64  uptime_ms(void);
int  proc_spawn(const struct spawn *sp);
int  proc_fork(void);
int  proc_exec(const char *path, char **argv);
int  proc_wait(int pid, int *status, int options);
int  proc_setpgid(int pid, int pgid);
int  proc_kill_pid(int pid, int code);
int  proc_kill_pgid(int pgid, int code);
void proc_exit(int code) __attribute__((noreturn));
void task_exit(int code) __attribute__((noreturn));
int  thread_create(void (*fn)(void *), void *arg);
int  thread_join(int tid);
void sem_wait(volatile int *s);
void sem_post(volatile int *s);
int  sched_load(void);                           /* % busy since last call */
struct proc *proc_by_pid(int pid);

/* elf.c */
int arch_elf_load(const char *abs, u8 **image, u8 **base, size_t *stack, u64 *entry, u64 *lo, u64 *hi, u64 *dyn);
int arch_elf_clone(const struct proc *src, u8 **image, u8 **base);
int arch_fork_stack(uintptr_t *saved_sp, uintptr_t *child_rsp, uintptr_t *parent_rsp, u8 *dst, u8 *src, size_t size);
void arch_call_stack(uintptr_t top, void (*fn)(void *), void *arg) __attribute__((noreturn));

/* procfs.c */
void procfs_note_crash(const char *s);

extern const struct kapi kapi_table;
void api_proc_main(void *arg);
#endif
