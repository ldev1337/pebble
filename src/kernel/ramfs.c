#include "kernel.h"
/* /tmp: flat, volatile, heap-backed. */
#define NR 32
#define MAXF (4u << 20)
static struct rf {
    int used;
    char name[32];
    u8 *buf;
    u32 size, cap;
} rf[NR];

static int rfind(const char *rel) {
    if (rel[0] != '/' || !rel[1] || strchr(rel + 1, '/')) return -1;
    for (int i = 0; i < NR; i++)
        if (rf[i].used && !strcmp(rf[i].name, rel + 1)) return i;
    return -1;
}
static int r_lookup(struct mount *m, const char *rel, struct vnode *o) {
    if (rel[0] == '/' && !rel[1]) {
        *o = (struct vnode){m, 0, 0, 0, 0, 1, 0777, -1, KT_DIR};
        return 0;
    }
    int i = rfind(rel);
    if (i < 0) return E_NOENT;
    *o = (struct vnode){m, rf[i].size, 0, 0, 0, (u32)(i + 2), 0644, i, KT_FILE};
    return 0;
}
static int r_create(struct mount *m, const char *rel, struct vnode *o) {
    if (rel[0] != '/' || !rel[1] || strchr(rel + 1, '/') || strlen(rel + 1) >= 32) return E_INVAL;
    for (int i = 0; i < NR; i++)
        if (!rf[i].used) {
            rf[i] = (struct rf){1, {0}, 0, 0, 0};
            strlcpy(rf[i].name, rel + 1, 32);
            *o = (struct vnode){m, 0, 0, 0, 0, (u32)(i + 2), 0644, i, KT_FILE};
            return 0;
        }
    return E_NOSPC;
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
    if ((u64)off + n > MAXF) return E_NOSPC;
    u32 need = off + (u32)n;
    if (need > f->cap) {
        u32 nc = f->cap ? f->cap : 64;
        while (nc < need) nc *= 2;
        u8 *nb = krealloc(f->buf, nc);
        if (!nb) return E_NOMEM;
        f->buf = nb;
        f->cap = nc;
    }
    if (off > f->size) memset(f->buf + f->size, 0, off - f->size);
    memcpy(f->buf + off, buf, n);
    if (need > f->size) f->size = need;
    v->size = f->size;
    return (long)n;
}
static int r_trunc(struct vnode *v, u64 size) {
    struct rf *f = &rf[v->idx];
    if (size > MAXF) return E_NOSPC;
    if (size > f->size) {
        u32 need = (u32)size;
        if (need > f->cap) {
            u32 nc = f->cap ? f->cap : 64;
            while (nc < need) nc *= 2;
            u8 *nb = krealloc(f->buf, nc);
            if (!nb) return E_NOMEM;
            f->buf = nb;
            f->cap = nc;
        }
        memset(f->buf + f->size, 0, need - f->size);
    }
    f->size = (u32)size;
    v->size = f->size;
    return 0;
}
static int r_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d) {
    (void)m;
    if (!(rel[0] == '/' && !rel[1])) return E_NOTDIR;
    int k = 0;
    for (int i = 0; i < NR; i++)
        if (rf[i].used && k++ == idx) {
            strlcpy(d->name, rf[i].name, sizeof d->name);
            d->size = rf[i].size;
            d->type = KT_FILE;
            return 0;
        }
    return E_NOENT;
}
static int r_unlink(struct mount *m, const char *rel) {
    (void)m;
    int i = rfind(rel);
    if (i < 0) return E_NOENT;
    kfree(rf[i].buf);
    rf[i].used = 0;
    return 0;
}
static int r_rename(struct mount *m, const char *oldrel, const char *newrel) {
    (void)m;
    if (newrel[0] != '/' || !newrel[1] || strchr(newrel + 1, '/') || strlen(newrel + 1) >= 32) return E_INVAL;
    int oi = rfind(oldrel);
    if (oi < 0) return E_NOENT;
    if (!strcmp(oldrel, newrel)) return 0;
    int ni = rfind(newrel);
    if (ni >= 0) {
        kfree(rf[ni].buf);
        rf[ni].used = 0;
    }
    strlcpy(rf[oi].name, newrel + 1, 32);
    return 0;
}
const struct fsops ram_ops = {.lookup = r_lookup, .read = r_read, .write = r_write, .readdir = r_readdir, .create = r_create, .truncate = r_trunc, .unlink = r_unlink, .rename = r_rename};
