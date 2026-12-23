#include "kernel.h"
#define NMOUNT 16
static struct mount mounts[NMOUNT];
extern const struct fsops dev_ops;
static int prefix(const char *a, const char *b) {
    usize n = strlen(a);
    return !strcmp(a, "/") ? b[0] == '/' : !strncmp(a, b, n) && (b[n] == 0 || b[n] == '/');
}
static struct mount *new_mount(const char *path, const char *source, const struct fsops *ops, int dev, int flags, int builtin) {
    for (int i = 0; i < NMOUNT; i++)
        if (!mounts[i].active) {
            struct mount *m = &mounts[i];
            memset(m, 0, sizeof *m);
            strlcpy(m->path, path, sizeof m->path);
            strlcpy(m->source, source ? source : "none", sizeof m->source);
            m->ops = ops;
            m->dev = dev;
            m->flags = flags;
            m->builtin = builtin;
            m->active = 1;
            return m;
        }
    return 0;
}
static struct mount *find_mount(const char *p, const char **rel) {
    struct mount *best = 0;
    usize bl = 0;
    for (int i = 0; i < NMOUNT; i++) {
        struct mount *m = &mounts[i];
        if (!m->active || !prefix(m->path, p)) continue;
        usize n = strlen(m->path);
        if (!best || n > bl) {
            best = m;
            bl = n;
        }
    }
    if (!best) return 0;
    *rel = !strcmp(best->path, "/") ? p : (p[bl] ? p + bl : "/");
    return best;
}
static int disk_number(const char *s) {
    if (strncmp(s, "/dev/disk", 9)) return E_INVAL;
    s += 9;
    if (!*s) return E_INVAL;
    unsigned long n = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return E_INVAL;
        unsigned d = (unsigned)(*s - '0');
        if (n > (0x7fffffffUL - d) / 10) return E_INVAL;
        n = n * 10 + d;
    }
    return n < (unsigned long)block_ndevs ? (int)n : E_NOENT;
}
int vfs_init(void) {
    memset(mounts, 0, sizeof mounts);
    struct mount *m = new_mount("/", "none", &slab_ops, -1, 0, 1);
    if (!m) return E_NOSPC;
    int r = slabfs_attach(m, -1);
    if (r) {
        memset(m, 0, sizeof *m);
        return r;
    }
    ksnprintf(m->source, sizeof m->source, "/dev/disk%d", m->dev);
    if (!new_mount("/tmp", "none", &ram_ops, -1, 0, 1) || !new_mount("/proc", "none", &proc_ops, -1, MNT_RDONLY, 1) || !new_mount("/dev", "none", &dev_ops, -1, 0, 1)) return E_NOSPC;
    return 0;
}
int vfs_abspath(const char *cwd, const char *p, char *out, usize n) {
    char tmp[KPATH_MAX * 2];
    if (*p == '/') strlcpy(tmp, p, sizeof tmp);
    else ksnprintf(tmp, sizeof tmp, "%s/%s", cwd, p);
    usize o = 0;
    const char *s = tmp;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char *e = s;
        while (*e && *e != '/') e++;
        usize l = (usize)(e - s);
        if (l == 1 && s[0] == '.') {
        } else if (l == 2 && s[0] == '.' && s[1] == '.') {
            while (o > 0 && out[o - 1] != '/') o--;
            if (o) o--;
        } else {
            if (o + 1 + l + 1 > n) return E_NAMETOOLONG;
            out[o++] = '/';
            memcpy(out + o, s, l);
            o += l;
        }
        s = e;
    }
    if (!o) out[o++] = '/';
    out[o] = 0;
    return 0;
}
int vfs_lstat(const char *abs, struct vnode *vn) {
    const char *rel;
    struct mount *m = find_mount(abs, &rel);
    return m ? m->ops->lookup(m, rel, vn) : E_NOENT;
}
static int resolve_link(const char *abs, char *out, usize outsz, struct mount **om, const char **orel, struct vnode *ovn) {
    char cur[KPATH_MAX];
    strlcpy(cur, abs, sizeof cur);
    for (int depth = 0; depth < 8; depth++) {
        const char *rel;
        struct mount *m = find_mount(cur, &rel);
        if (!m) return E_NOENT;
        struct vnode vn;
        int r = m->ops->lookup(m, rel, &vn);
        if (r || vn.type != KT_LINK || !m->ops->readlink) {
            if (out && outsz) strlcpy(out, cur, outsz);
            if (om) *om = m;
            if (orel) find_mount(out, orel);
            if (ovn) *ovn = vn;
            return r;
        }
        char tgt[KPATH_MAX];
        long lr = m->ops->readlink(m, rel, tgt, sizeof tgt - 1);
        if (lr < 0) return (int)lr;
        tgt[lr] = 0;
        char base[KPATH_MAX];
        strlcpy(base, cur, sizeof base);
        char *s = base + strlen(base);
        while (s > base && *s != '/') s--;
        if (s == base) {
            base[0] = '/';
            base[1] = 0;
        } else *s = 0;
        r = vfs_abspath(base, tgt, cur, sizeof cur);
        if (r) return r;
    }
    return E_LOOP;
}
int vfs_stat(const char *abs, struct vnode *vn) { return resolve_link(abs, 0, 0, 0, 0, vn); }
long vfs_pread(const struct vnode *vn, u64 off, void *buf, usize n) { return vn->mnt->ops->read(vn, off, buf, n); }
static void parent_of(const char *abs, char *out) {
    strlcpy(out, abs, KPATH_MAX);
    char *s = out + strlen(out);
    while (s > out && *s != '/') s--;
    if (s == out) {
        out[0] = '/';
        out[1] = 0;
    } else *s = 0;
}
int vfs_open(const char *abs, int flags, struct fobj **out) {
    char res[KPATH_MAX];
    const char *rel;
    struct mount *m;
    struct vnode vn;
    int r;
    if (flags & O_NOFOLLOW) {
        strlcpy(res, abs, sizeof res);
        m = find_mount(res, &rel);
        if (!m) return E_NOENT;
        r = m->ops->lookup(m, rel, &vn);
        if (!r && vn.type == KT_LINK) return E_LOOP;
    } else {
        r = resolve_link(abs, res, sizeof res, &m, &rel, &vn);
        if (!m) return E_NOENT;
        if (r == E_LOOP) return E_LOOP;
    }
    int wr = (flags & (O_WRONLY | O_RDWR)) != 0;
    if (wr && (m->flags & MNT_RDONLY)) return E_ROFS;
    if (!r && (flags & O_CREAT) && (flags & O_EXCL)) return E_EXIST;
    struct fobj *f;
    if (m->ops->snapshot) {
        if (wr) return E_ROFS;
        if (r) return r;
        if (vn.type == KT_DIR) {
            f = fo_new(F_FILE);
            if (!f) return E_NFILE;
            f->vn = vn;
            *out = f;
            return 0;
        }
        usize n;
        char *buf = m->ops->snapshot(rel, &n);
        if (!buf) return E_NOMEM;
        f = fo_new(F_MEM);
        if (!f) {
            kfree(buf);
            return E_NFILE;
        }
        f->buf = (u8 *)buf;
        f->size = f->cap = (u32)n;
        *out = f;
        return 0;
    }
    if (r && !(r == E_NOENT && (flags & O_CREAT))) return r;
    if (wr && !r && vn.type == KT_DIR) return E_ISDIR;
    if (!wr) {
        if (r) return r;
        f = fo_new(F_FILE);
        if (!f) return E_NFILE;
        f->vn = vn;
        *out = f;
        return 0;
    }
    if (m->ops->commit) {
        char par[KPATH_MAX];
        struct vnode pv;
        parent_of(abs, par);
        if (r && (vfs_stat(par, &pv) || pv.type != KT_DIR)) return E_NOENT;
        f = fo_new(F_MEM);
        if (!f) return E_NFILE;
        f->flags = O_WRONLY;
        f->vn.mnt = m;
        f->vn.type = KT_FILE;
        if (!r && !(flags & O_TRUNC) && vn.size) {
            f->buf = kmalloc(vn.size + 1);
            f->cap = vn.size + 1;
            if (!f->buf || vfs_pread(&vn, 0, f->buf, vn.size) != (long)vn.size) {
                kfree(f->buf);
                f->buf = 0;
                f->ref = 0;
                f->type = F_NONE;
                return E_IO;
            }
            f->size = vn.size;
        }
        f->commit = kmalloc(strlen(rel) + 1);
        if (!f->commit) {
            kfree(f->buf);
            f->buf = 0;
            f->ref = 0;
            f->type = F_NONE;
            return E_NOMEM;
        }
        strlcpy(f->commit, rel, strlen(rel) + 1);
        f->pos = f->size;
        *out = f;
        return 0;
    }
    if (r) {
        if (!m->ops->create) return E_ROFS;
        r = m->ops->create(m, rel, &vn);
        if (r) return r;
    }
    if ((flags & O_TRUNC) && m->ops->truncate) {
        r = m->ops->truncate(&vn, 0);
        if (r) return r;
        vn.size = 0;
    }
    f = fo_new(F_FILE);
    if (!f) return E_NFILE;
    f->vn = vn;
    f->flags = flags & (O_RDONLY | O_WRONLY | O_RDWR | O_APPEND);
    f->pos = (flags & O_APPEND) ? vn.size : 0;
    *out = f;
    return 0;
}
int vfs_readdir(const char *abs, int idx, struct kdirent *d) {
    const char *rel;
    struct mount *m = find_mount(abs, &rel);
    return m ? m->ops->readdir(m, rel, idx, d) : E_NOENT;
}
int vfs_mkdir(const char *abs) {
    const char *rel;
    struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    if (m->flags & MNT_RDONLY) return E_ROFS;
    return m->ops->mkdir ? m->ops->mkdir(m, rel) : E_ROFS;
}
int vfs_unlink(const char *abs) {
    const char *rel;
    struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    if (m->flags & MNT_RDONLY) return E_ROFS;
    return m->ops->unlink ? m->ops->unlink(m, rel) : E_ROFS;
}
int vfs_rename(const char *oldabs, const char *newabs) {
    const char *orel, *nrel;
    struct mount *om = find_mount(oldabs, &orel);
    struct mount *nm = find_mount(newabs, &nrel);
    if (!om || !nm) return E_NOENT;
    if (om != nm) return E_EXDEV;
    if (om->flags & MNT_RDONLY) return E_ROFS;
    return om->ops->rename ? om->ops->rename(om, orel, nrel) : E_ROFS;
}
int vfs_chmod(const char *abs, u32 mode) {
    const char *rel;
    struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    if (m->flags & MNT_RDONLY) return E_ROFS;
    return m->ops->chmod ? m->ops->chmod(m, rel, mode) : E_ROFS;
}
int vfs_symlink(const char *target, const char *linkabs) {
    const char *rel;
    struct mount *m = find_mount(linkabs, &rel);
    if (!m) return E_NOENT;
    if (m->flags & MNT_RDONLY) return E_ROFS;
    return m->ops->symlink ? m->ops->symlink(m, target, rel) : E_ROFS;
}
long vfs_readlink(const char *abs, char *buf, usize n) {
    const char *rel;
    struct mount *m = find_mount(abs, &rel);
    if (!m) return E_NOENT;
    return m->ops->readlink ? m->ops->readlink(m, rel, buf, n) : E_INVAL;
}
int vfs_commit(struct mount *m, const char *rel, const void *buf, u32 n) {
    if (!m || !m->active) return E_NOENT;
    if (m->flags & MNT_RDONLY) return E_ROFS;
    return m->ops->commit ? m->ops->commit(m, rel, buf, n) : E_ROFS;
}
int vfs_mount(const char *source, const char *target, const char *type, int flags) {
    if (!source || !target || !type || target[0] != '/' || strlen(target) >= KPATH_MAX) return E_INVAL;
    if (strcmp(type, "slabfs") || (flags & ~MNT_RDONLY)) return E_INVAL;
    if (!strcmp(target, "/")) return E_BUSY;
    int dev = disk_number(source);
    if (dev < 0) return dev;
    if (block_devs[dev].sector_size != 512) return E_INVAL;
    if (!(flags & MNT_RDONLY) && !block_devs[dev].ops->write) return E_ROFS;
    struct vnode vn;
    int r = vfs_stat(target, &vn);
    if (r) return r;
    if (vn.type != KT_DIR) return E_NOTDIR;
    for (int i = 0; i < NMOUNT; i++)
        if (mounts[i].active)
            if (!strcmp(mounts[i].path, target) || mounts[i].dev == dev) return E_BUSY;
    struct mount *m = new_mount(target, source, &slab_ops, dev, flags, 0);
    if (!m) return E_NOSPC;
    r = slabfs_attach(m, dev);
    if (r) {
        memset(m, 0, sizeof *m);
        return r;
    }
    return 0;
}
int vfs_umount(const char *target) {
    struct mount *m = 0;
    for (int i = 0; i < NMOUNT; i++)
        if (mounts[i].active && !strcmp(mounts[i].path, target)) {
            m = &mounts[i];
            break;
        }
    if (!m) return E_NOENT;
    if (m->builtin) return E_BUSY;
    for (int i = 0; i < NMOUNT; i++)
        if (mounts[i].active && (&mounts[i] != m) && prefix(m->path, mounts[i].path)) return E_BUSY;
    if (fo_mount_busy(m)) return E_BUSY;
    for (usize i = 0; i < proc_cap; i++) {
        struct proc *p = procs[i];
        if (p && p->state == P_RUN && prefix(m->path, p->cwd)) return E_BUSY;
    }
    slabfs_detach(m);
    memset(m, 0, sizeof *m);
    return 0;
}
static const char *fs_name(const struct mount *m) {
    if (m->ops == &slab_ops) return "slabfs";
    if (m->ops == &ram_ops) return "ramfs";
    if (m->ops == &proc_ops) return "procfs";
    if (m->ops == &dev_ops) return "devfs";
    return "unknown";
}
usize vfs_mountinfo(char *buf, usize cap) {
    if (!cap) return 0;
    usize o = 0;
    buf[0] = 0;
    for (int i = 0; i < NMOUNT; i++)
        if (mounts[i].active) {
            struct mount *m = &mounts[i];
            int n = ksnprintf(buf + o, cap - o, "%s %s %s %s 0 0\n", m->source, m->path, fs_name(m), (m->flags & MNT_RDONLY) ? "ro" : "rw");
            if (n < 0) break;
            if ((usize)n >= cap - o) {
                o = cap - 1;
                break;
            }
            o += (usize)n;
        }
    buf[o] = 0;
    return o;
}