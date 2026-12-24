#ifndef ULIB_H
#define ULIB_H
#include <pebble/kapi.h>
extern const struct kapi *k;
struct vnode {
    u64 size;
    u64 mtime;
    u64 ctime;
    u32 ino;
    u32 mode;
    u8 type;
};
struct fobj { int fd, refs, own; };
#define printf(...) k->printf(__VA_ARGS__)
#define puts(s) k->puts(s)
#define putchar(c) k->putc(c)
#define ESC "\x1b"
#define CLS ESC "[2J" ESC "[H"
int main(int argc, char **argv);
void *memset(void *d, int c, usize n);
void *memcpy(void *d, const void *s, usize n);
void *memmove(void *d, const void *s, usize n);
int memcmp(const void *a, const void *b, usize n);
usize strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, usize n);
char *strchr(const char *s, int c);
usize strlcpy(char *d, const char *s, usize n);
static inline usize appendn(char *d, usize cap, const char *s, usize n) {
    usize len = strlen(d), i = 0;
    if (len >= cap) return len;
    while (i < n && s[i] && len + i + 1 < cap) {
        d[len + i] = s[i];
        i++;
    }
    d[len + i] = 0;
    return len + i;
}
static inline usize append(char *d, usize cap, const char *s) { return appendn(d, cap, s, strlen(s)); }
static inline void join3(char *d, usize cap, const char *a, const char *b, const char *c) {
    strlcpy(d, a, cap);
    append(d, cap, b);
    append(d, cap, c);
}
static inline void candidate(char *d, usize cap, const char *name, int dir) {
    strlcpy(d, name, cap);
    if (dir) append(d, cap, "/");
}
static inline usize utoa(unsigned long v, unsigned base, char *out, usize cap) {
    char t[24];
    usize n = 0;
    do {
        unsigned d = v % base;
        t[n++] = d < 10 ? '0' + d : 'a' + d - 10;
        v /= base;
    } while (v && n < sizeof t);
    if (!cap) return n;
    usize len = n < cap - 1 ? n : cap - 1;
    for (usize i = 0; i < len; i++) out[i] = t[n - i - 1];
    out[len] = 0;
    return n;
}
static inline void itoa(long v, char *out, usize cap) {
    unsigned long n = v < 0 ? 0UL - (unsigned long)v : (unsigned long)v;
    if (v < 0 && cap) {
        *out++ = '-';
        cap--;
    }
    utoa(n, 10, out, cap);
}
static inline int atoi(const char *s) {
    int n = 0, neg = 0;
    if (*s == '-') {
        neg = 1;
        s++;
    }
    while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
    return neg ? -n : n;
}
static inline unsigned long atoul(const char *s, int base) {
    unsigned long n = 0;
    if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (;; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 99;
        if (d >= base) break;
        n = n * base + d;
    }
    return n;
}
static inline char *strstr(const char *h, const char *n) {
    usize nl = strlen(n);
    if (!nl) return (char *)h;
    for (; *h; h++) {
        usize i = 0;
        while (i < nl && h[i] == n[i]) i++;
        if (i == nl) return (char *)h;
        if (!h[i]) return 0;
    }
    return 0;
}
static inline void *malloc(usize n) { return k->malloc(n); }
static inline void free(void *p) { k->free(p); }
static inline void *realloc(void *p, usize n) { return k->realloc(p, n); }
static inline void *calloc(usize n, usize size) {
    if (size && n > (~(usize)0) / size) return 0;
    usize z = n * size;
    void *p = malloc(z);
    return p ? memset(p, 0, z) : 0;
}
static inline int getpid(void) { return k->getpid(); }
static inline int gettid(void) { return k->gettid(); }
static inline int open(const char *p, int flags) { return k->open(p, flags); }
static inline long lseek(int fd, long off, int whence) { return k->seek(fd, off, whence); }
static inline int mountfs(const char *src, const char *target, const char *type, int flags) { return k->mount(src, target, type, flags); }
static inline int umountfs(const char *target) { return k->umount(target); }
static inline int close(int fd) { return k->close(fd); }
static inline int dup2(int oldfd, int newfd) { return k->dup2(oldfd, newfd); }
static inline int unlink(const char *p) { return k->unlink(p); }
static inline int mkdir(const char *p) { return k->mkdir(p); }
static inline int chdir(const char *p) { return k->chdir(p); }
static inline void set_foreground(int pid) { k->set_foreground(pid); }
static inline const char *getenv(const char *name) { return k->getenv(name); }
static inline const char *strerror(int e) { return k->strerror(e); }
static inline long read(int fd, void *b, usize n) { return k->read(fd, b, n); }
static inline long write(int fd, const void *b, usize n) { return k->write(fd, b, n); }
static inline int pipe(int fds[2]) { return k->pipe(fds); }
static inline int readdir(const char *p, int i, struct kdirent *d) { return k->readdir(p, i, d); }
static inline int isatty(int fd) { return k->isatty(fd); }
static inline int stat(const char *p, struct kstat *st) { return k->stat(p, st); }
static inline int fstat(int fd, struct kstat *st) { return k->fstat(fd, st); }
static inline int lstat(const char *p, struct kstat *st) { return k->lstat(p, st); }
static inline int rename(const char *o, const char *n) { return k->rename(o, n); }
static inline int chmod(const char *p, u32 mode) { return k->chmod(p, mode); }
static inline int symlink(const char *target, const char *linkpath) { return k->symlink(target, linkpath); }
static inline long readlink(const char *p, char *buf, usize n) { return k->readlink(p, buf, n); }
static inline int ftruncate(int fd, u64 size) { return k->ftruncate(fd, size); }
static inline int fsync(int fd) { return k->fsync(fd); }
static inline u64 time_sec(void) { return k->time(); }
static inline int abspath(const char *p, char *out, usize n) { return k->abspath(p, out, n); }
static inline int getkey(void) { return k->getkey(); }
static inline int pollkey(void) { return k->pollkey(); }
static inline void tty_size(int *w, int *h) { k->tty_size(w, h); }
static inline u64 clock_ms(void) { return k->ms(); }
static inline u64 clock_ticks(void) { return k->clock_ticks(); }
static inline u64 clock_khz(void) { return k->clock_khz(); }
static inline void yield(void) { k->yield(); }
/* nanosleep: rem is never filled (sleeps are not interruptible); MSEC(n) = timespec for n
 * milliseconds */
struct timespec { long tv_sec, tv_nsec; };
#define MSEC(n) (&(struct timespec){(n) / 1000, (n) % 1000 * 1000000L})
static inline int nanosleep(const struct timespec *req, struct timespec *rem) {
    (void)rem;
    k->sleep_ns((u64)req->tv_sec * 1000000000ULL + (u64)req->tv_nsec);
    return 0;
}
static inline int spawn(const char *p, char **av, int f0, int f1, int f2) { return k->spawn(p, av, f0, f1, f2); }
static inline int wait(int pid, int *st) { return k->wait(pid, st); }
static inline int waitpid(int pid, int *st, int flags) { return k->waitpid(pid, st, flags); }
static inline int kill(int pid) { return k->kill(pid); }
static inline int thread_create(void (*fn)(void *), void *arg) { return k->thread_create(fn, arg); }
static inline int thread_join(int tid) { return k->thread_join(tid); }
static inline void sem_wait(volatile int *s) { k->sem_wait(s); }
static inline void sem_post(volatile int *s) { k->sem_post(s); }
static inline u32 api_version(void) { return k->version; }
static inline int vfs_abspath(const char *cwd, const char *p, char *out, usize n) {
    (void)cwd;
    return abspath(p, out, n);
}
static inline int vfs_stat(const char *p, struct vnode *vn) { return stat(p, (struct kstat *)vn); }
static inline int vfs_readdir(const char *p, int i, struct kdirent *d) { return readdir(p, i, d); }
/* Shared libc-like helpers used by the standalone utilities. */
static inline long writeall(int fd, const void *buf, usize n) {
    const char *p = buf;
    for (usize i = 0; i < n;) {
        long r = write(fd, p + i, n - i);
        if (r <= 0) return r < 0 ? r : E_IO;
        i += (usize)r;
    }
    return 0;
}
static inline int die(int rc, const char *s) {
    writeall(2, s, strlen(s));
    return rc;
}
static inline void errmsg(const char *cmd, const char *path, const char *msg) {
    writeall(2, cmd, strlen(cmd));
    writeall(2, ": ", 2);
    writeall(2, path, strlen(path));
    writeall(2, ": ", 2);
    writeall(2, msg, strlen(msg));
    writeall(2, "\n", 1);
}
static inline void errfile(const char *cmd, const char *path, int e) { errmsg(cmd, path, strerror(e)); }
static inline int is_dir(const char *p) {
    struct vnode v;
    return !vfs_stat(p, &v) && v.type == KT_DIR;
}
static inline void base_name(const char *s, char *b, usize cap) {
    if (!cap) return;
    usize n = strlen(s);
    while (n > 1 && s[n - 1] == '/') n--;
    usize i = n;
    while (i && s[i - 1] != '/') i--;
    usize z = n - i;
    if (z >= cap) z = cap - 1;
    memcpy(b, s + i, z);
    b[z] = 0;
}
static inline int path_join(char *out, usize cap, const char *dir, const char *name) {
    usize a = strlen(dir), b = strlen(name), slash = a && dir[a - 1] != '/';
    if (!cap || a >= cap || slash > cap - a - 1 || b > cap - a - slash - 1) return -1;
    memcpy(out, dir, a);
    if (slash) out[a++] = '/';
    memcpy(out + a, name, b + 1);
    return 0;
}
static inline long copyfd(int in, int out) {
    char *b = malloc(512);
    if (!b) return E_NOMEM;
    long n, r = 0;
    while ((n = read(in, b, 512)) > 0)
        if ((r = writeall(out, b, (usize)n)) < 0) break;
    if (!r && n < 0) r = n;
    free(b);
    return r;
}
static inline int parse_ulong(const char *s, unsigned base, unsigned long *out) {
    if (!s || !*s || base < 2 || base > 16) return 0;
    if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    if (!*s) return 0;
    unsigned long v = 0;
    for (; *s; s++) {
        unsigned d = *s >= '0' && *s <= '9' ? (unsigned)(*s - '0') : *s >= 'a' && *s <= 'f' ? (unsigned)(*s - 'a' + 10) : *s >= 'A' && *s <= 'F' ? (unsigned)(*s - 'A' + 10) : base;
        if (d >= base || v > (~0UL - d) / base) return 0;
        v = v * base + d;
    }
    *out = v;
    return 1;
}
static inline int parse_num(const char *s, unsigned base, int hex, int suffix, unsigned long *out) {
    usize n = strlen(s);
    unsigned long mul = 1;
    char c;
    if (suffix && n && (c = s[n - 1]) && (c == 'b' || c == 'B' || c == 'k' || c == 'K' || c == 'm' || c == 'M')) {
        mul = c == 'b' ? 512UL : c == 'B' ? 1UL : (c == 'k' || c == 'K') ? 1024UL : 1048576UL;
        n--;
    }
    char t[32];
    if (n >= sizeof t) return 0;
    memcpy(t, s, n);
    t[n] = 0;
    if (hex && n >= 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) base = 16;
    unsigned long v;
    if (!parse_ulong(t, base, &v) || v > ~0UL / mul) return 0;
    *out = v * mul;
    return 1;
}
static inline int parse_size(const char *s, unsigned base, unsigned long *out) { return parse_num(s, base, 0, base != 16, out); }
static inline int parse_size_auto(const char *s, unsigned long *out) { return parse_num(s, 10, 1, 1, out); }
static inline int parse_long(const char *s, long *out) {
    int neg = 0;
    unsigned long v, lim = (~0UL >> 1);
    if (*s == '+' || *s == '-') {
        neg = *s == '-';
        s++;
    }
    if (!parse_ulong(s, 10, &v) || v > lim + (unsigned long)neg) return 0;
    *out = neg ? (v == lim + 1 ? -(long)lim - 1 : -(long)v) : (long)v;
    return 1;
}
static inline int ask_yesno(const char *prompt) {
    writeall(2, prompt, strlen(prompt));
    char c = 0, ch;
    int first = 1;
    while (read(0, &ch, 1) == 1) {
        if (first) {
            c = ch;
            first = 0;
        }
        if (ch == '\n') break;
    }
    return c == 'y' || c == 'Y';
}
static inline int fopen(const char *p, int flags, struct fobj **out) {
    int fd = open(p, flags);
    if (fd < 0) return fd;
    struct fobj *f = malloc(sizeof *f);
    if (!f) {
        close(fd);
        return E_NOMEM;
    }
    *f = (struct fobj){fd, 1, 1};
    *out = f;
    return 0;
}
static inline long fread(struct fobj *f, void *b, usize n) { return read(f->fd, b, n); }
static inline struct fobj *fref(struct fobj *f) {
    f->refs++;
    return f;
}
static inline void fclose(struct fobj *f) {
    if (f && --f->refs == 0 && f->own) {
        close(f->fd);
        free(f);
    }
}
static inline int pipe_files(struct fobj **r, struct fobj **w) {
    int fds[2], e = pipe(fds);
    if (e) return e;
    struct fobj *a = malloc(sizeof *a), *b = malloc(sizeof *b);
    if (!a || !b) {
        close(fds[0]);
        close(fds[1]);
        free(a);
        free(b);
        return E_NOMEM;
    }
    *a = (struct fobj){fds[0], 1, 1};
    *b = (struct fobj){fds[1], 1, 1};
    *r = a;
    *w = b;
    return 0;
}
static inline int fd_save(int fd) {
    int fds[2], r = pipe(fds);
    if (r) return r;
    close(fds[1]);
    if (dup2(fd, fds[0]) < 0) {
        close(fds[0]);
        return E_BADF;
    }
    return fds[0];
}
static inline void fd_restore(int saved, int fd) {
    if (saved >= 0) {
        dup2(saved, fd);
        close(saved);
    }
}
static inline void term_write(int term, const char *s, usize n) {
    (void)term;
    writeall(1, s, n);
}
static inline int *term_pending(void) {
    static int key = -1;
    return &key;
}
static inline int term_pop(int term, int wait) {
    (void)term;
    int *p = term_pending();
    if (*p >= 0) {
        int key = *p;
        *p = -1;
        return key;
    }
    return wait ? getkey() : pollkey();
}
static inline int term_intr_take(int term) {
    (void)term;
    int *p = term_pending();
    if (*p >= 0) return 0;
    int key = pollkey();
    if (key == 3) return 1;
    if (key >= 0) *p = key;
    return 0;
}
static inline void term_set_fg(int term, int pgid) {
    (void)term;
    set_foreground(pgid);
}
static inline u64 clock_counter(void) { return clock_ticks(); }
static inline int kill_status(int pid, int code) {
    (void)code;
    return kill(pid);
}
/* read a whole file (or an fd to EOF) into a malloc'd, NUL-terminated buffer */
static inline char *readfd(int fd, usize *len) {
    usize cap = 1024, n = 0;
    char *b = malloc(cap);
    if (!b) return 0;
    for (;;) {
        if (n + 512 >= cap) {
            if (cap > (~(usize)0) / 2) {
                free(b);
                return 0;
            }
            cap *= 2;
            char *nb = realloc(b, cap);
            if (!nb) {
                free(b);
                return 0;
            }
            b = nb;
        }
        long r = read(fd, b + n, cap - n - 1);
        if (r < 0) {
            free(b);
            return 0;
        }
        if (!r) break;
        n += (usize)r;
    }
    b[n] = 0;
    if (len) *len = n;
    return b;
}
static inline char *slurp(const char *path, usize *len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    char *b = readfd(fd, len);
    close(fd);
    return b;
}
/* next whitespace separated token from *p; returns 0 at end */
static inline char *tok(char **p) {
    char *s = *p;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s || *s == '\n') {
        *p = s;
        return 0;
    }
    char *e = s;
    while (*e && *e != ' ' && *e != '\t' && *e != '\n') e++;
    if (*e) *e++ = 0;
    *p = e;
    return s;
}
static inline char *nextline(char **p) {
    char *s = *p;
    if (!*s) return 0;
    char *e = s;
    while (*e && *e != '\n') e++;
    if (*e) *e++ = 0;
    *p = e;
    return s;
}
#endif
