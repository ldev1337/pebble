#include "kernel.h"
/* kapi table: every entry runs the kernel with interrupts masked (so kernel code never re-enters),
 * then restores the caller's IF. Blocking calls simply switch tasks inside the critical section. */
#define ENTER u64 _f = irq_save(); sys_calls++
#define LEAVE irq_restore(_f)

static int abs_(const char *p, char *out){ return vfs_abspath(cur->proc->cwd, p, out, 128); }

static void w_putc(int c){ ENTER; kputc(c); LEAVE; }
static void w_puts(const char *s){ ENTER; kputs(s); LEAVE; }
static int  w_printf(const char *f, ...){
    char b[512]; va_list ap; va_start(ap, f); int n = kvsnprintf(b, sizeof b, f, ap); va_end(ap);
    ENTER; kputs(b); LEAVE; return n;
}
static long w_read(int fd, void *b, size_t n){ ENTER; long r = io_read(fd, b, n); LEAVE; return r; }
static long w_write(int fd, const void *b, size_t n){ ENTER; long r = io_write(fd, b, n); LEAVE; return r; }
static int  w_open(const char *p, int fl){ ENTER; char a[128]; int r = abs_(p, a); if (!r) r = io_open(a, fl); LEAVE; return r; }
static int  w_close(int fd){ ENTER; int r = io_close(fd); LEAVE; return r; }
static int  w_dup2(int o, int n){ ENTER; int r = io_dup2(o, n); LEAVE; return r; }
static int  w_pipe(int fds[2]){ ENTER; int r = io_pipe(fds); LEAVE; return r; }
static int  w_readdir(const char *p, int i, struct kdirent *d){ ENTER; char a[128]; int r = abs_(p, a); if (!r) r = vfs_readdir(a, i, d); LEAVE; return r; }
static int  w_stat(const char *p, struct kstat *st){
    ENTER; char a[128]; struct vnode vn; int r = abs_(p, a); if (!r) r = vfs_stat(a, &vn);
    if (!r) { st->size = vn.size; st->type = vn.type; } LEAVE; return r;
}
static int  w_mkdir(const char *p){ ENTER; char a[128]; int r = abs_(p, a); if (!r) r = vfs_mkdir(a); LEAVE; return r; }
static int  w_unlink(const char *p){ ENTER; char a[128]; int r = abs_(p, a); if (!r) r = vfs_unlink(a); LEAVE; return r; }
static int  w_abspath(const char *p, char *o, size_t n){ ENTER; int r = vfs_abspath(cur->proc->cwd, p, o, n); LEAVE; return r; }
static const char *w_getenv(const char *n){ if(!strcmp(n,"PWD"))return cur->proc->cwd; if(!strcmp(n,"USER"))return "root"; if(!strcmp(n,"HOME"))return "/home"; return 0; }
static void *w_malloc(size_t n){ ENTER; void *r = kmalloc(n); LEAVE; return r; }
static void  w_free(void *p){ ENTER; kfree(p); LEAVE; }
static void *w_realloc(void *p, size_t n){ ENTER; void *r = krealloc(p, n); LEAVE; return r; }
static int  w_getkey(void){ ENTER; int k = term_pop(cur->proc->term, 1); LEAVE; return k; }
static int  w_pollkey(void){ ENTER; int k = term_pop(cur->proc->term, 0); LEAVE; return k; }
static void w_tty_size(int *w, int *h){ ENTER; term_size(cur->proc->term, w, h); LEAVE; }
static uint64_t w_ms(void){ return uptime_ms(); }
static uint64_t w_clock_ticks(void){ return clock_counter(); }
static uint64_t w_clock_khz(void){ return clock_khz; }
static void w_sleep(unsigned ms){ ENTER; sleep_ms(ms); LEAVE; }
static void w_yield(void){ ENTER; schedule(); LEAVE; }
static int  w_getpid(void){ return cur->proc->pid; }
static int  w_gettid(void){ return cur->tid; }
static int  w_spawn(const char *path, char **argv, int f0, int f1, int f2){
    ENTER; char a[128]; int r = abs_(path, a);
    if (!r) {
        int argc = 0; while (argv && argv[argc]) argc++;
        struct spawn sp = { .path = a, .name = "", .argc = argc, .argv = argv, .pgid = cur->proc->spawn_pgid };
        const char *nm = argv && argv[0] ? argv[0] : path; const char *b = nm; for (const char *q = nm; *q; q++) if (*q == '/') b = q + 1;
        sp.name = b;
        int fds[3] = { f0, f1, f2 };
        for (int i = 0; i < 3; i++) if (fds[i] >= 0 && fds[i] < NFD) sp.io[i] = cur->proc->fd[fds[i]];
        r = proc_spawn(&sp);
    }
    LEAVE; return r;
}
static int  w_wait(int pid, int *st){ ENTER; int r = proc_wait(pid, st, 0); LEAVE; return r; }
static int  w_kill(int pid){ ENTER; int r = proc_kill_pid(pid, 137); LEAVE; return r; }
static void w_exit(int c){ interrupts_disable(); sys_calls++; proc_exit(c); }
static int  w_tcreate(void (*fn)(void *), void *a){ ENTER; int r = thread_create(fn, a); LEAVE; return r; }
static int  w_tjoin(int t){ ENTER; int r = thread_join(t); LEAVE; return r; }
static void w_texit(void){ interrupts_disable(); thread_exit(); }
static void w_semw(volatile int *s){ ENTER; sem_wait(s); LEAVE; }
static void w_semp(volatile int *s){ ENTER; sem_post(s); LEAVE; }
static const char *w_strerr(int e){ return kstrerror(e); }
static int w_chdir(const char *p){
    ENTER; char a[128]; struct vnode vn; int r = abs_(p, a);
    if (!r) r = vfs_stat(a, &vn);
    if (!r && vn.type != KT_DIR) r = E_NOTDIR;
    if (!r) strlcpy(cur->proc->cwd, a, sizeof cur->proc->cwd);
    LEAVE; return r;
}
static void w_set_foreground(int pid){ ENTER; cur->proc->spawn_pgid=pid; if(pid>0){struct proc *p=proc_by_pid(pid);if(p)p->spawn_pgid=p->pgid;} term_set_fg(cur->proc->term,pid); LEAVE; }

const struct kapi kapi_table = {
    KAPI_VERSION, w_putc, w_puts, w_printf, w_read, w_write, w_open, w_close, w_dup2, w_pipe,
    w_readdir, w_stat, w_mkdir, w_unlink, w_abspath, w_getenv, w_malloc, w_free, w_realloc,
    w_getkey, w_pollkey, w_tty_size, w_ms, w_clock_ticks, w_clock_khz, w_sleep, w_yield,
    w_getpid, w_gettid, w_spawn, w_wait, w_kill, w_exit, w_tcreate, w_tjoin, w_texit, w_semw, w_semp, w_strerr, w_chdir, w_set_foreground
};

/* first thing a program's main thread runs (user=1 => IF=1) */
void api_proc_main(void *arg){
    struct proc *p = arg;
    int (*entry)(int, char **, const struct kapi *) = (void *)(uintptr_t)p->entry;
    int rc = entry(p->argc, p->argv, &kapi_table);
    w_exit(rc);
}
