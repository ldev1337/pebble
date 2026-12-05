#ifndef ULIB_H
#define ULIB_H
#include <kapi.h>
extern const struct kapi *k;
struct vnode { u32 size; u8 type; };
struct fobj { i32 fd, refs, own; };
#define printf(...) k->printf(__VA_ARGS__)
#define puts(s) k->puts(s)
#define putchar(c) k->putc(c)
static inline u32 api_version(void){ return k->version; }
#define ESC "\x1b"
#define CLS ESC "[2J" ESC "[H"
int main(i32 argc, char **argv);
void  *memset(void *d, i32 c, usize n);
void  *memcpy(void *d, const void *s, usize n);
void  *memmove(void *d, const void *s, usize n);
i32    memcmp(const void *a, const void *b, usize n);
usize strlen(const char *s);
i32    strcmp(const char *a, const char *b);
i32    strncmp(const char *a, const char *b, usize n);
char  *strchr(const char *s, i32 c);
usize strlcpy(char *d, const char *s, usize n);
static inline usize appendn(char *d, usize cap, const char *s, usize n){ usize len = strlen(d), i = 0; if (len >= cap) return len; while (i < n && s[i] && len + i + 1 < cap) { d[len + i] = s[i]; i++; } d[len + i] = 0; return len + i; }
static inline usize append(char *d, usize cap, const char *s){ return appendn(d, cap, s, strlen(s)); }
static inline void join3(char *d, usize cap, const char *a, const char *b, const char *c){ strlcpy(d, a, cap); append(d, cap, b); append(d, cap, c); }
static inline void candidate(char *d, usize cap, const char *name, i32 dir){ strlcpy(d, name, cap); if (dir) append(d, cap, "/"); }
static inline usize utoa(u64 v, u32 base, char *out, usize cap){ char t[24]; usize n = 0; do { u32 d = v % base; t[n++] = d < 10 ? '0' + d : 'a' + d - 10; v /= base; } while (v && n < sizeof t); if (!cap) return n; usize len = n < cap - 1 ? n : cap - 1; for (usize i = 0; i < len; i++) out[i] = t[n - i - 1]; out[len] = 0; return n; }
static inline void itoa(i64 v, char *out, usize cap){ u64 n = v < 0 ? 0UL - (u64)v : (u64)v; if (v < 0 && cap) { *out++ = '-'; cap--; } utoa(n, 10, out, cap); }
static inline i32 atoi(const char *s){ i32 n = 0, neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0'); return neg ? -n : n; }
static inline u64 atoul(const char *s, i32 base){
    u64 n = 0; if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (;; s++) { i32 d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 99; if (d >= base) break; n = n * base + d; }
    return n;
}
static inline char *strstr(const char *h, const char *n){
    usize nl = strlen(n); if (!nl) return (char *)h;
    for (; *h; h++) { usize i = 0; while (i < nl && h[i] == n[i]) i++; if (i == nl) return (char *)h; if (!h[i]) return 0; }
    return 0;
}
static inline void *malloc(usize n){ return k->malloc(n); }
static inline void free(void *p){ k->free(p); }
static inline void *realloc(void *p, usize n){ return k->realloc(p, n); }
static inline void *calloc(usize n, usize size){ void *p = malloc(n * size); return p ? memset(p, 0, n * size) : 0; }
static inline i32 getpid(void){ return k->getpid(); }
static inline i32 getppid(void){ return k->getppid(); }
static inline i32 getpgrp(void){ return k->getpgrp(); }
static inline i32 fork(void){ return k->fork(); }
static inline i32 execv(const char *p, char **av){ return k->exec(p, av); }
static inline i32 waitpid(i32 p, i32 *st, i32 o){ return k->waitpid(p, st, o); }
static inline i32 setpgid(i32 p, i32 g){ return k->setpgid(p, g); }
static inline i32 isatty(i32 fd){ return k->isatty(fd); }
static inline char *getcwd(char *b, usize n){ return k->getcwd(b, n) < 0 ? 0 : b; }
static inline void _exit(i32 c){ k->exit(c); }
static inline i32 open(const char *p, i32 flags){ return k->open(p, flags); }
static inline i32 close(i32 fd){ return k->close(fd); }
static inline i32 dup(i32 fd){ return k->dup(fd); }
static inline i64 lseek(i32 fd,i64 off,i32 whence){ return k->lseek(fd,off,whence); }
static inline i32 dup2(i32 oldfd, i32 newfd){ return k->dup2(oldfd, newfd); }
static inline i32 unlink(const char *p){ return k->unlink(p); }
static inline i32 chdir(const char *p){ return k->chdir(p); }
static inline void set_foreground(i32 pid){ k->set_foreground(pid); }
static inline const char *getenv(const char *name){ return k->getenv(name); }
static inline const char *strerror(i32 e){ return k->strerror(e); }
static inline i64 read(i32 fd, void *b, usize n){ return k->read(fd, b, n); }
static inline i64 write(i32 fd, const void *b, usize n){ return k->write(fd, b, n); }
static inline i32 pipe(i32 fds[2]){ return k->pipe(fds); }
static inline i32 readdir(const char *p, i32 i, struct kdirent *d){ return k->readdir(p, i, d); }
static inline i32 stat(const char *p, struct kstat *st){ return k->stat(p, st); }
static inline i32 mkdir(const char *p){ return k->mkdir(p); }
static inline i32 abspath(const char *p, char *out, usize n){ return k->abspath(p, out, n); }
static inline i32 getkey(void){ return k->getkey(); }
static inline i32 pollkey(void){ return k->pollkey(); }
static inline void tty_size(i32 *w, i32 *h){ k->tty_size(w, h); }
static inline u64 ms(void){ return k->ms(); }
static inline u64 clock_ticks(void){ return k->clock_ticks(); }
static inline u64 clock_khz(void){ return k->clock_khz(); }
static inline void yield(void){ k->yield(); }
static inline void sleep_ms(u32 ms){ k->sleep_ms(ms); }
static inline i32 spawn(const char *p, char **av, i32 f0, i32 f1, i32 f2){ return k->spawn(p, av, f0, f1, f2); }
static inline i32 wait(i32 pid, i32 *st){ return k->wait(pid, st); }
static inline i32 kill(i32 pid){ return k->kill(pid); }
static inline i32 gettid(void){ return k->gettid(); }
static inline i32 thread_create(void (*fn)(void *), void *arg){ return k->thread_create(fn, arg); }
static inline i32 thread_join(i32 tid){ return k->thread_join(tid); }
static inline void sem_wait(volatile i32 *s){ k->sem_wait(s); }
static inline void sem_post(volatile i32 *s){ k->sem_post(s); }
static inline i32 vfs_abspath(const char *cwd, const char *p, char *out, usize n){ (void)cwd; return abspath(p, out, n); }
static inline i32 vfs_stat(const char *p, struct vnode *vn){ return stat(p, (struct kstat *)vn); }
static inline i32 vfs_readdir(const char *p, i32 i, struct kdirent *d){ return readdir(p, i, d); }
static inline i32 fopen(const char *p, i32 flags, struct fobj **out){ i32 fd = open(p, flags); if (fd < 0) return fd; struct fobj *f = malloc(sizeof *f); if (!f) { close(fd); return E_NOMEM; } *f = (struct fobj){fd, 1, 1}; *out = f; return 0; }
static inline i64 fread(struct fobj *f, void *b, usize n){ return read(f->fd, b, n); }
static inline struct fobj *fref(struct fobj *f){ f->refs++; return f; }
static inline void fclose(struct fobj *f){ if (f && --f->refs == 0 && f->own) { close(f->fd); free(f); } }
static inline i32 pipe_files(struct fobj **r, struct fobj **w){ i32 fds[2], e = pipe(fds); if (e) return e; struct fobj *a = malloc(sizeof *a), *b = malloc(sizeof *b); if (!a || !b) { close(fds[0]); close(fds[1]); free(a); free(b); return E_NOMEM; } *a = (struct fobj){fds[0], 1, 1}; *b = (struct fobj){fds[1], 1, 1}; *r = a; *w = b; return 0; }
static inline i32 fd_save(i32 fd){ i32 fds[2], r = pipe(fds); if (r) return r; close(fds[1]); if (dup2(fd, fds[0]) < 0) { close(fds[0]); return E_BADF; } return fds[0]; }
static inline void fd_restore(i32 saved, i32 fd){ if (saved >= 0) { dup2(saved, fd); close(saved); } }
static inline void term_write(i32 term, const char *s, usize n){ (void)term; write(1, s, n); }
static inline i32 *term_pending(void){ static i32 key = -1; return &key; }
static inline i32 term_pop(i32 term, i32 wait){ (void)term; i32 *p = term_pending(); if (*p >= 0) { i32 key = *p; *p = -1; return key; } return wait ? getkey() : pollkey(); }
static inline i32 term_intr_take(i32 term){ (void)term; i32 *p = term_pending(); if (*p >= 0) return 0; i32 key = pollkey(); if (key == 3) return 1; if (key >= 0) *p = key; return 0; }
static inline void term_set_fg(i32 term, i32 pgid){ (void)term; set_foreground(pgid); }
static inline u64 clock_counter(void){ return clock_ticks(); }
static inline i32 wait_status(i32 pid, i32 *st, i32 flags){ return waitpid(pid, st, flags); }
static inline i32 kill_status(i32 pid, i32 code){ (void)code; return kill(pid); }
/* read a whole file (or an fd to EOF) into a malloc'd, NUL-terminated buffer */
static inline char *readfd(i32 fd, usize *len){
    usize cap = 1024, n = 0; char *b = k->malloc(cap); if (!b) return 0;
    for (;;) {
        if (n + 512 >= cap) { cap *= 2; char *nb = k->realloc(b, cap); if (!nb) { k->free(b); return 0; } b = nb; }
        i64 r = k->read(fd, b + n, cap - n - 1); if (r <= 0) break; n += r;
    }
    b[n] = 0; if (len) *len = n; return b;
}
static inline char *slurp(const char *path, usize *len){i32 fd = k->open(path, O_RDONLY); if (fd < 0) return 0; char *b = readfd(fd, len); k->close(fd); return b;}
static inline char *nextline(char **p){char *s = *p; if (!*s) return 0; char *e = s; while (*e && *e != '\n') e++; if (*e) *e++ = 0; *p = e; return s;}
/* next whitespace separated token from *p; returns 0 at end */
static inline char *tok(char **p){
    char *s = *p; while (*s == ' ' || *s == '\t') s++; if (!*s || *s == '\n') { *p = s; return 0; }
    char *e = s; while (*e && *e != ' ' && *e != '\t' && *e != '\n') e++;
    if (*e) *e++ = 0; *p = e; return s;
}

#endif
