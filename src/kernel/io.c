#include "kernel.h"
/* File objects shared by fd tables: tty, file, pipe, memory buffer (also the write-back buffer for
 * files saved to SlabFS), null. Reference counted; pipes track reader/writer counts for EOF/EPIPE. */
struct pipe { u8 buf[4096]; u32 r, w, n; i32 readers, writers; };
#define NFO 96
static struct fobj pool[NFO];

struct fobj *fo_new(i32 type){
    for (i32 i = 0; i < NFO; i++) if (!pool[i].ref) { memset(&pool[i], 0, sizeof pool[i]); pool[i].type = type; pool[i].ref = 1; return &pool[i]; }
    return 0;
}
struct fobj *fo_ref(struct fobj *f){ f->ref++; return f; }
static i32 fo_commit(struct fobj *f){                 /* write a SlabFS buffer back; once only */
    if (f->type != F_MEM || !f->u.mem.commit) return 0;   /* u.mem.commit aliases u.file.pos */
    i32 r = vfs_commit(f->u.mem.commit, f->u.mem.buf, f->u.mem.size);
    if (r) klog("save %s: %s\n", f->u.mem.commit, kstrerror(r));
    kfree(f->u.mem.commit); f->u.mem.commit = 0; return r;
}
void fo_put(struct fobj *f){
    if (!f || --f->ref > 0) return;
    switch (f->type) {
    case F_PIPE_R: case F_PIPE_W:
        if (f->type == F_PIPE_R) f->u.pipe->readers--; else f->u.pipe->writers--;
        wake(f->u.pipe);
        if (!f->u.pipe->readers && !f->u.pipe->writers) kfree(f->u.pipe);
        break;
    case F_MEM: fo_commit(f); kfree(f->u.mem.buf); break;
    }
    f->ref = 0; f->type = F_NONE;
}

i64 fo_read(struct fobj *f, void *buf, usize n){
    switch (f->type) {
    case F_TTY: return term_cooked_read(f->u.term, buf, n);
    case F_FILE: {
        if (f->u.file.vn.type == KT_DIR) return E_ISDIR;
        i64 r = vfs_pread(&f->u.file.vn, f->u.file.pos, buf, n); if (r > 0) f->u.file.pos += (u64)r; return r; }
    case F_MEM: { if (f->u.mem.pos >= f->u.mem.size) return 0; if (n > f->u.mem.size - f->u.mem.pos) n = f->u.mem.size - f->u.mem.pos;
        memcpy(buf, f->u.mem.buf + f->u.mem.pos, n); f->u.mem.pos += (u32)n; return (i64)n; }
    case F_PIPE_R: {
        struct pipe *p = f->u.pipe;
        while (!p->n) { if (!p->writers) return 0; block_on(p); }
        usize c = 0; u8 *d = buf;
        while (c < n && p->n) { d[c++] = p->buf[p->r]; p->r = (p->r + 1) & 4095; p->n--; }
        wake(p); return (i64)c; }
    }
    return E_BADF;
}
i64 fo_write(struct fobj *f, const void *buf, usize n){
    switch (f->type) {
    case F_TTY: term_write(f->u.term, buf, n); return (i64)n;
    case F_FILE: {
        if (!f->u.file.vn.mnt->ops->write) return E_ROFS;
        if (f->flags & O_APPEND) f->u.file.pos = f->u.file.vn.size;
        i64 r = f->u.file.vn.mnt->ops->write(&f->u.file.vn, f->u.file.pos, buf, n); if (r > 0) f->u.file.pos += (u64)r; return r; }
    case F_MEM: {
        if (!(f->flags & O_WRONLY)) return E_ROFS;
        if (f->flags & O_APPEND) f->u.mem.pos = f->u.mem.size;
        if (f->u.mem.pos == UINT32_MAX || n > UINT32_MAX - f->u.mem.pos - 1) return E_NOSPC;
        u32 end = f->u.mem.pos + (u32)n, need = end + 1;
        if (need > f->u.mem.cap) { u32 nc = f->u.mem.cap ? f->u.mem.cap : 256;
            while (nc < need) { if (nc > UINT32_MAX/2) { nc=need; break; } nc*=2; }
            u8 *nb = krealloc(f->u.mem.buf, nc); if (!nb) return E_NOMEM; f->u.mem.buf=nb; f->u.mem.cap=nc; }
        if (f->u.mem.pos > f->u.mem.size) memset(f->u.mem.buf+f->u.mem.size,0,f->u.mem.pos-f->u.mem.size);
        memcpy(f->u.mem.buf+f->u.mem.pos,buf,n); if (end>f->u.mem.size) f->u.mem.size=end;
        f->u.mem.pos=end; f->u.mem.buf[f->u.mem.size]=0; return (i64)n; }
    case F_PIPE_W: {
        struct pipe *p = f->u.pipe; const u8 *s = buf; usize c = 0;
        while (c < n) {
            while (p->n == 4096) { if (!p->readers) return E_PIPE; block_on(p); }
            if (!p->readers) return E_PIPE;
            while (c < n && p->n < 4096) { p->buf[p->w] = s[c++]; p->w = (p->w + 1) & 4095; p->n++; }
            wake(p);
        }
        return (i64)c; }
    }
    return E_BADF;
}
i32 fo_slab_busy(void){
    for (i32 i = 0; i < NFO; i++) if (pool[i].ref && pool[i].type == F_FILE && pool[i].u.file.vn.mnt && pool[i].u.file.vn.mnt->ops == &slab_ops) return 1;
    return 0;
}
i32 fd_install(struct proc *p, struct fobj *f){
    for (i32 i = 0; i < NFD; i++) if (!p->fd[i]) { p->fd[i] = f; return i; }
    fo_put(f); return E_NFILE;
}
static struct fobj *fdget(i32 fd){ return (fd < 0 || fd >= NFD) ? 0 : cur->proc->fd[fd]; }
i64 io_read(i32 fd, void *buf, usize n){ struct fobj *f = fdget(fd); return f ? fo_read(f, buf, n) : E_BADF; }
i64 io_write(i32 fd, const void *buf, usize n){ struct fobj *f = fdget(fd); return f ? fo_write(f, buf, n) : E_BADF; }
i32 io_open(const char *abs, i32 flags){
    struct fobj *f; i32 r = vfs_open(abs, flags, &f); if (r) return r;
    return fd_install(cur->proc, f);
}
i32 io_close(i32 fd){
    struct fobj *f = fdget(fd); if (!f) return E_BADF; cur->proc->fd[fd] = 0;
    i32 r = f->ref == 1 ? fo_commit(f) : 0;                /* last close reports the write-back result */
    fo_put(f); return r;
}
i32 io_dup(i32 o){ struct fobj *f = fdget(o); return f ? fd_install(cur->proc, fo_ref(f)) : E_BADF; }
i32 io_dup2(i32 o, i32 n){
    struct fobj *f = fdget(o); if (!f || n < 0 || n >= NFD) return E_BADF;
    if (o == n) return n;
    if (cur->proc->fd[n]) fo_put(cur->proc->fd[n]);
    cur->proc->fd[n] = fo_ref(f); return n;
}
i64 io_lseek(i32 fd, i64 off, i32 whence){
    struct fobj *f = fdget(fd); if (!f) return E_BADF;
    if (f->type != F_FILE && f->type != F_MEM) return E_SPIPE;
    if (f->type == F_FILE && f->u.file.vn.type != KT_FILE && f->u.file.vn.type != KT_BLOCK) return E_SPIPE;
    u64 base;
    if (whence == SEEK_SET) base=0;
    else if (whence == SEEK_CUR) base=(f->type == F_FILE ? f->u.file.pos : f->u.mem.pos);
    else if (whence == SEEK_END) base=(f->type == F_FILE ? f->u.file.vn.size : f->u.mem.size);
    else return E_INVAL;
    if (off < 0) { if (-(u64)off > base) return E_INVAL; }
    else if ((u64)off > UINT64_MAX - base) return E_INVAL;
    u64 pos = base + (u64)off;
    if (pos>UINT64_MAX-(u64)off && off>=0) return E_INVAL;
    if (f->type == F_FILE) { if (pos > f->u.file.vn.size && f->u.file.vn.type == KT_BLOCK) return E_INVAL; f->u.file.pos=pos; return (i64)pos; }
    if (pos>UINT32_MAX) return E_INVAL;f->u.mem.pos=(u32)pos;return (i64)pos;
}
i32 io_pipe(i32 fds[2]){
    struct pipe *p = kcalloc(1, sizeof *p); if (!p) return E_NOMEM;
    struct fobj *r = fo_new(F_NONE), *w = fo_new(F_NONE);
    if (!r || !w) { fo_put(r); fo_put(w); kfree(p); return E_NFILE; }
    r->type=F_PIPE_R; w->type=F_PIPE_W; p->readers=p->writers=1; r->u.pipe=w->u.pipe=p;
    fds[0]=fd_install(cur->proc,r); if(fds[0]<0){fo_put(w);return fds[0];}
    fds[1]=fd_install(cur->proc,w); if(fds[1]<0){io_close(fds[0]);return fds[1];}
    return 0;
}
void io_init(void){
    for (i32 i = 0; i < 3; i++) procs[0]->fd[i] = fo_new(F_TTY);
}
void kputs(const char *s){ io_write(1, s, strlen(s)); }
i32 io_isatty(i32 fd){ struct fobj *f = fdget(fd); return f ? f->type == F_TTY : E_BADF; }
