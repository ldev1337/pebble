#include "kernel.h"
/* VFS: mount table (longest prefix), path resolution, open() -> file objects.
 *   /      SlabFS (disk, writable, log-structured)      /tmp   ramfs      /proc   generated text files */
static struct mount mounts[] = { { "/", &slab_ops }, { "/tmp", &ram_ops }, { "/proc", &proc_ops }, { "/dev", &dev_ops } };

int vfs_init(void){ return slabfs_mount(); }
static struct mount *find_mount(const char *p, const char **rel){
    struct mount *best = 0; size_t bl = 0;
    for (unsigned i = 0; i < sizeof mounts / sizeof *mounts; i++) {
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
    return m ? m->ops->lookup(m, rel, vn) : E_NOENT;
}
long vfs_pread(const struct vnode *vn, u64 off, void *buf, size_t n){
    return vn->mnt->ops->read(vn, off, buf, n);
}
static void parent_of(const char *abs, char *out){
    strlcpy(out, abs, 128); char *s = out + strlen(out);
    while (s > out && *s != '/') s--;
    if (s == out) { out[0] = '/'; out[1] = 0; } else *s = 0;
}
int vfs_open(const char *abs, int flags, struct fobj **out){
    const char *rel; struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    int wr = (flags & O_WRONLY) != 0;
    struct vnode vn; int r = m->ops->lookup(m, rel, &vn);
    struct fobj *f;
    if (m->ops->snapshot) {                                   /* /proc/... */
        if (wr) return E_ROFS;
        if (r) return r;
        if (vn.type == KT_DIR) { f = fo_new(F_FILE); if (!f) return E_NFILE; f->u.file.vn = vn; *out = f; return 0; }
        size_t n; char *buf = m->ops->snapshot(rel, &n); if (!buf) return E_NOMEM;
        f = fo_new(F_MEM); if (!f) { kfree(buf); return E_NFILE; }
        f->u.mem.buf = (u8 *)buf; f->u.mem.size = (u32)n; f->u.mem.cap = (u32)n; *out = f; return 0;
    }
    if (r && !(r == E_NOENT && (flags & O_CREAT))) return r;
    if (wr && !r && vn.type == KT_DIR) return E_ISDIR;
    if (!wr) { if (r) return r; f = fo_new(F_FILE); if (!f) return E_NFILE; f->u.file.vn = vn; *out = f; return 0; }
    if (m->ops->commit) {                                      /* SlabFS: buffer in RAM, write back on close */
        char par[128]; struct vnode pv; parent_of(abs, par);
        if (r && (vfs_stat(par, &pv) || pv.type != KT_DIR)) return E_NOENT;
        f = fo_new(F_MEM); if (!f) return E_NFILE;
        f->flags = O_WRONLY | (flags & O_APPEND);
        if (!r && !(flags & O_TRUNC) && vn.size) {
            f->u.mem.buf = kmalloc(vn.size + 1); f->u.mem.cap = vn.size + 1;
            if (!f->u.mem.buf || vfs_pread(&vn, 0, f->u.mem.buf, vn.size) != (long)vn.size) { kfree(f->u.mem.buf); f->type = F_NONE; f->ref = 0; return E_IO; }
            f->u.mem.size = vn.size;
        }
        if ((f->u.mem.commit = kmalloc(strlen(abs) + 1))) strlcpy(f->u.mem.commit, abs, strlen(abs) + 1);
        f->u.mem.pos = f->u.mem.size; *out = f; return 0;
    }
    if (r) { if (!m->ops->create) return E_ROFS; r = m->ops->create(m, rel, &vn); if (r) return r; }
    if ((flags & O_TRUNC) && m->ops->truncate) { r = m->ops->truncate(&vn); if (r) return r; vn.size = 0; }
    f = fo_new(F_FILE); if (!f) return E_NFILE;
    f->u.file.vn = vn; f->flags = O_WRONLY | (flags & O_APPEND); f->u.file.pos = (flags & O_APPEND) ? vn.size : 0; *out = f; return 0;
}
int vfs_readdir(const char *abs, int idx, struct kdirent *d){
    if (!strcmp(abs, "/")) {
        int mounted = 0;
        for (unsigned i = 1; i < sizeof mounts / sizeof *mounts; i++) {
            const char *name = mounts[i].path + 1;
            if (!strchr(name, '/') && mounted++ == idx) {
                strlcpy(d->name, name, sizeof d->name); d->size = 0; d->type = KT_DIR; return 0;
            }
        }
        struct mount *base = &mounts[0];
        int out = mounted;
        for (int j = 0; ; j++) {
            struct kdirent x; int r = base->ops->readdir(base, "/", j, &x);
            if (r) return r;
            int collision = 0;
            for (unsigned i = 1; i < sizeof mounts / sizeof *mounts; i++) {
                const char *name = mounts[i].path + 1;
                if (!strchr(name, '/') && !strcmp(name, x.name)) collision = 1;
            }
            if (collision) continue;
            if (out++ == idx) { *d = x; return 0; }
        }
    }
    const char *rel; struct mount *m = find_mount(abs, &rel);
    return m ? m->ops->readdir(m, rel, idx, d) : E_NOENT;
}
int vfs_mkdir(const char *abs){
    const char *rel; struct mount *m = find_mount(abs, &rel);
    return !m ? E_NOENT : !m->ops->mkdir ? E_ROFS : m->ops->mkdir(m, rel);
}
int vfs_unlink(const char *abs){
    const char *rel; struct mount *m = find_mount(abs, &rel);
    return !m ? E_NOENT : !m->ops->unlink ? E_ROFS : m->ops->unlink(m, rel);
}
int vfs_commit(const char *abs, const void *buf, u32 n){
    const char *rel; struct mount *m = find_mount(abs, &rel);
    return m && m->ops->commit ? m->ops->commit(m, rel, buf, n) : E_ROFS;
}
