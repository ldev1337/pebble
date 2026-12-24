#include "kernel.h"
/* File objects shared by fd tables: tty, file, pipe, memory buffer (snapshot files such as /proc, and
 * the write-back buffer for filesystems that only implement .commit), null. Reference counted; pipes
 * track reader/writer counts for EOF/EPIPE. Positions are u64 (files are unlimited in size). */
struct pipe {
    u8 buf[4096];
    unsigned r, w, n;
    int readers, writers;
};
#define NFO 96
static struct fobj pool[NFO];

struct fobj *fo_new(int type) {
    for (int i = 0; i < NFO; i++)
        if (!pool[i].ref) {
            memset(&pool[i], 0, sizeof pool[i]);
            pool[i].type = type;
            pool[i].ref = 1;
            return &pool[i];
        }
    return 0;
}
struct fobj *fo_ref(struct fobj *f) {
    f->ref++;
    return f;
}
static int fo_commit(struct fobj *f) { /* write a buffer back; once only */
    if (!f->commit) return 0;
    int r = vfs_commit(f->vn.mnt, f->commit, f->buf, f->size);
    if (r) klog("save %s: %s\n", f->commit, kstrerror(r));
    kfree(f->commit);
    f->commit = 0;
    return r;
}
void fo_put(struct fobj *f) {
    if (!f || --f->ref > 0) return;
    switch (f->type) {
    case F_PIPE_R:
    case F_PIPE_W:
        if (f->type == F_PIPE_R) f->pipe->readers--;
        else f->pipe->writers--;
        wake(f->pipe);
        if (!f->pipe->readers && !f->pipe->writers) kfree(f->pipe);
        break;
    case F_MEM:
        fo_commit(f);
        kfree(f->buf);
        break;
    case F_FILE: /* last close of a writer: let the filesystem trim and persist metadata */
        if ((f->flags & (O_WRONLY | O_RDWR)) && f->vn.mnt && f->vn.mnt->ops->close) f->vn.mnt->ops->close(&f->vn);
        break;
    }
    f->ref = 0;
    f->type = F_NONE;
}
long fo_read(struct fobj *f, void *buf, usize n) {
    switch (f->type) {
    case F_TTY: return term_cooked_read(f->term, buf, n);
    case F_FILE: {
        if (f->vn.type == KT_DIR) return E_ISDIR;
        long r = vfs_pread(&f->vn, f->pos, buf, n);
        if (r > 0) f->pos += (u64)r;
        return r;
    }
    case F_MEM: {
        if (f->pos >= f->size) return 0;
        if (n > f->size - f->pos) n = (usize)(f->size - f->pos);
        memcpy(buf, f->buf + f->pos, n);
        f->pos += n;
        return (long)n;
    }
    case F_PIPE_R: {
        struct pipe *p = f->pipe;
        while (!p->n) {
            if (!p->writers) return 0;
            block_on(p);
        }
        usize c = n < p->n ? n : p->n;
        usize first = 4096 - p->r;
        if (first >= c) memcpy(buf, p->buf + p->r, c);
        else {
            memcpy(buf, p->buf + p->r, first);
            memcpy((u8 *)buf + first, p->buf, c - first);
        }
        p->r = (p->r + (unsigned)c) & 4095;
        p->n -= (unsigned)c;
        wake(p);
        return (long)c;
    }
    }
    return E_BADF;
}
long fo_write(struct fobj *f, const void *buf, usize n) {
    switch (f->type) {
    case F_TTY: term_write(f->term, buf, n); return (long)n;
    case F_FILE: {
        if (!f->vn.mnt->ops->write) return E_ROFS;
        if (f->flags & O_APPEND) f->pos = f->vn.size;
        long r = f->vn.mnt->ops->write(&f->vn, f->pos, buf, n);
        if (r > 0) f->pos += (u64)r;
        return r;
    }
    case F_MEM: {
        if (!(f->flags & O_WRONLY)) return E_ROFS;
        if (f->size + n + 1 > f->cap) {
            u32 nc = f->cap ? f->cap : 256;
            while (nc < f->size + n + 1) nc *= 2;
            u8 *nb = krealloc(f->buf, nc);
            if (!nb) return E_NOMEM;
            f->buf = nb;
            f->cap = nc;
        }
        memcpy(f->buf + f->size, buf, n);
        f->size += (u32)n;
        f->buf[f->size] = 0;
        return (long)n;
    }
    case F_PIPE_W: {
        struct pipe *p = f->pipe;
        const u8 *s = buf;
        usize c = 0;
        while (c < n) {
            while (p->n == 4096) {
                if (!p->readers) return E_PIPE;
                block_on(p);
            }
            if (!p->readers) return E_PIPE;
            usize chunk = n - c, avail = 4096 - p->n;
            if (chunk > avail) chunk = avail;
            usize first = 4096 - p->w;
            if (first >= chunk) memcpy(p->buf + p->w, s + c, chunk);
            else {
                memcpy(p->buf + p->w, s + c, first);
                memcpy(p->buf, s + c + first, chunk - first);
            }
            p->w = (p->w + (unsigned)chunk) & 4095;
            p->n += (unsigned)chunk;
            c += chunk;
            wake(p);
        }
        return (long)c;
    }
    }
    return E_BADF;
}
int fo_mount_busy(const struct mount *m) {
    for (int i = 0; i < NFO; i++)
        if (pool[i].ref && pool[i].vn.mnt == m && (pool[i].type == F_FILE || pool[i].type == F_MEM)) return 1;
    return 0;
}
int fo_slab_busy(const struct mount *m) {
    for (int i = 0; i < NFO; i++)
        if (pool[i].ref && pool[i].type == F_FILE && pool[i].vn.mnt == m) return 1;
    return 0;
}
int fd_install(struct proc *p, struct fobj *f) {
    for (int i = 0; i < NFD; i++)
        if (!p->fd[i]) {
            p->fd[i] = f;
            return i;
        }
    fo_put(f);
    return E_NFILE;
}
static struct fobj *fdget(int fd) { return (fd < 0 || fd >= NFD) ? 0 : cur->proc->fd[fd]; }
int io_isatty(int fd) {
    struct fobj *f = fdget(fd);
    return f && (f->type == F_TTY || (f->type == F_FILE && dev_isatty(&f->vn)));
}
long io_read(int fd, void *buf, usize n) {
    struct fobj *f = fdget(fd);
    return f ? fo_read(f, buf, n) : E_BADF;
}
long io_write(int fd, const void *buf, usize n) {
    struct fobj *f = fdget(fd);
    return f ? fo_write(f, buf, n) : E_BADF;
}
int io_open(const char *abs, int flags) {
    struct fobj *f;
    int r = vfs_open(abs, flags, &f);
    if (r) return r;
    return fd_install(cur->proc, f);
}
int io_close(int fd) {
    struct fobj *f = fdget(fd);
    if (!f) return E_BADF;
    cur->proc->fd[fd] = 0;
    int r = f->ref == 1 ? fo_commit(f) : 0; /* last close reports the write-back result */
    fo_put(f);
    return r;
}
int io_dup2(int o, int n) {
    struct fobj *f = fdget(o);
    if (!f || n < 0 || n >= NFD) return E_BADF;
    if (o == n) return n;
    if (cur->proc->fd[n]) fo_put(cur->proc->fd[n]);
    cur->proc->fd[n] = fo_ref(f);
    return n;
}
int io_pipe(int fds[2]) {
    struct pipe *p = kcalloc(1, sizeof *p);
    if (!p) return E_NOMEM;
    struct fobj *r = fo_new(F_PIPE_R), *w = fo_new(F_PIPE_W);
    if (!r || !w) {
        fo_put(r);
        fo_put(w);
        kfree(p);
        return E_NFILE;
    }
    p->readers = p->writers = 1;
    r->pipe = w->pipe = p;
    fds[0] = fd_install(cur->proc, r);
    fds[1] = fd_install(cur->proc, w);
    return fds[0] < 0 || fds[1] < 0 ? E_NFILE : 0;
}
long io_seek(int fd, long off, int whence) {
    struct fobj *f = fdget(fd);
    if (!f) return E_BADF;
    long base = 0, mx = (long)(~0UL >> 1);
    if (f->type == F_FILE) {
        if (f->vn.type == KT_DIR) return E_ISDIR;
        if (whence == KSEEK_END) base = f->vn.size > (u64)mx ? mx : (long)f->vn.size;
        else if (whence == KSEEK_CUR) base = f->pos > (u64)mx ? mx : (long)f->pos;
        else if (whence != KSEEK_SET) return E_INVAL;
    } else if (f->type == F_MEM) {
        if (whence == KSEEK_END) base = f->size;
        else if (whence == KSEEK_CUR) base = (long)f->pos;
        else if (whence != KSEEK_SET) return E_INVAL;
    } else return E_INVAL;
    long pos;
    if (whence == KSEEK_SET) pos = off;
    else {
        if ((off > 0 && off > mx - base) || (off < 0 && off < -base)) return E_INVAL;
        pos = base + off;
    }
    if (pos < 0) return E_INVAL;
    f->pos = (u64)pos;
    return pos;
}
void io_init(void) {
    for (int i = 0; i < 3; i++) procs[0]->fd[i] = fo_new(F_TTY);
}
int io_fstat(int fd, struct kstat *st) {
    struct fobj *f = fdget(fd);
    if (!f || !st) return f ? E_INVAL : E_BADF;
    memset(st, 0, sizeof *st);
    if (f->type == F_FILE) {
        st->size = f->vn.size;
        st->mtime = f->vn.mtime;
        st->ctime = f->vn.ctime;
        st->ino = f->vn.ino;
        st->mode = f->vn.mode;
        st->type = f->vn.type;
        return 0;
    }
    if (f->type == F_MEM) {
        st->size = f->size;
        st->mode = 0644;
        st->type = KT_FILE;
        return 0;
    }
    st->mode = 0666;
    st->type = KT_FILE;
    return 0;
}
int io_ftruncate(int fd, u64 size) {
    struct fobj *f = fdget(fd);
    if (!f) return E_BADF;
    if (f->type != F_FILE || !f->vn.mnt || !f->vn.mnt->ops->truncate) return E_INVAL;
    if (f->vn.mnt->flags & MNT_RDONLY) return E_ROFS;
    if (!(f->flags & (O_WRONLY | O_RDWR))) return E_BADF;
    int r = f->vn.mnt->ops->truncate(&f->vn, size);
    if (!r) f->vn.size = size;
    return r;
}
int io_fsync(int fd) {
    struct fobj *f = fdget(fd);
    if (!f) return E_BADF;
    if (f->type == F_FILE && f->vn.mnt && f->vn.mnt->ops->sync) return f->vn.mnt->ops->sync(&f->vn);
    if (f->type == F_MEM && f->commit) return fo_commit(f);
    return 0;
}
void kputs(const char *s) {
    io_write(1, s, strlen(s));
    io_write(1, "\n", 1);
}