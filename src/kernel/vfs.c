#include "kernel.h"
/* Tiny VFS: mount table (longest-prefix match), absolute-path resolution, fd table. */
#define NMOUNT 4
#define NFILE  16
static struct mount mounts[NMOUNT]; static int nmounts;
static struct file { int used, flags; struct vnode vn; u32 pos; } files[NFILE];

static int add_mount(const char *path, const struct fsops *ops){
    if (nmounts == NMOUNT) return E_NOSPC;
    mounts[nmounts++] = (struct mount){ path, ops }; return 0;
}
int vfs_init(void){
    add_mount("/", &slab_ops);
    add_mount("/tmp", &ram_ops);
    ramfs_init();
    return slabfs_mount(&mounts[0]);
}
static struct mount *find_mount(const char *p, const char **rel){
    struct mount *best = 0; size_t bl = 0;
    for (int i = 0; i < nmounts; i++) {
        size_t l = strlen(mounts[i].path);
        int ok = l == 1 || (!strncmp(p, mounts[i].path, l) && (p[l] == 0 || p[l] == '/'));
        if (ok && (!best || l > bl)) { best = &mounts[i]; bl = l; }
    }
    if (!best) return 0;
    *rel = bl == 1 ? p : (p[bl] ? p + bl : "/");
    return best;
}
int vfs_abspath(const char *cwd, const char *p, char *out, size_t n){
    char tmp[256];
    if (*p == '/') strlcpy(tmp, p, sizeof tmp); else ksnprintf(tmp, sizeof tmp, "%s/%s", cwd, p);
    size_t o = 0; const char *s = tmp;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char *e = s; while (*e && *e != '/') e++;
        size_t l = (size_t)(e - s);
        if (l == 1 && s[0] == '.') { }
        else if (l == 2 && s[0] == '.' && s[1] == '.') { while (o > 0 && out[o-1] != '/') o--; if (o) o--; }
        else { if (o + 1 + l + 1 > n) return E_INVAL; out[o++] = '/'; memcpy(out + o, s, l); o += l; }
        s = e;
    }
    if (!o) out[o++] = '/';
    out[o] = 0; return 0;
}
int vfs_stat(const char *abs, struct vnode *vn){
    const char *rel; struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    return m->ops->lookup(m, rel, vn);
}
int vfs_open(const char *abs, int flags){
    int fd = -1;
    for (int i = 0; i < NFILE; i++) if (!files[i].used) { fd = i; break; }
    if (fd < 0) return E_NFILE;
    const char *rel; struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    struct vnode vn;
    int r = m->ops->lookup(m, rel, &vn);
    if (r == E_NOENT && (flags & O_CREAT)) {
        if (!m->ops->create) return E_ROFS;
        r = m->ops->create(m, rel, &vn);
    }
    if (r) return r;
    if ((flags & O_WRONLY) && vn.type == KT_DIR) return E_ISDIR;
    if ((flags & O_WRONLY) && !m->ops->write) return E_ROFS;
    if ((flags & O_TRUNC) && m->ops->truncate) { r = m->ops->truncate(&vn); if (r) return r; vn.size = 0; }
    files[fd] = (struct file){ 1, flags, vn, (flags & O_APPEND) ? vn.size : 0 };
    return fd;
}
long vfs_pread(const struct vnode *vn, u32 off, void *buf, size_t n){
    struct vnode v = *vn;
    return v.mnt->ops->read(&v, off, buf, n);
}
long vfs_read(int fd, void *buf, size_t n){
    if (fd < 0 || fd >= NFILE || !files[fd].used) return E_BADF;
    struct file *f = &files[fd];
    if (f->vn.type == KT_DIR) return E_ISDIR;
    long r = f->vn.mnt->ops->read(&f->vn, f->pos, buf, n);
    if (r > 0) f->pos += (u32)r;
    return r;
}
long vfs_write(int fd, const void *buf, size_t n){
    if (fd < 0 || fd >= NFILE || !files[fd].used) return E_BADF;
    struct file *f = &files[fd];
    if (!(f->flags & O_WRONLY) || !f->vn.mnt->ops->write) return E_ROFS;
    long r = f->vn.mnt->ops->write(&f->vn, f->pos, buf, n);
    if (r > 0) f->pos += (u32)r;
    return r;
}
void vfs_close(int fd){ if (fd >= 0 && fd < NFILE) files[fd].used = 0; }
int vfs_readdir(const char *abs, int idx, struct kdirent *d){
    const char *rel; struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    return m->ops->readdir(m, rel, idx, d);
}
int vfs_unlink(const char *abs){
    const char *rel; struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    if (!m->ops->unlink) return E_ROFS;
    return m->ops->unlink(m, rel);
}
