#ifndef KERNEL_H
#define KERNEL_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <kapi.h>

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
i32    kvsnprintf(char *b, usize n, const char *f, va_list ap);
i32    ksnprintf(char *b, usize n, const char *f, ...);
i32    kprintf(const char *f, ...);            /* -> stdout of current process */
void   klog(const char *f, ...);               /* -> kernel log ring (+ console) */
const  char *kstrerror(i32 e);
extern char klog_buf[8192]; extern u32 klog_len;

/* arch/x86_64/mem.c + str.c */
void  *memcpy(void *d, const void *s, usize n);
void  *memmove(void *d, const void *s, usize n);
void  *memset(void *d, i32 c, usize n);
i32    memcmp(const void *a, const void *b, usize n);
usize strlen(const char *s);
i32    strcmp(const char *a, const char *b);
i32    strncmp(const char *a, const char *b, usize n);
char  *strchr(const char *s, i32 c);
usize strlcpy(char *d, const char *s, usize n);

/* heap.c */
void  heap_init(void *base, usize size);
void *kmalloc(usize n);
void *kcalloc(usize n, usize m);
void *krealloc(void *p, usize n);
void  kfree(void *p);
void  heap_stats(usize *used, usize *freeb, usize *blocks);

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
void console_cell(i32 index, u16 value);
void console_cursor(i32 position);
void console_write(const char *b, usize n);
void panic(const char *msg);
extern u64 irq_count, tick_count;

/* term.c: 3 virtual terminals, ANSI subset, horizontal split (1..3 panes) */
void term_init(void);
void term_write(i32 t, const char *b, usize n);
void term_layout(i32 n);
void term_size(i32 t, i32 *w, i32 *h);
void term_push(i32 t, i32 key);
i32  term_pop(i32 t, i32 block);                /* raw key, -1 if !block and empty */
i64 term_cooked_read(i32 t, char *buf, usize n);
void term_set_fg(i32 t, i32 pgid);
void input_key(i32 key);
void mux_tick(void);
void term_panic(const char *s);

/* block device */
#define BLOCK_MAX 4
#define PART_MAX 4
struct block_part { u8 type, present, bootable; u32 start, count; };
struct block_dev { char model[41]; u32 sectors; u8 present, root; struct block_part part[PART_MAX]; };
extern struct block_dev block_devs[BLOCK_MAX];
extern u32 block_sectors;
i32  block_init(void);
i32  block_read(u32 lba, u32 count, void *buf);
i32  block_write(u32 lba, u32 count, const void *buf);
i32  block_sync(void);
i32  block_read_dev(i32 id, u32 lba, u32 count, void *buf);
i32  block_write_dev(i32 id, u32 lba, u32 count, const void *buf);
i32  block_sync_dev(i32 id);
i32  block_present(i32 id);
i32  block_mbr_status(i32 id);
#define KT_BLOCK 3

/* vfs */
struct mount; struct vnode; struct fobj;
struct fsops {
    i32   (*lookup)(struct mount *, const char *rel, struct vnode *out);
    i64   (*read)(const struct vnode *, u64 off, void *buf, usize n);
    i64   (*write)(struct vnode *, u64 off, const void *buf, usize n);
    i32   (*readdir)(struct mount *, const char *rel, i32 idx, struct kdirent *d);
    i32   (*create)(struct mount *, const char *rel, struct vnode *out);
    i32   (*truncate)(struct vnode *);
    i32   (*unlink)(struct mount *, const char *rel);
    i32   (*mkdir)(struct mount *, const char *rel);
    i32   (*commit)(struct mount *, const char *rel, const void *buf, u32 n);   /* write-back on close */
    char *(*snapshot)(const char *rel, usize *n);                             /* generated files */
};
struct mount { const char *path; const struct fsops *ops; };
struct vnode { struct mount *mnt; u64 size; u64 lba; i32 idx; u8 type; };
i32  vfs_init(void);
i32  vfs_abspath(const char *cwd, const char *p, char *out, usize n);
i32  vfs_stat(const char *abs, struct vnode *vn);
i32  vfs_open(const char *abs, i32 flags, struct fobj **out);
i32  vfs_readdir(const char *abs, i32 idx, struct kdirent *d);
i32  vfs_mkdir(const char *abs);
i32  vfs_unlink(const char *abs);
i32  vfs_commit(const char *abs, const void *buf, u32 n);
i64 vfs_pread(const struct vnode *vn, u64 off, void *buf, usize n);
extern const struct fsops slab_ops, ram_ops, proc_ops, dev_ops;
i32  slabfs_mount(void);
i64 slabfs_compact(void);
void slab_space(u32 *free_sectors, u32 *total_sectors);

/* io.c: file objects, fd tables, pipes */
enum { F_NONE, F_FILE, F_TTY, F_PIPE_R, F_PIPE_W, F_MEM };
struct pipe;
struct fobj {
    i32 type, ref, flags;
    union {
        struct { struct vnode vn; u64 pos; } file;
        i32 term; 
        struct pipe *pipe;
        struct { u8 *buf; u32 pos, size, cap; char *commit; } mem;
    } u;
};
struct fobj *fo_new(i32 type);
struct fobj *fo_ref(struct fobj *f);
struct proc;
void  fo_put(struct fobj *f);
i64  fo_read(struct fobj *f, void *buf, usize n);
i64  fo_write(struct fobj *f, const void *buf, usize n);
i32   fo_slab_busy(void);
void  io_init(void);
i64  io_read(i32 fd, void *buf, usize n);
i64  io_write(i32 fd, const void *buf, usize n);
i32   io_open(const char *abs, i32 flags);
i32   io_close(i32 fd);
i32   io_dup(i32 o);
i32   io_dup2(i32 o, i32 n);
i64  io_lseek(i32 fd, i64 off, i32 whence);
i32   io_pipe(i32 fds[2]);
i32   io_isatty(i32 fd);
i32   fd_install(struct proc *p, struct fobj *f);
void  kputs(const char *s);

/* sched.c: tasks (threads) + processes */
enum { T_FREE, T_RUN, T_SLEEP, T_BLOCK, T_ZOMBIE };
enum { P_FREE, P_RUN, P_ZOMBIE };
struct proc;
struct task {
    i32 tid, state, user, exit_code;
    i32 queued; struct task *rq_next; struct task *joiner;
    struct proc *wait_proc;
    uptr saved_sp; u8 *stack;
    u64 wake_ticks; const void *chan;
    u64 cycles;
    void (*fn)(void *); void *arg;
    struct proc *proc; char name[16];
};
struct proc {
    i32 pid, ppid, pgid, spawn_pgid, state, status, term, nthreads, argc;
    char name[24], cwd[128];
    u8 *image, *base; u64 entry, image_lo, image_hi, dyn, entry_off; usize stack, arglen;
    i32 (*kfn)(i32, char **);
    char **argv; void *argblk;
    struct fobj *fd[NFD];
    struct task *waiter;
    u64 start_ticks;
};
struct spawn {
    const char *path;                            /* ELF file (abs) ... */
    i32 (*kfn)(i32, char **);                    /* ... or a kernel function (builtin) */
    const char *name; i32 argc; char **argv;
    struct fobj *io[3];                          /* NULL = inherit */
    i32 pgid;                                    /* 0 = own group */
};
extern struct task **tasks; extern usize task_cap;
extern struct proc **procs; extern usize proc_cap;
extern struct task *cur;
extern u64 clock_khz, boot_ticks, ctx_switches, sys_calls;
void sched_init(void);
void schedule(void);
void block_on(const void *chan);
void wake(const void *chan);
void sleep_ms(u64 ms);
u64  uptime_ms(void);
i32  proc_spawn(const struct spawn *sp);
i32  proc_fork(void);
i32  proc_exec(const char *path, char **argv);
i32  proc_wait(i32 pid, i32 *status, i32 options);
i32  proc_setpgid(i32 pid, i32 pgid);
i32  proc_kill_pid(i32 pid, i32 code);
i32  proc_kill_pgid(i32 pgid, i32 code);
void proc_exit(i32 code) __attribute__((noreturn));
void task_exit(i32 code) __attribute__((noreturn));
i32  thread_create(void (*fn)(void *), void *arg);
i32  thread_join(i32 tid);
void sem_wait(volatile i32 *s);
void sem_post(volatile i32 *s);
i32  sched_load(void);                           /* % busy since last call */
struct proc *proc_by_pid(i32 pid);

/* elf.c */
i32 arch_elf_load(const char *abs, u8 **image, u8 **base, usize *stack, u64 *entry, u64 *lo, u64 *hi, u64 *dyn);
i32 arch_elf_clone(const struct proc *src, u8 **image, u8 **base);
i32 arch_fork_stack(uptr *saved_sp, uptr *child_rsp, uptr *parent_rsp, u8 *dst, u8 *src, usize size);
void arch_call_stack(uptr top, void (*fn)(void *), void *arg) __attribute__((noreturn));

/* procfs.c */
void procfs_note_crash(const char *s);

extern const struct kapi kapi_table;
void api_proc_main(void *arg);
#endif
