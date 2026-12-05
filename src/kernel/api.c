#include "kernel.h"
/* kapi table: every entry runs the kernel with interrupts masked (so kernel code never re-enters),
 * then restores the caller's IF. Blocking calls simply switch tasks inside the critical section. */
#define ENTER u64 _f = irq_save(); sys_calls++
#define LEAVE irq_restore(_f)

static i32 abs_(const char *p, char *out){ return vfs_abspath(cur->proc->cwd, p, out, 128); }
#define SYS(T, n, args, ...) static T n args { ENTER; T r = __VA_ARGS__; LEAVE; return r; }
#define VSYS(n, args, ...) static void n args { ENTER; __VA_ARGS__; LEAVE; }
/* resolve p against the cwd, then call f on the absolute path */
static i32 on_path(const char *p, i32 (*f)(const char *)){ ENTER; char a[128]; i32 r = abs_(p, a); if (!r) r = f(a); LEAVE; return r; }

VSYS(w_putc, (i32 c), char ch = (char)c; io_write(1, &ch, 1))
VSYS(w_puts, (const char *s), kputs(s))
static i32  w_printf(const char *f, ...){
    char b[512]; va_list ap; va_start(ap, f); i32 n = kvsnprintf(b, sizeof b, f, ap); va_end(ap);
    ENTER; kputs(b); LEAVE; return n;
}
SYS(i64, w_read, (i32 fd, void *b, usize n), io_read(fd, b, n))
SYS(i64, w_write, (i32 fd, const void *b, usize n), io_write(fd, b, n))
SYS(i32, w_close, (i32 fd), io_close(fd))
SYS(i32, w_dup, (i32 o), io_dup(o))
SYS(i32, w_dup2, (i32 o, i32 n), io_dup2(o, n))
SYS(i64, w_lseek, (i32 fd, i64 off, i32 wh), io_lseek(fd, off, wh))
SYS(i32, w_pipe, (i32 fds[2]), io_pipe(fds))
static i32  w_open(const char *p, i32 fl){ ENTER; char a[128]; i32 r = abs_(p, a); if (!r) r = io_open(a, fl); LEAVE; return r; }
static i32  w_readdir(const char *p, i32 i, struct kdirent *d){ ENTER; char a[128]; i32 r = abs_(p, a); if (!r) r = vfs_readdir(a, i, d); LEAVE; return r; }
static i32  w_stat(const char *p, struct kstat *st){
    ENTER; char a[128]; struct vnode vn; i32 r = abs_(p, a); if (!r) r = vfs_stat(a, &vn);
    if (!r) { st->size = vn.size; st->type = vn.type; } LEAVE; return r;
}
static i32  w_mkdir(const char *p){ return on_path(p, vfs_mkdir); }
static i32  w_unlink(const char *p){ return on_path(p, vfs_unlink); }
SYS(i32, w_abspath, (const char *p, char *o, usize n), vfs_abspath(cur->proc->cwd, p, o, n))
static const char *w_getenv(const char *n){ if(!strcmp(n,"PWD"))return cur->proc->cwd; if(!strcmp(n,"USER"))return "root"; if(!strcmp(n,"HOME"))return "/home"; return 0; }
SYS(void *, w_malloc, (usize n), kmalloc(n))
VSYS(w_free, (void *p), kfree(p))
SYS(void *, w_realloc, (void *p, usize n), krealloc(p, n))
SYS(i32, w_getkey, (void), term_pop(cur->proc->term, 1))
SYS(i32, w_pollkey, (void), term_pop(cur->proc->term, 0))
VSYS(w_tty_size, (i32 *w, i32 *h), term_size(cur->proc->term, w, h))
static u64 w_ms(void){ return uptime_ms(); }
static u64 w_clock_ticks(void){ return clock_counter(); }
static u64 w_clock_khz(void){ return clock_khz; }
VSYS(w_sleep, (u32 ms), sleep_ms(ms))
VSYS(w_yield, (void), schedule())
static i32  w_getpid(void){ return cur->proc->pid; }
static i32  w_gettid(void){ return cur->tid; }
static i32  w_spawn(const char *path, char **argv, i32 f0, i32 f1, i32 f2){
    ENTER; char a[128]; i32 r = abs_(path, a);
    if (!r) {
        i32 argc = 0; while (argv && argv[argc]) argc++;
        struct spawn sp = { .path = a, .name = "", .argc = argc, .argv = argv, .pgid = cur->proc->spawn_pgid };
        const char *nm = argv && argv[0] ? argv[0] : path; const char *b = nm; for (const char *q = nm; *q; q++) if (*q == '/') b = q + 1;
        sp.name = b;
        i32 fds[3] = { f0, f1, f2 };
        for (i32 i = 0; i < 3; i++) if (fds[i] >= 0 && fds[i] < NFD) sp.io[i] = cur->proc->fd[fds[i]];
        r = proc_spawn(&sp);
    }
    LEAVE; return r;
}
SYS(i32, w_wait, (i32 pid, i32 *st), proc_wait(pid, st, 0))
SYS(i32, w_waitpid, (i32 pid, i32 *st, i32 o), proc_wait(pid, st, o))
SYS(i32, w_fork, (void), proc_fork())
static i32 w_exec(const char *p, char **av){ ENTER; char a[128]; i32 r = abs_(p, a); if (!r) r = proc_exec(a, av); LEAVE; return r; }
static i32 w_getppid(void){ return cur->proc->ppid; }
static i32 w_getpgrp(void){ return cur->proc->pgid; }
SYS(i32, w_setpgid, (i32 p, i32 g), proc_setpgid(p, g))
SYS(i32, w_isatty, (i32 fd), io_isatty(fd))
static i32 w_getcwd(char *b, usize n){ ENTER; usize z = strlen(cur->proc->cwd) + 1; i32 r = !n || z > n ? E_NOSPC : (memcpy(b, cur->proc->cwd, z), 0); LEAVE; return r; }
static i32 w_kill(i32 pid){
    ENTER; i32 r=pid>0?proc_kill_pid(pid,137):pid==INT32_MIN?E_INVAL:proc_kill_pgid(pid?-pid:cur->proc->pgid,137);
    if(pid<=0&&r>0)r=0;else if(pid<=0&&!r)r=E_SRCH; LEAVE; return r;
}
static void w_exit(i32 c){ interrupts_disable(); sys_calls++; proc_exit(c); }
SYS(i32, w_tcreate, (void (*fn)(void *), void *a), thread_create(fn, a))
SYS(i32, w_tjoin, (i32 t), thread_join(t))
static void w_texit(void){ interrupts_disable(); task_exit(0); }
VSYS(w_semw, (volatile i32 *s), sem_wait(s))
VSYS(w_semp, (volatile i32 *s), sem_post(s))
static i32 w_chdir(const char *p){
    ENTER; char a[128]; struct vnode vn; i32 r = abs_(p, a);
    if (!r) r = vfs_stat(a, &vn);
    if (!r && vn.type != KT_DIR) r = E_NOTDIR;
    if (!r) strlcpy(cur->proc->cwd, a, sizeof cur->proc->cwd);
    LEAVE; return r;
}
static void w_set_foreground(i32 pid){ ENTER; cur->proc->spawn_pgid=pid; if(pid>0){struct proc *p=proc_by_pid(pid);if(p)p->spawn_pgid=p->pgid;} term_set_fg(cur->proc->term,pid); LEAVE; }

const struct kapi kapi_table = {
    KAPI_VERSION, w_putc, w_puts, w_printf, w_read, w_write, w_open, w_close, w_dup2, w_pipe,
    w_readdir, w_stat, w_mkdir, w_unlink, w_abspath, w_getenv, w_malloc, w_free, w_realloc,
    w_getkey, w_pollkey, w_tty_size, w_ms, w_clock_ticks, w_clock_khz, w_sleep, w_yield,
    w_getpid, w_gettid, w_spawn, w_wait, w_kill, w_exit, w_tcreate, w_tjoin, w_texit, w_semw, w_semp, kstrerror, w_chdir, w_set_foreground,
    w_fork, w_exec, w_waitpid, w_getppid, w_getpgrp, w_setpgid, w_isatty, w_getcwd, w_dup, w_lseek
};

/* first thing a program's main thread runs (user=1 => IF=1) */
void api_proc_main(void *arg){
    struct proc *p = arg;
    i32 (*entry)(i32, char **, const struct kapi *) = (void *)(uptr)p->entry;
    i32 rc = entry(p->argc, p->argv, &kapi_table);
    w_exit(rc);
}
