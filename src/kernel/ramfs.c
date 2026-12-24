#include "kernel.h"
/* /tmp: volatile, heap-backed. Flat table keyed by full path; hierarchy is the path prefix. */
#define NR 1024
#define MAXF (64u << 20)
static struct rf {
    char *path; /* NULL = free slot */
    u8 *buf;
    u32 size, cap, mode, mtime;
    u8 type;
} rf[NR];

static int rfind(const char *p) {
    for (int i = 0; i < NR; i++)
        if (rf[i].path && !strcmp(rf[i].path, p)) return i;
    return -1;
}
static int under(const char *p, const char *dir) {
    usize n = strlen(dir);
    return !strncmp(p, dir, n) && p[n] == '/';
}
static int has_child(const char *dir) {
    for (int i = 0; i < NR; i++)
        if (rf[i].path && under(rf[i].path, dir)) return 1;
    return 0;
}
static int path_ok(const char *p) { /* parent is a dir, name fits kdirent */
    const char *s = p + strlen(p);
    while (s > p && *s != '/') s--;
    if (strlen(s + 1) >= sizeof((struct kdirent *)0)->name) return E_NAMETOOLONG;
    if (s == p) return 0;
    for (int i = 0; i < NR; i++)
        if (rf[i].path && rf[i].type == KT_DIR && strlen(rf[i].path) == (usize)(s - p) && !strncmp(rf[i].path, p, (usize)(s - p))) return 0;
    return E_NOENT;
}
static void drop(int i) {
    kfree(rf[i].path);
    kfree(rf[i].buf);
    memset(&rf[i], 0, sizeof rf[i]);
}
static int add(const char *p, u8 type, u32 mode) { /* slot or -errno */
    if (!p[1] || rfind(p) >= 0) return E_EXIST;
    int r = path_ok(p);
    if (r) return r;
    for (int i = 0; i < NR; i++)
        if (!rf[i].path) {
            usize n = strlen(p) + 1;
            if (!(rf[i].path = kmalloc(n))) return E_NOMEM;
            strlcpy(rf[i].path, p, n);
            rf[i].type = type;
            rf[i].mode = mode;
            rf[i].mtime = (u32)unix_time();
            return i;
        }
    return E_NOSPC;
}
static int resize(struct rf *f, u64 n) {
    if (!f->path) return E_NOENT;
    if (n > MAXF) return E_NOSPC;
    if (n > f->cap) {
        u32 nc = f->cap ? f->cap : 64;
        while (nc < n) nc *= 2;
        u8 *nb = krealloc(f->buf, nc);
        if (!nb) return E_NOMEM;
        f->buf = nb;
        f->cap = nc;
    }
    if (n > f->size) memset(f->buf + f->size, 0, n - f->size);
    f->size = (u32)n;
    f->mtime = (u32)unix_time();
    return 0;
}
static void fill(struct mount *m, int i, struct vnode *o) { *o = (struct vnode){m, rf[i].size, rf[i].mtime, rf[i].mtime, 0, (u32)(i + 2), rf[i].mode, i, rf[i].type}; }

static int r_lookup(struct mount *m, const char *rel, struct vnode *o) {
    if (!rel[1]) {
        *o = (struct vnode){m, 0, 0, 0, 0, 1, 0777, -1, KT_DIR};
        return 0;
    }
    int i = rfind(rel);
    if (i < 0) return E_NOENT;
    fill(m, i, o);
    return 0;
}
static int r_create(struct mount *m, const char *rel, struct vnode *o) {
    int i = add(rel, KT_FILE, 0644);
    if (i < 0) return i;
    fill(m, i, o);
    return 0;
}
static int r_mkdir(struct mount *m, const char *rel) {
    (void)m;
    int i = add(rel, KT_DIR, 0755);
    return i < 0 ? i : 0;
}
static long r_read(const struct vnode *v, u64 off, void *buf, usize n) {
    struct rf *f = &rf[v->idx];
    if (off >= f->size) return 0;
    if (n > f->size - off) n = f->size - off;
    memcpy(buf, f->buf + off, n);
    return (long)n;
}
static long r_write(struct vnode *v, u64 off, const void *buf, usize n) {
    struct rf *f = &rf[v->idx];
    if (off > MAXF || n > MAXF - off) return E_NOSPC;
    int r = resize(f, off + n > f->size ? off + n : f->size);
    if (r) return r;
    memcpy(f->buf + off, buf, n);
    f->mtime = (u32)unix_time();
    v->size = f->size;
    return (long)n;
}
static int r_trunc(struct vnode *v, u64 size) {
    int r = resize(&rf[v->idx], size);
    if (!r) v->size = size;
    return r;
}
static int r_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d) {
    (void)m;
    const char *dir = rel[1] ? rel : "";
    if (*dir) {
        int i = rfind(dir);
        if (i < 0) return E_NOENT;
        if (rf[i].type != KT_DIR) return E_NOTDIR;
    }
    usize n = strlen(dir);
    for (int i = 0, k = 0; i < NR; i++)
        if (rf[i].path && under(rf[i].path, dir) && !strchr(rf[i].path + n + 1, '/') && k++ == idx) {
            strlcpy(d->name, rf[i].path + n + 1, sizeof d->name);
            d->size = rf[i].size;
            d->type = rf[i].type;
            return 0;
        }
    return E_NOENT;
}
static int r_unlink(struct mount *m, const char *rel) {
    (void)m;
    int i = rfind(rel);
    if (i < 0) return E_NOENT;
    if (rf[i].type == KT_DIR && has_child(rel)) return E_NOTEMPTY;
    drop(i);
    return 0;
}
static int r_rename(struct mount *m, const char *o, const char *n) {
    (void)m;
    static char *np[NR]; /* all new paths are allocated before any change */
    int oi = rfind(o);
    if (oi < 0) return E_NOENT;
    if (!strcmp(o, n)) return 0;
    int dir = rf[oi].type == KT_DIR;
    if (!n[1] || (dir && under(n, o))) return E_INVAL;
    int r = path_ok(n), ni = rfind(n);
    if (r) return r;
    if (ni >= 0 && dir != (rf[ni].type == KT_DIR)) return dir ? E_NOTDIR : E_ISDIR;
    if (ni >= 0 && has_child(n)) return E_NOTEMPTY;
    usize ol = strlen(o), nl = strlen(n);
    memset(np, 0, sizeof np);
    for (int i = 0; i < NR && !r; i++)
        if (rf[i].path && (i == oi || under(rf[i].path, o))) {
            usize len = nl + strlen(rf[i].path + ol) + 1;
            if (len > KPATH_MAX) r = E_NAMETOOLONG;
            else if (!(np[i] = kmalloc(len))) r = E_NOMEM;
            else ksnprintf(np[i], len, "%s%s", n, rf[i].path + ol);
        }
    if (!r && ni >= 0) drop(ni);
    for (int i = 0; i < NR; i++)
        if (np[i]) {
            if (r) kfree(np[i]);
            else {
                kfree(rf[i].path);
                rf[i].path = np[i];
            }
        }
    return r;
}
static int r_chmod(struct mount *m, const char *rel, u32 mode) {
    (void)m;
    if (!rel[1]) return 0;
    int i = rfind(rel);
    if (i < 0) return E_NOENT;
    rf[i].mode = mode & 07777u;
    return 0;
}
static int r_symlink(struct mount *m, const char *target, const char *rel) {
    (void)m;
    usize n = strlen(target);
    if (!n || n >= KPATH_MAX) return n ? E_NAMETOOLONG : E_INVAL;
    int i = add(rel, KT_LINK, 0777);
    if (i < 0) return i;
    int r = resize(&rf[i], n);
    if (r) drop(i);
    else memcpy(rf[i].buf, target, n);
    return r;
}
static long r_readlink(struct mount *m, const char *rel, char *buf, usize n) {
    int i = rfind(rel);
    if (i < 0) return E_NOENT;
    if (rf[i].type != KT_LINK) return E_INVAL;
    struct vnode v;
    fill(m, i, &v);
    return r_read(&v, 0, buf, n);
}
const struct fsops ram_ops = {
    .lookup = r_lookup, .read = r_read, .write = r_write, .readdir = r_readdir, .create = r_create, .truncate = r_trunc, .unlink = r_unlink, .mkdir = r_mkdir, .rename = r_rename, .chmod = r_chmod, .symlink = r_symlink, .readlink = r_readlink};