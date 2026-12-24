#include "kernel.h"
/* kapi table: every entry runs the kernel with interrupts masked (so kernel code never re-enters),
 * then restores the caller's IF. Blocking calls simply switch tasks inside the critical section. */
#define ENTER                                                                                                                                                                                                                                                 \
    interrupts_disable();                                                                                                                                                                                                                                     \
    sys_calls++
#define LEAVE interrupts_enable()

static int abs_(const char *p, char *out) { return vfs_abspath(cur->proc->cwd, p, out, KPATH_MAX); }
#define SYS(T, n, args, ...)                                                                                                                                                                                                                                  \
    static T n args {                                                                                                                                                                                                                                         \
        ENTER;                                                                                                                                                                                                                                                \
        T r = __VA_ARGS__;                                                                                                                                                                                                                                    \
        LEAVE;                                                                                                                                                                                                                                                \
        return r;                                                                                                                                                                                                                                             \
    }
#define VSYS(n, args, ...)                                                                                                                                                                                                                                    \
    static void n args {                                                                                                                                                                                                                                      \
        ENTER;                                                                                                                                                                                                                                                \
        __VA_ARGS__;                                                                                                                                                                                                                                          \
        LEAVE;                                                                                                                                                                                                                                                \
    }
/* resolve p against the cwd, then call f on the absolute path */
static int on_path(const char *p, int (*f)(const char *)) {
    ENTER;
    char a[KPATH_MAX];
    int r = abs_(p, a);
    if (!r) r = f(a);
    LEAVE;
    return r;
}

VSYS(w_putc, (int c), char ch = (char)c; io_write(1, &ch, 1))
VSYS(w_puts, (const char *s), kputs(s))
static int w_printf(const char *f, ...) {
    char b[512];
    va_list ap;
    va_start(ap, f);
    int n = kvsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    ENTER;
    io_write(1, b, n);
    LEAVE;
    return n;
}
SYS(long, w_read, (int fd, void *b, usize n), io_read(fd, b, n))
SYS(long, w_write, (int fd, const void *b, usize n), io_write(fd, b, n))
SYS(int, w_close, (int fd), io_close(fd))
SYS(int, w_dup2, (int o, int n), io_dup2(o, n))
SYS(int, w_pipe, (int fds[2]), io_pipe(fds))
SYS(int, w_isatty, (int fd), io_isatty(fd))
static int w_open(const char *p, int fl) {
    ENTER;
    char a[KPATH_MAX];
    int r = abs_(p, a);
    if (!r) r = io_open(a, fl);
    LEAVE;
    return r;
}
static int w_readdir(const char *p, int i, struct kdirent *d) {
    ENTER;
    char a[KPATH_MAX];
    int r = abs_(p, a);
    if (!r) r = vfs_readdir(a, i, d);
    LEAVE;
    return r;
}
static void fill_st(const struct vnode *vn, struct kstat *st) {
    st->size = vn->size;
    st->mtime = vn->mtime;
    st->ctime = vn->ctime;
    st->ino = vn->ino;
    st->mode = vn->mode;
    st->type = vn->type;
}
static int w_stat(const char *p, struct kstat *st) {
    ENTER;
    char a[KPATH_MAX];
    struct vnode vn;
    int r = abs_(p, a);
    if (!r) r = vfs_stat(a, &vn);
    if (!r) fill_st(&vn, st);
    LEAVE;
    return r;
}
static int w_lstat(const char *p, struct kstat *st) {
    ENTER;
    char a[KPATH_MAX];
    struct vnode vn;
    int r = abs_(p, a);
    if (!r) r = vfs_lstat(a, &vn);
    if (!r) fill_st(&vn, st);
    LEAVE;
    return r;
}
static int w_rename(const char *o, const char *n) {
    ENTER;
    char oa[KPATH_MAX], na[KPATH_MAX];
    int r = abs_(o, oa);
    if (!r) r = abs_(n, na);
    if (!r) r = vfs_rename(oa, na);
    LEAVE;
    return r;
}
static int w_chmod(const char *p, u32 mode) {
    ENTER;
    char a[KPATH_MAX];
    int r = abs_(p, a);
    if (!r) r = vfs_chmod(a, mode);
    LEAVE;
    return r;
}
static int w_symlink(const char *target, const char *linkpath) {
    ENTER;
    char a[KPATH_MAX];
    int r = abs_(linkpath, a);
    if (!r) r = vfs_symlink(target, a);
    LEAVE;
    return r;
}
static long w_readlink(const char *p, char *buf, usize n) {
    ENTER;
    char a[KPATH_MAX];
    long r = abs_(p, a);
    if (!r) r = vfs_readlink(a, buf, n);
    LEAVE;
    return r;
}
SYS(int, w_fstat, (int fd, struct kstat *st), io_fstat(fd, st))
SYS(int, w_ftruncate, (int fd, u64 size), io_ftruncate(fd, size))
SYS(int, w_fsync, (int fd), io_fsync(fd))
static u64 w_time(void) { return unix_time(); }
static int w_mkdir(const char *p) { return on_path(p, vfs_mkdir); }
static int w_unlink(const char *p) { return on_path(p, vfs_unlink); }
SYS(int, w_abspath, (const char *p, char *o, usize n), vfs_abspath(cur->proc->cwd, p, o, n))
static const char *w_getenv(const char *n) {
    if (!strcmp(n, "PWD")) return cur->proc->cwd;
    if (!strcmp(n, "USER")) return "root";
    if (!strcmp(n, "HOME")) return "/home";
    return 0;
}
SYS(void *, w_malloc, (usize n), kmalloc(n))
VSYS(w_free, (void *p), kfree(p))
SYS(void *, w_realloc, (void *p, usize n), krealloc(p, n))
SYS(int, w_getkey, (void), term_pop(cur->proc->term, 1))
SYS(int, w_pollkey, (void), term_pop(cur->proc->term, 0))
VSYS(w_tty_size, (int *w, int *h), term_size(cur->proc->term, w, h))
static u64 w_ms(void) { return uptime_ms(); }
static u64 w_clock_ticks(void) { return clock_counter(); }
static u64 w_clock_khz(void) { return clock_khz; }
VSYS(w_sleep, (u64 ns), sleep_ns(ns))
VSYS(w_yield, (void), schedule())
static int w_getpid(void) { return cur->proc->pid; }
static int w_gettid(void) { return cur->tid; }
static int w_spawn(const char *path, char **argv, int f0, int f1, int f2) {
    ENTER;
    char a[KPATH_MAX];
    int r = abs_(path, a);
    if (!r) {
        int argc = 0;
        while (argv && argv[argc]) argc++;
        struct spawn sp = {.path = a, .name = "", .argc = argc, .argv = argv, .pgid = cur->proc->spawn_pgid};
        const char *nm = argv && argv[0] ? argv[0] : path;
        const char *b = nm;
        for (const char *q = nm; *q; q++)
            if (*q == '/') b = q + 1;
        sp.name = b;
        int fds[3] = {f0, f1, f2};
        for (int i = 0; i < 3; i++)
            if (fds[i] >= 0 && fds[i] < NFD) sp.io[i] = cur->proc->fd[fds[i]];
        r = proc_spawn(&sp);
    }
    LEAVE;
    return r;
}
SYS(int, w_wait, (int pid, int *status), proc_wait(pid, status, 0))
SYS(int, w_waitpid, (int pid, int *status, int flags), proc_wait(pid, status, flags))
SYS(int, w_kill, (int pid), proc_kill_pid(pid, 137))
static void w_exit(int c) {
    interrupts_disable();
    sys_calls++;
    proc_exit(c);
}
SYS(int, w_tcreate, (void (*fn)(void *), void *a), thread_create(fn, a))
SYS(int, w_tjoin, (int t), thread_join(t))
static void w_texit(void) {
    interrupts_disable();
    task_exit(0);
}
VSYS(w_semw, (volatile int *s), sem_wait(s))
VSYS(w_semp, (volatile int *s), sem_post(s))
static int w_chdir(const char *p) {
    ENTER;
    char a[KPATH_MAX];
    struct vnode vn;
    int r = abs_(p, a);
    if (!r) r = vfs_stat(a, &vn);
    if (!r && vn.type != KT_DIR) r = E_NOTDIR;
    if (!r) strlcpy(cur->proc->cwd, a, sizeof cur->proc->cwd);
    LEAVE;
    return r;
}
static void w_set_foreground(int pid) {
    ENTER;
    cur->proc->spawn_pgid = pid;
    if (pid > 0) {
        struct proc *p = proc_by_pid(pid);
        if (p) p->spawn_pgid = p->pgid;
    }
    term_set_fg(cur->proc->term, pid);
    LEAVE;
}

static long w_seek(int fd, long off, int whence) {
    ENTER;
    long r = io_seek(fd, off, whence);
    LEAVE;
    return r;
}
static int w_mount(const char *src, const char *target, const char *type, int flags) {
    ENTER;
    char s[KPATH_MAX], t[KPATH_MAX];
    int r = *target == '/' ? abs_(src, s) : E_INVAL;
    if (!r) r = abs_(target, t);
    if (!r) r = vfs_mount(s, t, type, flags);
    LEAVE;
    return r;
}
static int w_umount(const char *target) {
    ENTER;
    char t[KPATH_MAX];
    int r = abs_(target, t);
    if (!r) r = vfs_umount(t);
    LEAVE;
    return r;
}

const struct kapi kapi_table = {KAPI_VERSION, w_putc,           w_puts, w_printf,      w_read,      w_write, w_open,  w_close,  w_dup2,   w_pipe,    w_readdir,  w_stat,      w_mkdir, w_unlink, w_abspath, w_getenv, w_malloc, w_free, w_realloc, w_getkey,
                                w_pollkey,    w_tty_size,       w_ms,   w_clock_ticks, w_clock_khz, w_sleep, w_yield, w_getpid, w_gettid, w_spawn,   w_wait,     w_waitpid,   w_kill,  w_exit,   w_tcreate, w_tjoin,  w_texit,  w_semw, w_semp,    kstrerror,
                                w_chdir,      w_set_foreground, w_seek, w_mount,       w_umount,    w_fstat, w_lstat, w_rename, w_chmod,  w_symlink, w_readlink, w_ftruncate, w_fsync, w_time,   w_isatty};

/* first thing a program's main thread runs (user=1 => IF=1) */
void api_proc_main(void *arg) {
    struct proc *p = arg;
    int (*entry)(int, char **, const struct kapi *) = (void *)(uptr)p->entry;
    int rc = entry(p->argc, p->argv, &kapi_table);
    w_exit(rc);
}
