#include "kernel.h"
/* File objects shared by fd tables: tty, file, pipe, memory buffer (also the write-back buffer for
 * files saved to SlabFS), null. Reference counted; pipes track reader/writer counts for EOF/EPIPE. */
struct pipe { u8 buf[4096]; unsigned r, w, n; int readers, writers; };
static struct fobj pool[96];

struct fobj *fo_new(int type){
    for (int i = 0; i < 96; i++) if (!pool[i].ref) { memset(&pool[i], 0, sizeof pool[i]); pool[i].type = type; pool[i].ref = 1; return &pool[i]; }
    return 0;
}
struct fobj *fo_ref(struct fobj *f){ f->ref++; return f; }
void fo_put(struct fobj *f){
    if (!f || --f->ref > 0) return;
    switch (f->type) {
    case F_PIPE_R: case F_PIPE_W:
        if (f->type == F_PIPE_R) f->pipe->readers--; else f->pipe->writers--;
        wake(f->pipe);
        if (!f->pipe->readers && !f->pipe->writers) kfree(f->pipe);
        break;
    case F_MEM:
        if (f->commit) { int r = vfs_commit(f->commit, f->buf, f->size); if (r) klog("save %s: %s\n", f->commit, kstrerror(r)); kfree(f->commit); }
        kfree(f->buf); break;
    }
    f->ref = 0; f->type = F_NONE;
}
int fo_pipe(struct fobj **r, struct fobj **w){
    struct pipe *p = kcalloc(1, sizeof *p); if (!p) return E_NOMEM;
    *r = fo_new(F_PIPE_R); *w = fo_new(F_PIPE_W);
    if (!*r || !*w) { if (*r) fo_put(*r); if (*w) fo_put(*w); kfree(p); return E_NFILE; }
    p->readers = p->writers = 1; (*r)->pipe = (*w)->pipe = p; return 0;
}

long fo_read(struct fobj *f, void *buf, size_t n){
    switch (f->type) {
    case F_TTY: return term_cooked_read(f->term, buf, n);
    case F_NULL: return 0;
    case F_FILE: {
        if (f->vn.type == KT_DIR) return E_ISDIR;
        long r = vfs_pread(&f->vn, f->pos, buf, n); if (r > 0) f->pos += (u32)r; return r; }
    case F_MEM: { if (f->pos >= f->size) return 0; if (n > f->size - f->pos) n = f->size - f->pos;
        memcpy(buf, f->buf + f->pos, n); f->pos += (u32)n; return (long)n; }
    case F_PIPE_R: {
        struct pipe *p = f->pipe;
        while (!p->n) { if (!p->writers) return 0; block_on(p); }
        size_t c = 0; u8 *d = buf;
        while (c < n && p->n) { d[c++] = p->buf[p->r]; p->r = (p->r + 1) & 4095; p->n--; }
        wake(p); return (long)c; }
    }
    return E_BADF;
}
long fo_write(struct fobj *f, const void *buf, size_t n){
    switch (f->type) {
    case F_TTY: term_write(f->term, buf, n); return (long)n;
    case F_NULL: return (long)n;
    case F_FILE: {
        if (!f->vn.mnt->ops->write) return E_ROFS;
        long r = f->vn.mnt->ops->write(&f->vn, f->pos, buf, n); if (r > 0) f->pos += (u32)r; return r; }
    case F_MEM: {
        if (!(f->flags & O_WRONLY)) return E_ROFS;
        if (f->size + n + 1 > f->cap) { u32 nc = f->cap ? f->cap : 256; while (nc < f->size + n + 1) nc *= 2;
            u8 *nb = krealloc(f->buf, nc); if (!nb) return E_NOMEM; f->buf = nb; f->cap = nc; }
        memcpy(f->buf + f->size, buf, n); f->size += (u32)n; f->buf[f->size] = 0; return (long)n; }
    case F_PIPE_W: {
        struct pipe *p = f->pipe; const u8 *s = buf; size_t c = 0;
        while (c < n) {
            while (p->n == 4096) { if (!p->readers) return E_PIPE; block_on(p); }
            if (!p->readers) return E_PIPE;
            while (c < n && p->n < 4096) { p->buf[p->w] = s[c++]; p->w = (p->w + 1) & 4095; p->n++; }
            wake(p);
        }
        return (long)c; }
    }
    return E_BADF;
}
int fo_slab_busy(void){
    for (int i = 0; i < 96; i++) if (pool[i].ref && pool[i].type == F_FILE && pool[i].vn.mnt && pool[i].vn.mnt->ops == &slab_ops) return 1;
    return 0;
}
int fd_install(struct proc *p, struct fobj *f){
    for (int i = 0; i < NFD; i++) if (!p->fd[i]) { p->fd[i] = f; return i; }
    fo_put(f); return E_NFILE;
}
static struct fobj *fdget(int fd){ return (fd < 0 || fd >= NFD) ? 0 : cur->proc->fd[fd]; }
long io_read(int fd, void *buf, size_t n){ struct fobj *f = fdget(fd); return f ? fo_read(f, buf, n) : E_BADF; }
long io_write(int fd, const void *buf, size_t n){ struct fobj *f = fdget(fd); return f ? fo_write(f, buf, n) : E_BADF; }
int io_open(const char *abs, int flags){
    struct fobj *f; int r = vfs_open(abs, flags, &f); if (r) return r;
    return fd_install(cur->proc, f);
}
int io_close(int fd){
    struct fobj *f = fdget(fd); if (!f) return E_BADF; cur->proc->fd[fd] = 0; int r = 0;
    if (f->ref == 1 && f->type == F_MEM && f->commit) { r = vfs_commit(f->commit, f->buf, f->size); kfree(f->commit); f->commit = 0; }
    fo_put(f); return r;
}
int io_dup2(int o, int n){
    struct fobj *f = fdget(o); if (!f || n < 0 || n >= NFD) return E_BADF;
    if (o == n) return n;
    if (cur->proc->fd[n]) fo_put(cur->proc->fd[n]);
    cur->proc->fd[n] = fo_ref(f); return n;
}
int io_pipe(int fds[2]){
    struct fobj *r, *w; int e = fo_pipe(&r, &w); if (e) return e;
    fds[0] = fd_install(cur->proc, r); fds[1] = fd_install(cur->proc, w);
    if (fds[0] < 0 || fds[1] < 0) return E_NFILE;
    return 0;
}
void io_init(void){
    for (int i = 0; i < 3; i++) { struct fobj *f = fo_new(F_TTY); f->term = 0; procs[0]->fd[i] = f; }
}
void kputc(int c){ char ch = (char)c; if (cur->proc->fd[1]) fo_write(cur->proc->fd[1], &ch, 1); }
void kputs(const char *s){ if (cur->proc->fd[1]) fo_write(cur->proc->fd[1], s, strlen(s)); }
