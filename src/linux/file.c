#include "linux.h"
/* Linux file, directory, descriptor, tty and polling syscalls over the Pebble VFS and file objects. */
#define L_NONBLOCK 0x800
#define L_CLOEXEC 0x80000
#define AT_CWD (-100)
extern const struct fsops dev_ops;

int cin(void *k, u64 u, usize n) { return mm_copy(cur->proc->mm, u, k, n, 0); }
int cout(u64 u, const void *k, usize n) { return mm_copy(cur->proc->mm, u, (void *)k, n, 1); }
int cstr(char *k, u64 u, usize cap) {
    for (usize i = 0; i < cap; i++) {
        u8 *p = mm_page(cur->proc->mm, u + i);
        if (!p) return E_FAULT;
        if (!(k[i] = (char)*p)) return (int)i;
    }
    return E_NAMETOOLONG;
}
static struct fobj *F(u64 fd) { return (u32)fd < NFD ? cur->proc->fd[(u32)fd] : 0; }
static void set_cloexec(int fd, int on) { cur->proc->cloexec = on ? cur->proc->cloexec | 1UL << fd : cur->proc->cloexec & ~(1UL << fd); }
/* resolve a user path relative to dirfd; empty != 0 permits "" meaning dirfd itself */
static int upath(int dirfd, u64 u, int follow, int empty, char *out) {
    char raw[KPATH_MAX];
    int n = u ? cstr(raw, u, sizeof raw) : 0;
    if (n < 0) return n;
    const char *base = cur->proc->cwd;
    if (dirfd != AT_CWD && (!n || *raw != '/')) {
        struct fobj *f = F((u64)dirfd);
        if (!f) return E_BADF;
        if (!f->path) return E_NOTDIR;
        base = f->path;
    }
    if (!n) return empty ? (strlcpy(out, base, KPATH_MAX), 0) : E_NOENT;
    return lx_walk(base, raw, follow, out);
}

/* ---- stat ---- */
struct lstat {
    u64 dev, ino, nlink;
    u32 mode, uid, gid, pad;
    u64 rdev, size, blksize, blocks, atime, ansec, mtime, mnsec, ctime, cnsec, unused[3];
};
static int stat_vn(u64 u, const struct vnode *v) {
    u32 type = v->type == KT_DIR ? 040000 : v->type == KT_LINK ? 0120000 : v->mnt->ops == &dev_ops ? 020000 : 0100000;
    struct lstat s = {.dev = (uptr)v->mnt >> 4, .ino = v->ino, .nlink = 1, .mode = type | v->mode, .size = v->size, .blksize = 4096,
                      .blocks = (v->size + 511) / 512, .atime = v->mtime, .mtime = v->mtime, .ctime = v->ctime};
    return cout(u, &s, sizeof s) ? E_FAULT : 0;
}
static void refresh(struct fobj *f) { /* another descriptor may have changed size or times */
    struct vnode v;
    if (f->type == F_FILE && f->path && !vfs_lstat(f->path, &v) && v.ino == f->vn.ino && v.mnt == f->vn.mnt) f->vn = v;
}
static int stat_fd(u64 fd, u64 u) {
    struct fobj *f = F(fd);
    if (!f) return E_BADF;
    if (f->type == F_FILE) return refresh(f), stat_vn(u, &f->vn);
    struct lstat s = {.ino = (uptr)f, .nlink = 1, .blksize = 4096, .size = f->type == F_MEM ? f->size : 0,
                      .mode = f->type == F_TTY ? 020620 : f->type == F_MEM ? 0100444 : 010600, .rdev = f->type == F_TTY ? 0x8800 : 0};
    return cout(u, &s, sizeof s) ? E_FAULT : 0;
}
static int stat_path(int dirfd, u64 path, u64 u, int flags) {
    char a[KPATH_MAX];
    struct vnode v;
    if ((flags & 0x1000) && dirfd != AT_CWD) { /* AT_EMPTY_PATH */
        u8 *c = mm_page(cur->proc->mm, path);
        if (c && !*c) return stat_fd((u64)dirfd, u);
    }
    int r = upath(dirfd, path, !(flags & 0x100), flags & 0x1000, a);
    if (!r) r = vfs_lstat(a, &v);
    return r ? r : stat_vn(u, &v);
}

/* ---- tty ---- */
struct termios {
    u32 iflag, oflag, cflag, lflag;
    u8 line, cc[19];
};
static struct termios tio[NT];
static const struct termios tio_default = {0x500, 5, 0xBF, 0x8A3B, 0, {3, 28, 8, 21, 4, 0, 1, 0, 17, 19, 26, 0, 18, 15, 23, 22}};
void lx_tty_reset(int t) { tio[t] = tio_default; }
int lx_tty_isig(int t) { return tio[t].lflag & 1; }
static int tty_of(const struct fobj *f) {
    if (f->type == F_TTY) return f->term;
    return f->type == F_FILE && dev_isatty(&f->vn) ? cur->proc->term : -1;
}
static long tty_raw(int t, u64 ub, usize n, int nonblock) {
    static char pend[NT][8];
    static const char *const special[] = {"[A", "[B", "[D", "[C", "[H", "[F", "[3~", "[5~", "[6~", "[2~"};
    struct termios *s = &tio[t];
    usize done = 0;
    if (!s->cc[6] && !nonblock) /* VMIN=0: wait at most VTIME */
        for (int i = s->cc[5] * 100; i > 0 && !*pend[t] && !term_ready(t); i--) sleep_ns(1000000);
    while (done < n) {
        if (!*pend[t]) {
            int k = term_pop(t, !done && !nonblock && s->cc[6]);
            if (k < 0) break;
            if (k >= KEY_UP && k <= KEY_INS) ksnprintf(pend[t], 8, "\x1b%s", special[k - KEY_UP]);
            else pend[t][0] = (char)(k == '\n' && !(s->iflag & 0x100) ? '\r' : k), pend[t][1] = 0;
        }
        if (cout(ub + done, pend[t], 1)) return E_FAULT;
        memmove(pend[t], pend[t] + 1, 7);
        done++;
    }
    return !done && nonblock ? E_AGAIN : (long)done;
}
static long tty_ioctl(int t, u64 req, u64 arg) {
    int w, h, v;
    switch (req) {
    case 0x5401: return cout(arg, &tio[t], sizeof *tio) ? E_FAULT : 0;
    case 0x5402: case 0x5403: case 0x5404: return cin(&tio[t], arg, sizeof *tio) ? E_FAULT : 0;
    case 0x5413: {
        term_size(t, &w, &h);
        u16 ws[4] = {(u16)h, (u16)w, 0, 0};
        return cout(arg, ws, sizeof ws) ? E_FAULT : 0;
    }
    case 0x540F: v = term_get_fg(t); return cout(arg, &v, 4) ? E_FAULT : 0;
    case 0x5410:
        if (cin(&v, arg, 4)) return E_FAULT;
        return term_set_fg(t, v), 0;
    case 0x540E: return 0;
    }
    return E_NOTTY;
}

/* ---- read / write ---- */
static long xfer(u64 fd, u64 ub, u64 n, int wr) {
    struct fobj *f = F(fd);
    if (!f) return E_BADF;
    int t = tty_of(f), nb = f->flags & L_NONBLOCK, raw = t >= 0 && !(tio[t].lflag & 2);
    while (!wr && !(raw && !tio[t].cc[6]) && ((f->type == F_PIPE_R && !f->pipe->n && f->pipe->writers) || (t >= 0 && !term_ready(t)))) {
        if (nb) return E_AGAIN;
        if (lx_pending()) return E_INTR;
        if (t >= 0) term_wait(t);
        else block_on(f->pipe);
    }
    if (!wr && raw) return tty_raw(t, ub, n, nb);
    u64 done = 0;
    while (done < n) {
        u8 *k = mm_page(cur->proc->mm, ub + done);
        usize c = UPAGE - ((ub + done) & (UPAGE - 1));
        if (!k) return done ? (long)done : E_FAULT;
        if (c > n - done) c = n - done;
        long r = wr ? fo_write(f, k, c) : fo_read(f, k, c);
        if (r == E_PIPE) lx_signal(cur->proc, 13); /* SIGPIPE */
        if (r < 0) return done ? (long)done : r;
        done += (u64)r;
        if ((usize)r < c || (!wr && (t >= 0 || f->type == F_PIPE_R))) break; /* never block for more */
    }
    return (long)done;
}
static long xfer_at(u64 fd, u64 ub, u64 n, u64 off, int wr) {
    struct fobj *f = F(fd);
    if (!f) return E_BADF;
    if (f->type != F_FILE && f->type != F_MEM) return -29; /* ESPIPE */
    u64 pos = f->pos;
    f->pos = off;
    long r = xfer(fd, ub, n, wr);
    f->pos = pos;
    return r;
}
static long xferv(u64 fd, u64 uiov, int cnt, int wr) {
    long done = 0;
    if (cnt < 0 || cnt > 1024) return E_INVAL;
    for (int i = 0; i < cnt; i++) {
        u64 v[2];
        if (cin(v, uiov + 16 * (u64)i, 16)) return E_FAULT;
        if (!v[1]) continue;
        long r = xfer(fd, v[0], v[1], wr);
        if (r < 0) return done ? done : r;
        done += r;
        if ((u64)r < v[1]) break;
    }
    return done;
}

/* ---- names ---- */
static long do_open(int dirfd, u64 path, int flags, u32 mode) {
    char a[KPATH_MAX];
    struct vnode v;
    struct fobj *f;
    int r = upath(dirfd, path, !(flags & 0x20000), 0, a); /* O_NOFOLLOW */
    if (r) return r;
    int found = !vfs_lstat(a, &v);
    if (found && v.type == KT_LINK) return E_LOOP;
    if (found && v.type != KT_DIR && (flags & 0x10000)) return E_NOTDIR; /* O_DIRECTORY */
    if ((r = vfs_open(a, flags & (3 | O_CREAT | O_EXCL | O_TRUNC | O_APPEND), &f))) return r;
    if (!found && (flags & O_CREAT)) {
        vfs_chmod(a, mode & ~cur->proc->umask & 07777);
        if (f->type == F_FILE) vfs_lstat(a, &f->vn);
    }
    if ((f->path = kmalloc(strlen(a) + 1))) strlcpy(f->path, a, strlen(a) + 1);
    f->flags |= flags & L_NONBLOCK;
    int fd = fd_install(cur->proc, f);
    if (fd >= 0) set_cloexec(fd, flags & L_CLOEXEC);
    return fd;
}
static long do_unlink(int dirfd, u64 path, int dir) {
    char a[KPATH_MAX];
    struct vnode v;
    int r = upath(dirfd, path, 0, 0, a);
    if (!r) r = vfs_lstat(a, &v);
    if (!r && dir != (v.type == KT_DIR)) r = dir ? E_NOTDIR : E_ISDIR;
    return r ? r : vfs_unlink(a);
}
static long do_mkdir(int dirfd, u64 path, u32 mode) {
    char a[KPATH_MAX];
    struct vnode v;
    int r = upath(dirfd, path, 0, 0, a);
    if (!r && !vfs_lstat(a, &v)) r = E_EXIST;
    if (!r) r = vfs_mkdir(a);
    if (!r) vfs_chmod(a, mode & ~cur->proc->umask & 07777);
    return r;
}
static long do_rename(int od, u64 o, int nd, u64 n, u32 flags) {
    char a[KPATH_MAX], b[KPATH_MAX];
    struct vnode v;
    int r = upath(od, o, 0, 0, a);
    if (!r) r = upath(nd, n, 0, 0, b);
    if (!r && flags) r = flags == 1 && !vfs_lstat(b, &v) ? E_EXIST : flags == 1 ? 0 : E_INVAL; /* NOREPLACE */
    return r ? r : vfs_rename(a, b);
}
static long do_symlink(u64 target, int dirfd, u64 path) {
    char t[KPATH_MAX], a[KPATH_MAX];
    int r = cstr(t, target, sizeof t);
    if (r < 0) return r;
    r = upath(dirfd, path, 0, 0, a);
    return r ? r : vfs_symlink(t, a);
}
static long do_readlink(int dirfd, u64 path, u64 ub, u64 n) {
    char a[KPATH_MAX], t[KPATH_MAX];
    if (cstr(t, path, sizeof t) >= 0 && !strcmp(t, "/proc/self/exe")) strlcpy(t, cur->proc->mm->exe, sizeof t);
    else {
        int r = upath(dirfd, path, 0, 0, a);
        if (r) return r;
        long l = vfs_readlink(a, t, sizeof t - 1);
        if (l < 0) return l;
        t[l] = 0;
    }
    usize l = strlen(t);
    if (l > n) l = n;
    return cout(ub, t, l) ? E_FAULT : (long)l;
}
static long do_access(int dirfd, u64 path, int mode) {
    char a[KPATH_MAX];
    struct vnode v;
    int r = upath(dirfd, path, 1, 0, a);
    if (!r) r = vfs_lstat(a, &v);
    return r ? r : (mode & 1) && v.type == KT_FILE && !(v.mode & 0111) ? -13 : 0;
}
static long do_chmod(int dirfd, u64 path, u32 mode) {
    char a[KPATH_MAX];
    int r = upath(dirfd, path, 1, 0, a);
    return r ? r : vfs_chmod(a, mode);
}
static long chdir_abs(const char *a) {
    struct vnode v;
    int r = vfs_stat(a, &v);
    if (!r && v.type != KT_DIR) r = E_NOTDIR;
    if (!r) strlcpy(cur->proc->cwd, a, sizeof cur->proc->cwd);
    return r;
}
/* touch(1) semantics only: "set to now" rewrites the size, which stamps mtime; other times are ignored */
static long do_utime(int dirfd, u64 path, u64 times, int flags) {
    char a[KPATH_MAX];
    struct vnode v;
    struct fobj *f;
    u64 t[4];
    int r = upath(dirfd, path, !(flags & 0x100), !path, a);
    if (!r) r = vfs_lstat(a, &v);
    if (r) return r;
    if (times && (cin(t, times, sizeof t) || t[3] != 0x3FFFFFFF)) return 0; /* UTIME_NOW */
    if (v.type == KT_FILE && !vfs_open(a, O_WRONLY, &f)) {
        if (f->vn.mnt->ops->truncate) f->vn.mnt->ops->truncate(&f->vn, v.size);
        fo_put(f);
    }
    return 0;
}
static long do_getdents(u64 fd, u64 ub, u64 n) {
    struct fobj *f = F(fd);
    if (!f) return E_BADF;
    if (f->type != F_FILE || f->vn.type != KT_DIR || !f->path) return E_NOTDIR;
    u64 done = 0;
    for (;; f->pos++) {
        struct kdirent d = {0};
        if (f->pos < 2) strlcpy(d.name, f->pos ? ".." : ".", sizeof d.name), d.type = KT_DIR;
        else if (vfs_readdir(f->path, (int)f->pos - 2, &d)) break;
        u8 e[19 + sizeof d.name + 8] = {0};
        usize len = strlen(d.name), rl = (19 + len + 1 + 7) & ~7UL;
        if (done + rl > n) return done ? (long)done : E_INVAL;
        *(u64 *)e = f->pos + 1;
        *(u64 *)(e + 8) = f->pos + 1;
        *(u16 *)(e + 16) = (u16)rl;
        e[18] = d.type == KT_DIR ? 4 : d.type == KT_LINK ? 10 : 8;
        memcpy(e + 19, d.name, len);
        if (cout(ub + done, e, rl)) return E_FAULT;
        done += rl;
    }
    return (long)done;
}

/* ---- descriptors ---- */
static long dup_from(u64 fd, int min, int cloexec) {
    struct fobj *f = F(fd);
    if (!f) return E_BADF;
    for (int i = min < 0 ? 0 : min; i < NFD; i++)
        if (!cur->proc->fd[i]) {
            cur->proc->fd[i] = fo_ref(f);
            set_cloexec(i, cloexec);
            return i;
        }
    return E_NFILE;
}
static long do_fcntl(u64 fd, int cmd, u64 arg) {
    struct fobj *f = F(fd);
    if (!f) return E_BADF;
    switch (cmd) {
    case 0: case 1030: return dup_from(fd, (int)arg, cmd == 1030);
    case 1: return cur->proc->cloexec >> fd & 1;
    case 2: return set_cloexec((int)fd, arg & 1), 0;
    case 3: return f->type == F_TTY ? 2 | (f->flags & L_NONBLOCK) : f->type == F_PIPE_W ? 1 | (f->flags & L_NONBLOCK) : f->flags;
    case 4: f->flags = (f->flags & ~(O_APPEND | L_NONBLOCK)) | ((int)arg & (O_APPEND | L_NONBLOCK)); return 0;
    case 5: { /* F_GETLK: nobody else holds it */
        u16 unlck = 2;
        return cout(arg, &unlck, 2) ? E_FAULT : 0;
    }
    case 6: case 7: return 0;
    }
    return E_INVAL;
}
static long do_lseek(u64 fd, long off, int whence) {
    struct fobj *f = F(fd);
    if (!f) return E_BADF;
    if (f->type != F_FILE && f->type != F_MEM) return -29;
    if (f->type == F_FILE && f->vn.type == KT_DIR) return whence ? E_INVAL : (long)(f->pos = (u64)off);
    refresh(f);
    return io_seek((int)fd, off, whence);
}
static long do_pipe(u64 ufds, int flags) {
    int fds[2], r = io_pipe(fds);
    if (r) return r;
    for (int i = 0; i < 2; i++) {
        F((u64)fds[i])->flags |= flags & L_NONBLOCK;
        set_cloexec(fds[i], flags & L_CLOEXEC);
    }
    return cout(ufds, fds, sizeof fds) ? E_FAULT : 0;
}

/* ---- poll / select: readiness is re-checked every millisecond ---- */
static int ready(u64 fd, int want) {
    struct fobj *f = F(fd);
    if (!f) return 0x20; /* POLLNVAL */
    int t = tty_of(f);
    if (t >= 0) return want & ((term_ready(t) ? 1 : 0) | 4);
    if (f->type == F_PIPE_R) return (want & (f->pipe->n ? 1 : 0)) | (f->pipe->writers ? 0 : 0x10);
    if (f->type == F_PIPE_W) return (want & (f->pipe->n < sizeof f->pipe->buf ? 4 : 0)) | (f->pipe->readers ? 0 : 8);
    return want & 5;
}
static long do_poll(u64 ufds, u64 n, u64 ms) {
    if (n > NFD) return E_INVAL;
    struct {
        int fd;
        u16 events, revents;
    } p[NFD];
    if (cin(p, ufds, n * sizeof *p)) return E_FAULT;
    for (u64 end = ms == ~0UL ? ms : uptime_ms() + ms;; sleep_ns(1000000)) {
        long hits = 0;
        for (u64 i = 0; i < n; i++) hits += (p[i].revents = p[i].fd < 0 ? 0 : (u16)ready((u64)p[i].fd, p[i].events)) != 0;
        if (!hits && lx_pending()) return E_INTR;
        if (hits || uptime_ms() >= end) return cout(ufds, p, n * sizeof *p) ? E_FAULT : hits;
    }
}
static long do_select(int n, const u64 sets[3], u64 ms) { /* NFD <= 64: one word per set */
    u64 in[3] = {0}, out[3];
    if (n < 0) return E_INVAL;
    if (n > NFD) n = NFD;
    for (int s = 0; s < 3; s++)
        if (sets[s] && cin(&in[s], sets[s], 8)) return E_FAULT;
    for (u64 end = ms == ~0UL ? ms : uptime_ms() + ms;; sleep_ns(1000000)) {
        long hits = 0;
        memset(out, 0, sizeof out);
        for (int i = 0; i < n; i++)
            for (int s = 0; s < 2; s++)
                if (in[s] >> i & 1) {
                    if (!F((u64)i)) return E_BADF;
                    if (ready((u64)i, s ? 4 : 1) & (s ? 4 | 8 : 1 | 0x10)) out[s] |= 1UL << i, hits++;
                }
        if (!hits && lx_pending()) return E_INTR;
        if (!hits && uptime_ms() < end) continue;
        for (int s = 0; s < 3; s++)
            if (sets[s] && cout(sets[s], &out[s], 8)) return E_FAULT;
        return hits;
    }
}
/* optional timeout struct {sec, sub} -> milliseconds; ~0 = forever */
static u64 timeout_ms(u64 u, u64 per_ms) {
    u64 t[2];
    return !u || cin(t, u, 16) ? ~0UL : t[0] * 1000 + t[1] / per_ms;
}
static long do_statfs(u64 u) {
    u32 fr, tot;
    slab_space(&fr, &tot);
    u64 s[15] = {0x42414C53, 4096, tot / 8, fr / 8, fr / 8, 65536, 32768, 0, 207, 4096};
    return cout(u, s, sizeof s) ? E_FAULT : 0;
}

long lx_file(long nr, const u64 a[6], int *handled) {
    struct fobj *f;
    switch (nr) {
    case 0: return xfer(a[0], a[1], a[2], 0);
    case 1: return xfer(a[0], a[1], a[2], 1);
    case 2: return do_open(AT_CWD, a[0], (int)a[1], (u32)a[2]);
    case 3:
        if (!F(a[0])) return E_BADF;
        set_cloexec((int)a[0], 0);
        return io_close((int)a[0]);
    case 4: return stat_path(AT_CWD, a[0], a[1], 0);
    case 5: return stat_fd(a[0], a[1]);
    case 6: return stat_path(AT_CWD, a[0], a[1], 0x100);
    case 7: return do_poll(a[0], a[1], (int)a[2] < 0 ? ~0UL : (u64)(int)a[2]);
    case 8: return do_lseek(a[0], (long)a[1], (int)a[2]);
    case 16:
        if (!(f = F(a[0]))) return E_BADF;
        if (a[1] == 0x5451 || a[1] == 0x5450) return set_cloexec((int)a[0], a[1] == 0x5451), 0;
        return tty_of(f) >= 0 ? tty_ioctl(tty_of(f), a[1], a[2]) : E_NOTTY;
    case 17: return xfer_at(a[0], a[1], a[2], a[3], 0);
    case 18: return xfer_at(a[0], a[1], a[2], a[3], 1);
    case 19: return xferv(a[0], a[1], (int)a[2], 0);
    case 20: return xferv(a[0], a[1], (int)a[2], 1);
    case 21: return do_access(AT_CWD, a[0], (int)a[1]);
    case 22: return do_pipe(a[0], 0);
    case 270: {
        u64 ss;
        if (a[5] && !cin(&ss, a[5], 8)) lx_tmpmask(ss);
    } /* fall through */
    case 23: return do_select((int)a[0], a + 1, timeout_ms(a[4], nr == 23 ? 1000 : 1000000));
    case 32: return dup_from(a[0], 0, 0);
    case 33:
    case 292: {
        if (nr == 292 && a[0] == a[1]) return E_INVAL;
        long r = io_dup2((int)a[0], (int)a[1]);
        if (r >= 0 && a[0] != a[1]) set_cloexec((int)r, nr == 292 && (a[2] & L_CLOEXEC));
        return r;
    }
    case 72: return do_fcntl(a[0], (int)a[1], a[2]);
    case 73: return F(a[0]) ? 0 : E_BADF; /* flock */
    case 74: case 75: return io_fsync((int)a[0]);
    case 76: {
        long fd = do_open(AT_CWD, a[0], O_WRONLY, 0);
        if (fd < 0) return fd;
        long r = io_ftruncate((int)fd, a[1]);
        io_close((int)fd);
        return r;
    }
    case 77: return io_ftruncate((int)a[0], a[1]);
    case 79: {
        usize n = strlen(cur->proc->cwd) + 1;
        return n > a[1] ? -34 : cout(a[0], cur->proc->cwd, n) ? E_FAULT : (long)n;
    }
    case 80: {
        char p[KPATH_MAX];
        int r = upath(AT_CWD, a[0], 1, 0, p);
        return r ? r : chdir_abs(p);
    }
    case 81:
        f = F(a[0]);
        return !f ? E_BADF : f->path ? chdir_abs(f->path) : E_NOTDIR;
    case 82: return do_rename(AT_CWD, a[0], AT_CWD, a[1], 0);
    case 83: return do_mkdir(AT_CWD, a[0], (u32)a[1]);
    case 84: return do_unlink(AT_CWD, a[0], 1);
    case 85: return do_open(AT_CWD, a[0], O_CREAT | O_WRONLY | O_TRUNC, (u32)a[1]);
    case 86: case 265: return -1; /* no hard links: EPERM makes git and friends fall back to rename */
    case 87: return do_unlink(AT_CWD, a[0], 0);
    case 88: return do_symlink(a[0], AT_CWD, a[1]);
    case 89: return do_readlink(AT_CWD, a[0], a[1], a[2]);
    case 90: return do_chmod(AT_CWD, a[0], (u32)a[1]);
    case 91:
        f = F(a[0]);
        return !f ? E_BADF : f->path ? vfs_chmod(f->path, (u32)a[1]) : 0;
    case 92: case 93: case 94: case 260: return 0; /* chown: everything is root */
    case 95: {
        u32 old = cur->proc->umask;
        cur->proc->umask = (u32)a[0] & 0777;
        return old;
    }
    case 137: case 138: return do_statfs(a[1]);
    case 217: return do_getdents(a[0], a[1], a[2]);
    case 221: case 285: return nr == 221 ? 0 : -95; /* fadvise ok; fallocate EOPNOTSUPP */
    case 257: return do_open((int)a[0], a[1], (int)a[2], (u32)a[3]);
    case 258: return do_mkdir((int)a[0], a[1], (u32)a[2]);
    case 262: return stat_path((int)a[0], a[1], a[2], (int)a[3]);
    case 263: return do_unlink((int)a[0], a[1], (a[2] & 0x200) != 0);
    case 264: return do_rename((int)a[0], a[1], (int)a[2], a[3], 0);
    case 316: return do_rename((int)a[0], a[1], (int)a[2], a[3], (u32)a[4]);
    case 266: return do_symlink(a[0], (int)a[1], a[2]);
    case 267: return do_readlink((int)a[0], a[1], a[2], a[3]);
    case 268: case 452: return do_chmod((int)a[0], a[1], (u32)a[2]);
    case 269: return do_access((int)a[0], a[1], (int)a[2]);
    case 439: return do_access((int)a[0], a[1], (int)a[2]);
    case 271:
        lx_tmpmask(a[3]);
        return do_poll(a[0], a[1], timeout_ms(a[2], 1000000));
    case 280: return do_utime((int)a[0], a[1], a[2], (int)a[3]);
    case 293: return do_pipe(a[0], (int)a[1]);
    case 295: case 296: {
        if (!(f = F(a[0]))) return E_BADF;
        u64 pos = f->pos;
        f->pos = a[3];
        long r = xferv(a[0], a[1], (int)a[2], nr == 296);
        f->pos = pos;
        return r;
    }
    }
    *handled = 0;
    return 0;
}
