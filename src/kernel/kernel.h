#ifndef KERNEL_H
#define KERNEL_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <kapi.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

#define E_NOENT  (-2)
#define E_IO     (-5)
#define E_NOEXEC (-8)
#define E_BADF   (-9)
#define E_NOMEM  (-12)
#define E_EXIST  (-17)
#define E_NOTDIR (-20)
#define E_ISDIR  (-21)
#define E_INVAL  (-22)
#define E_NFILE  (-23)
#define E_NOSPC  (-28)
#define E_ROFS   (-30)
#define E_PIPE   (-32)
#define E_NOTEMPTY (-39)
#define E_SRCH   (-3)
#define E_BUSY (-16)
const char *kstrerror(int e);

/* heap capacity for stacks, process images, and buffers */
#define HEAP_SIZE   (60UL << 20)
#define NTASK 48
#define NPROC 24
#define NFD   16
#define STACK_USER (64 * 1024)
#define STACK_KERN (32 * 1024)

u64 irq_save(void);
void irq_restore(u64 flags);
void interrupts_enable(void);
void interrupts_disable(void);
void irq_window(void);
u64 clock_counter(void);

/* lib.c */
void  *memcpy(void *d, const void *s, size_t n);
void  *memmove(void *d, const void *s, size_t n);
void  *memset(void *d, int c, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *strchr(const char *s, int c);
size_t strlcpy(char *d, const char *s, size_t n);
int    kvsnprintf(char *b, size_t n, const char *f, va_list ap);
int    ksnprintf(char *b, size_t n, const char *f, ...);
int    kprintf(const char *f, ...);            /* -> stdout of current process */
void   klog(const char *f, ...);               /* -> kernel log ring (+ console) */
extern char klog_buf[8192]; extern unsigned klog_len;

/* heap.c */
void  heap_init(void *base, size_t size);
void *kmalloc(size_t n);
void *kcalloc(size_t n, size_t m);
void *krealloc(void *p, size_t n);
void  kfree(void *p);
void  heap_stats(size_t *used, size_t *freeb, size_t *blocks);

/* cpu.c / input.c (hardware) */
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
extern const char __kernel_end[];

/* term.c: 3 virtual terminals, ANSI subset, horizontal split (1..3 panes) */
void term_init(void);
void term_write(int t, const char *b, size_t n);
void term_layout(int n);
void term_size(int t, int *w, int *h);
void term_push(int t, int key);
int  term_pop(int t, int block);                /* raw key, -1 if !block and empty */
long term_cooked_read(int t, char *buf, size_t n);
void term_set_fg(int t, int pgid);
int  term_intr_take(int t);
void term_set_title(int t, const char *s);
void input_key(int key);
void mux_tick(void);
void term_panic(const char *s);

/* block device */
int  block_init(void);
int  block_read(u32 lba, u32 count, void *buf);
int  block_write(u32 lba, u32 count, const void *buf);
extern char block_model[41];
extern u32  block_sectors;

/* vfs */
struct mount; struct vnode; struct fobj;
struct fsops {
    int  (*lookup)(struct mount *, const char *rel, struct vnode *out);
    long (*read)(const struct vnode *, u32 off, void *buf, size_t n);
    long (*write)(struct vnode *, u32 off, const void *buf, size_t n);
    int  (*readdir)(struct mount *, const char *rel, int idx, struct kdirent *d);
    int  (*create)(struct mount *, const char *rel, struct vnode *out);
    int  (*truncate)(struct vnode *);
    int  (*unlink)(struct mount *, const char *rel);
    int  (*mkdir)(struct mount *, const char *rel);
    int  (*commit)(struct mount *, const char *rel, const void *buf, u32 n);   /* write-back on close */
    char *(*snapshot)(const char *rel, size_t *n);                             /* generated files */
};
struct mount { const char *path; const struct fsops *ops; };
struct vnode { struct mount *mnt; u32 size; u32 lba; int idx; u8 type; };
int  vfs_init(void);
int  vfs_abspath(const char *cwd, const char *p, char *out, size_t n);
int  vfs_stat(const char *abs, struct vnode *vn);
int  vfs_open(const char *abs, int flags, struct fobj **out);
int  vfs_readdir(const char *abs, int idx, struct kdirent *d);
int  vfs_mkdir(const char *abs);
int  vfs_unlink(const char *abs);
int  vfs_commit(const char *abs, const void *buf, u32 n);
long vfs_pread(const struct vnode *vn, u32 off, void *buf, size_t n);
extern const struct fsops slab_ops, ram_ops, proc_ops;
int  slabfs_mount(void);
void slabfs_info(void);
long slabfs_compact(void); 
int slabfs_check(void);
void slab_space(u32 *free_sectors, u32 *total_sectors);
void ramfs_init(void);

/* io.c: file objects, fd tables, pipes */
enum { F_NONE, F_FILE, F_TTY, F_PIPE_R, F_PIPE_W, F_MEM, F_NULL };
struct pipe;
struct fobj {
    int type, ref, flags;
    struct vnode vn; u32 pos;                    /* F_FILE */
    int term;                                    /* F_TTY */
    struct pipe *pipe;                           /* F_PIPE_* */
    u8 *buf; u32 size, cap; char *commit;        /* F_MEM (commit = write-back path) */
};
struct fobj *fo_new(int type);
struct fobj *fo_ref(struct fobj *f);
void  fo_put(struct fobj *f);
long  fo_read(struct fobj *f, void *buf, size_t n);
long  fo_write(struct fobj *f, const void *buf, size_t n);
int   fo_pipe(struct fobj **r, struct fobj **w);
int   fo_slab_busy(void);
void  io_init(void);
long  io_read(int fd, void *buf, size_t n);
long  io_write(int fd, const void *buf, size_t n);
int   io_open(const char *abs, int flags);
int   io_close(int fd);
int   io_dup2(int o, int n);
int   io_pipe(int fds[2]);
struct proc;
int   fd_install(struct proc *p, struct fobj *f);
void  kputc(int c);
void  kputs(const char *s);

/* sched.c: tasks (threads) + processes */
enum { T_FREE, T_RUN, T_SLEEP, T_BLOCK, T_ZOMBIE };
enum { P_FREE, P_RUN, P_ZOMBIE };
struct proc;
struct task {
    int tid, state, user, exit_code;
    uintptr_t saved_sp; u8 *stack; size_t stack_sz;
    u64 wake_ticks; const void *chan;
    u64 cycles;
    void (*fn)(void *); void *arg;
    struct proc *proc; char name[16];
};
struct shell;
struct proc {
    int pid, ppid, pgid, state, status, term, nthreads, argc;
    char name[24], cwd[128];
    u8 *image; size_t image_sz; u64 entry;
    int (*kfn)(int, char **);
    char **argv; void *argblk;
    struct fobj *fd[NFD];
    struct shell *sh;
    u64 start_ticks;
};
struct spawn {
    const char *path;                            /* ELF file (abs) ... */
    int (*kfn)(int, char **);                    /* ... or a kernel function (builtin) */
    const char *name; int argc; char **argv;
    struct fobj *io[3];                          /* NULL = inherit */
    int pgid;                                    /* 0 = own group */
};
extern struct task tasks[NTASK];
extern struct proc procs[NPROC];
extern struct task *cur;
extern u64 clock_khz, boot_ticks, ctx_switches, sys_calls;
void sched_init(void);
void schedule(void);
void block_on(const void *chan);
void wake(const void *chan);
void sleep_ms(u64 ms);
u64  uptime_ms(void);
int  proc_spawn(const struct spawn *sp);
int  proc_wait(int pid, int *status, int nohang);
int  proc_kill_pid(int pid, int code);
int  proc_kill_pgid(int pgid, int code);
void proc_exit(int code) __attribute__((noreturn));
void task_exit(int code) __attribute__((noreturn));
int  thread_create(void (*fn)(void *), void *arg);
int  thread_join(int tid);
void thread_exit(void) __attribute__((noreturn));
void sem_wait(volatile int *s);
void sem_post(volatile int *s);
int  sched_load(void);                           /* % busy since last call */
struct proc *proc_by_pid(int pid);
void sched_idle_cycles(u64 *idle, u64 *total);

/* elf.c */
int arch_elf_load(const char *abs, u8 **image, size_t *sz, u64 *entry);

/* procfs.c */
void procfs_note_crash(const char *s);

/* shell.c */
struct shell *shell_new(int term);
int shell_kmain(int argc, char **argv);
const char *env_get(const char *name);          /* via current process's shell */
extern const struct kapi kapi_table;
void api_proc_main(void *arg);
#endif
