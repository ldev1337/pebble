#ifndef ULIB_H
#define ULIB_H
#include <kapi.h>
extern const struct kapi *k;
struct vnode { uint32_t size; uint8_t type; };
struct fobj { int fd, refs, own; };
#define printf(...) k->printf(__VA_ARGS__)
#define puts(s) k->puts(s)
#define putchar(c) k->putc(c)
static inline uint32_t api_version(void){ return k->version; }
#define ESC "\x1b"
#define CLS ESC "[2J" ESC "[H"
int main(int argc, char **argv);
void  *memset(void *d, int c, size_t n);
void  *memcpy(void *d, const void *s, size_t n);
void  *memmove(void *d, const void *s, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *strchr(const char *s, int c);
size_t strlcpy(char *d, const char *s, size_t n);
static inline size_t appendn(char *d, size_t cap, const char *s, size_t n){ size_t len = strlen(d), i = 0; if (len >= cap) return len; while (i < n && s[i] && len + i + 1 < cap) { d[len + i] = s[i]; i++; } d[len + i] = 0; return len + i; }
static inline size_t append(char *d, size_t cap, const char *s){ return appendn(d, cap, s, strlen(s)); }
static inline void join3(char *d, size_t cap, const char *a, const char *b, const char *c){ strlcpy(d, a, cap); append(d, cap, b); append(d, cap, c); }
static inline void candidate(char *d, size_t cap, const char *name, int dir){ strlcpy(d, name, cap); if (dir) append(d, cap, "/"); }
static inline size_t utoa(unsigned long v, unsigned base, char *out, size_t cap){ char t[24]; size_t n = 0; do { unsigned d = v % base; t[n++] = d < 10 ? '0' + d : 'a' + d - 10; v /= base; } while (v && n < sizeof t); if (!cap) return n; size_t len = n < cap - 1 ? n : cap - 1; for (size_t i = 0; i < len; i++) out[i] = t[n - i - 1]; out[len] = 0; return n; }
static inline void itoa(long v, char *out, size_t cap){ unsigned long n = v < 0 ? 0UL - (unsigned long)v : (unsigned long)v; if (v < 0 && cap) { *out++ = '-'; cap--; } utoa(n, 10, out, cap); }
static inline int atoi(const char *s){ int n = 0, neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0'); return neg ? -n : n; }
static inline unsigned long atoul(const char *s, int base){
    unsigned long n = 0; if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (;; s++) { int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 99; if (d >= base) break; n = n * base + d; }
    return n;
}
static inline char *strstr(const char *h, const char *n){
    size_t nl = strlen(n); if (!nl) return (char *)h;
    for (; *h; h++) { size_t i = 0; while (i < nl && h[i] == n[i]) i++; if (i == nl) return (char *)h; if (!h[i]) return 0; }
    return 0;
}
static inline void *malloc(size_t n){ return k->malloc(n); }
static inline void free(void *p){ k->free(p); }
static inline void *realloc(void *p, size_t n){ return k->realloc(p, n); }
static inline void *calloc(size_t n, size_t size){ void *p = malloc(n * size); return p ? memset(p, 0, n * size) : 0; }
static inline int getpid(void){ return k->getpid(); }
static inline int getppid(void){ return k->getppid(); }
static inline int getpgrp(void){ return k->getpgrp(); }
static inline int fork(void){ return k->fork(); }
static inline int execv(const char *p, char **av){ return k->exec(p, av); }
static inline int waitpid(int p, int *st, int o){ return k->waitpid(p, st, o); }
static inline int setpgid(int p, int g){ return k->setpgid(p, g); }
static inline int isatty(int fd){ return k->isatty(fd); }
static inline char *getcwd(char *b, size_t n){ return k->getcwd(b, n) < 0 ? 0 : b; }
static inline void _exit(int c){ k->exit(c); }
static inline int open(const char *p, int flags){ return k->open(p, flags); }
static inline int close(int fd){ return k->close(fd); }
static inline int dup(int fd){ return k->dup(fd); }
static inline long lseek(int fd,long off,int whence){ return k->lseek(fd,off,whence); }
static inline int dup2(int oldfd, int newfd){ return k->dup2(oldfd, newfd); }
static inline int unlink(const char *p){ return k->unlink(p); }
static inline int chdir(const char *p){ return k->chdir(p); }
static inline void set_foreground(int pid){ k->set_foreground(pid); }
static inline const char *getenv(const char *name){ return k->getenv(name); }
static inline const char *strerror(int e){ return k->strerror(e); }
static inline long read(int fd, void *b, size_t n){ return k->read(fd, b, n); }
static inline long write(int fd, const void *b, size_t n){ return k->write(fd, b, n); }
static inline int pipe(int fds[2]){ return k->pipe(fds); }
static inline int readdir(const char *p, int i, struct kdirent *d){ return k->readdir(p, i, d); }
static inline int stat(const char *p, struct kstat *st){ return k->stat(p, st); }
static inline int mkdir(const char *p){ return k->mkdir(p); }
static inline int abspath(const char *p, char *out, size_t n){ return k->abspath(p, out, n); }
static inline int getkey(void){ return k->getkey(); }
static inline int pollkey(void){ return k->pollkey(); }
static inline void tty_size(int *w, int *h){ k->tty_size(w, h); }
static inline uint64_t ms(void){ return k->ms(); }
static inline uint64_t clock_ticks(void){ return k->clock_ticks(); }
static inline uint64_t clock_khz(void){ return k->clock_khz(); }
static inline void yield(void){ k->yield(); }
static inline void sleep_ms(unsigned ms){ k->sleep_ms(ms); }
static inline int spawn(const char *p, char **av, int f0, int f1, int f2){ return k->spawn(p, av, f0, f1, f2); }
static inline int wait(int pid, int *st){ return k->wait(pid, st); }
static inline int kill(int pid){ return k->kill(pid); }
static inline int gettid(void){ return k->gettid(); }
static inline int thread_create(void (*fn)(void *), void *arg){ return k->thread_create(fn, arg); }
static inline int thread_join(int tid){ return k->thread_join(tid); }
static inline void sem_wait(volatile int *s){ k->sem_wait(s); }
static inline void sem_post(volatile int *s){ k->sem_post(s); }
static inline int vfs_abspath(const char *cwd, const char *p, char *out, size_t n){ (void)cwd; return abspath(p, out, n); }
static inline int vfs_stat(const char *p, struct vnode *vn){ return stat(p, (struct kstat *)vn); }
static inline int vfs_readdir(const char *p, int i, struct kdirent *d){ return readdir(p, i, d); }
static inline int fopen(const char *p, int flags, struct fobj **out){ int fd = open(p, flags); if (fd < 0) return fd; struct fobj *f = malloc(sizeof *f); if (!f) { close(fd); return E_NOMEM; } *f = (struct fobj){fd, 1, 1}; *out = f; return 0; }
static inline long fread(struct fobj *f, void *b, size_t n){ return read(f->fd, b, n); }
static inline struct fobj *fref(struct fobj *f){ f->refs++; return f; }
static inline void fclose(struct fobj *f){ if (f && --f->refs == 0 && f->own) { close(f->fd); free(f); } }
static inline int pipe_files(struct fobj **r, struct fobj **w){ int fds[2], e = pipe(fds); if (e) return e; struct fobj *a = malloc(sizeof *a), *b = malloc(sizeof *b); if (!a || !b) { close(fds[0]); close(fds[1]); free(a); free(b); return E_NOMEM; } *a = (struct fobj){fds[0], 1, 1}; *b = (struct fobj){fds[1], 1, 1}; *r = a; *w = b; return 0; }
static inline int fd_save(int fd){ int fds[2], r = pipe(fds); if (r) return r; close(fds[1]); if (dup2(fd, fds[0]) < 0) { close(fds[0]); return E_BADF; } return fds[0]; }
static inline void fd_restore(int saved, int fd){ if (saved >= 0) { dup2(saved, fd); close(saved); } }
static inline void term_write(int term, const char *s, size_t n){ (void)term; write(1, s, n); }
static inline int *term_pending(void){ static int key = -1; return &key; }
static inline int term_pop(int term, int wait){ (void)term; int *p = term_pending(); if (*p >= 0) { int key = *p; *p = -1; return key; } return wait ? getkey() : pollkey(); }
static inline int term_intr_take(int term){ (void)term; int *p = term_pending(); if (*p >= 0) return 0; int key = pollkey(); if (key == 3) return 1; if (key >= 0) *p = key; return 0; }
static inline void term_set_fg(int term, int pgid){ (void)term; set_foreground(pgid); }
static inline uint64_t clock_counter(void){ return clock_ticks(); }
static inline int wait_status(int pid, int *st, int flags){ return waitpid(pid, st, flags); }
static inline int kill_status(int pid, int code){ (void)code; return kill(pid); }
/* read a whole file (or an fd to EOF) into a malloc'd, NUL-terminated buffer */
static inline char *readfd(int fd, size_t *len){
    size_t cap = 1024, n = 0; char *b = k->malloc(cap); if (!b) return 0;
    for (;;) {
        if (n + 512 >= cap) { cap *= 2; char *nb = k->realloc(b, cap); if (!nb) { k->free(b); return 0; } b = nb; }
        long r = k->read(fd, b + n, cap - n - 1); if (r <= 0) break; n += r;
    }
    b[n] = 0; if (len) *len = n; return b;
}
static inline char *slurp(const char *path, size_t *len){int fd = k->open(path, O_RDONLY); if (fd < 0) return 0; char *b = readfd(fd, len); k->close(fd); return b;}
static inline char *nextline(char **p){char *s = *p; if (!*s) return 0; char *e = s; while (*e && *e != '\n') e++; if (*e) *e++ = 0; *p = e; return s;}
/* next whitespace separated token from *p; returns 0 at end */
static inline char *tok(char **p){
    char *s = *p; while (*s == ' ' || *s == '\t') s++; if (!*s || *s == '\n') { *p = s; return 0; }
    char *e = s; while (*e && *e != ' ' && *e != '\t' && *e != '\n') e++;
    if (*e) *e++ = 0; *p = e; return s;
}

#endif
