#include "kernel.h"
/* File objects shared by fd tables: tty, file, pipe, memory buffer (also the write-back buffer for
 * files saved to SlabFS), null. Reference counted; pipes track reader/writer counts for EOF/EPIPE. */
struct pipe { u8 buf[4096]; unsigned r, w, n; int readers, writers; };
#define NFO 96
static struct fobj pool[NFO];

struct fobj *fo_new(int type){
    for (int i = 0; i < NFO; i++) if (!pool[i].ref) { memset(&pool[i], 0, sizeof pool[i]); pool[i].type = type; pool[i].ref = 1; return &pool[i]; }
    return 0;
}
struct fobj *fo_ref(struct fobj *f){ f->ref++; return f; }
static int fo_commit(struct fobj *f){                 /* write a SlabFS buffer back; once only */
    if (!f->commit) return 0;
    int r = vfs_commit(f->commit, f->buf, f->size);
    if (r) klog("save %s: %s\n", f->commit, kstrerror(r));
    kfree(f->commit); f->commit = 0; return r;
}
void fo_put(struct fobj *f){
    if (!f || --f->ref > 0) return;
    switch (f->type) {
    case F_PIPE_R: case F_PIPE_W:
        if (f->type == F_PIPE_R) f->pipe->readers--; else f->pipe->writers--;
        wake(f->pipe);
        if (!f->pipe->readers && !f->pipe->writers) kfree(f->pipe);
        break;
    case F_MEM: fo_commit(f); kfree(f->buf); break;
    }
    f->ref = 0; f->type = F_NONE;
}

long fo_read(struct fobj *f, void *buf, size_t n){
    switch (f->type) {
    case F_TTY: return term_cooked_read(f->term, buf, n);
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
    case F_FILE: {
        if (!f->vn.mnt->ops->write) return E_ROFS;
        if (f->flags & O_APPEND) f->pos = f->vn.size;
        long r = f->vn.mnt->ops->write(&f->vn, f->pos, buf, n); if (r > 0) f->pos += (u32)r; return r; }
    case F_MEM: {
        if (!(f->flags & O_WRONLY)) return E_ROFS;
        if (f->flags & O_APPEND) f->pos = f->size;
        if (f->pos == UINT32_MAX || n > UINT32_MAX - f->pos - 1) return E_NOSPC;
        u32 end = f->pos + (u32)n, need = end + 1;
        if (need > f->cap) { u32 nc = f->cap ? f->cap : 256;
            while (nc < need) { if (nc > UINT32_MAX/2) { nc=need; break; } nc*=2; }
            u8 *nb = krealloc(f->buf, nc); if (!nb) return E_NOMEM; f->buf=nb; f->cap=nc; }
        if (f->pos > f->size) memset(f->buf+f->size,0,f->pos-f->size);
        memcpy(f->buf+f->pos,buf,n); if (end>f->size) f->size=end;
        f->pos=end; f->buf[f->size]=0; return (long)n; }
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
    for (int i = 0; i < NFO; i++) if (pool[i].ref && pool[i].type == F_FILE && pool[i].vn.mnt && pool[i].vn.mnt->ops == &slab_ops) return 1;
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
    struct fobj *f = fdget(fd); if (!f) return E_BADF; cur->proc->fd[fd] = 0;
    int r = f->ref == 1 ? fo_commit(f) : 0;                /* last close reports the write-back result */
    fo_put(f); return r;
}
int io_dup(int o){ struct fobj *f = fdget(o); return f ? fd_install(cur->proc, fo_ref(f)) : E_BADF; }
int io_dup2(int o, int n){
    struct fobj *f = fdget(o); if (!f || n < 0 || n >= NFD) return E_BADF;
    if (o == n) return n;
    if (cur->proc->fd[n]) fo_put(cur->proc->fd[n]);
    cur->proc->fd[n] = fo_ref(f); return n;
}
long io_lseek(int fd, long off, int whence){
    struct fobj *f = fdget(fd); if (!f) return E_BADF;
    if (f->type != F_FILE && f->type != F_MEM) return E_SPIPE;
    if (f->type == F_FILE && f->vn.type != KT_FILE) return E_SPIPE;
    long base;
    if (whence == SEEK_SET) base=0;
    else if (whence == SEEK_CUR) base=(long)f->pos;
    else if (whence == SEEK_END) base=(long)(f->type == F_FILE ? f->vn.size : f->size);
    else return E_INVAL;
    if (off < -base || off > (long)UINT32_MAX-base) return E_INVAL;
    return f->pos=(u32)(base+off);
}
int io_pipe(int fds[2]){
    struct pipe *p = kcalloc(1, sizeof *p); if (!p) return E_NOMEM;
    struct fobj *r = fo_new(F_NONE), *w = fo_new(F_NONE);
    if (!r || !w) { fo_put(r); fo_put(w); kfree(p); return E_NFILE; }
    r->type=F_PIPE_R; w->type=F_PIPE_W; p->readers=p->writers=1; r->pipe=w->pipe=p;
    fds[0]=fd_install(cur->proc,r); if(fds[0]<0){fo_put(w);return fds[0];}
    fds[1]=fd_install(cur->proc,w); if(fds[1]<0){io_close(fds[0]);return fds[1];}
    return 0;
}
void io_init(void){
    for (int i = 0; i < 3; i++) procs[0]->fd[i] = fo_new(F_TTY);
}
void kputs(const char *s){ io_write(1, s, strlen(s)); }
int io_isatty(int fd){ struct fobj *f = fdget(fd); return f ? f->type == F_TTY : E_BADF; }
