#include "kernel.h"
/* /dev: flat device table, vnode.idx = table index. Reads/writes go through the normal F_FILE path.
 * diskN exposes raw block devices (r/w); ttyS0 is TX-only (COM1 RX feeds input_key()). */
enum {
    D_NULL,  D_ZERO,  D_FULL,  D_CON,  D_TTY,  D_COM1,  D_KMSG,  D_RANDOM,  D_URANDOM,  D_TTY0
};
#define D_DISK0 (D_TTY0 + NT)
#define ND (D_DISK0 + block_ndevs)
static const char *const dnames[D_TTY0] = {"null", "zero", "full", "console", "tty", "ttyS0", "kmsg", "random", "urandom"};
static void dname(int idx, char *out, usize n) {
    if (idx < D_TTY0) strlcpy(out, dnames[idx], n);
    else if (idx < D_DISK0) ksnprintf(out, n, "tty%d", idx - D_TTY0 + 1);
    else ksnprintf(out, n, "disk%d", idx - D_DISK0);
}
static int dterm(int d) {
    if (d == D_TTY) return cur->proc ? cur->proc->term : 0;
    return d == D_CON ? 0 : d - D_TTY0;
}
static u32 dsize(int d) {
    if (d == D_KMSG) return klog_len;
    if (d >= D_DISK0) {
        struct block_dev *bd = &block_devs[d - D_DISK0];
        u64 bytes = bd->sectors * bd->sector_size;
        return bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (u32)bytes;
    }
    return 0;
}
static int d_lookup(struct mount *m, const char *rel, struct vnode *o) {
    if (rel[0] == '/' && !rel[1]) {
        *o = (struct vnode){m, 0, 0, 0, 0, 1, 0755, -1, KT_DIR};
        return 0;
    }
    char nm[16];
    for (int i = 0; i < ND; i++) {
        dname(i, nm, sizeof nm);
        if (!strcmp(rel + 1, nm)) {
            *o = (struct vnode){m, dsize(i), 0, 0, 0, (u32)(i + 2), 0666, i, KT_FILE};
            return 0;
        }
    }
    return E_NOENT;
}
static int d_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d) {
    (void)m;
    if (!(rel[0] == '/' && !rel[1])) return E_NOTDIR;
    if (idx < 0 || idx >= ND) return E_NOENT;
    dname(idx, d->name, sizeof d->name);
    d->size = dsize(idx);
    d->type = KT_FILE;
    return 0;
}
static int d_truncate(struct vnode *v, u64 size) {
    (void)v;
    (void)size;
    return 0;
}
static long disk_io(int dev, u64 off, void *b, usize n, int wr) {
    u8 s512[512], *p = b;
    u32 ss = block_devs[dev].sector_size;
    u8 *s = ss <= sizeof s512 ? s512 : kmalloc(ss);
    if (!s) return E_NOMEM;
    usize done = 0;
    u64 lim = block_devs[dev].sectors * ss;
    while (done < n && (u64)off + done < lim) {
        u64 pos = (u64)off + done, lba = pos / ss;
        usize so = (usize)(pos % ss), c = ss - so;
        if (c > n - done) c = n - done;
        if (c == ss) {
            if (wr ? block_write(dev, lba, 1, p + done) : block_read(dev, lba, 1, p + done)) {
                if (s != s512) kfree(s);
                return done ? (long)done : E_IO;
            }
        } else {
            if (block_read(dev, lba, 1, s)) {
                if (s != s512) kfree(s);
                return done ? (long)done : E_IO;
            }
            if (wr) {
                memcpy(s + so, p + done, c);
                if (block_write(dev, lba, 1, s)) {
                    if (s != s512) kfree(s);
                    return done ? (long)done : E_IO;
                }
            } else memcpy(p + done, s + so, c);
        }
        done += c;
    }
    if (s != s512) kfree(s);
    return (long)done;
}
static long d_read(const struct vnode *v, u64 off, void *b, usize n) {
    int d = v->idx;
    if (d == D_NULL) return 0;
    if (d == D_RANDOM || d == D_URANDOM) { /* NOT cryptographically secure */
        static u64 x;
        for (usize i = 0; i < n; i++) x ^= x ? 0 : clock_counter(), x ^= x << 13, x ^= x >> 7, x ^= x << 17, ((u8 *)b)[i] = (u8)x;
        return (long)n;
    }
    if (d == D_ZERO || d == D_FULL) {
        memset(b, 0, n);
        return (long)n;
    }
    if (d == D_KMSG) {
        if (off >= klog_len) return 0;
        if (n > klog_len - off) n = klog_len - off;
        memcpy(b, klog_buf + off, n);
        return (long)n;
    }
    if (d >= D_DISK0) return disk_io(d - D_DISK0, off, b, n, 0);
    return d == D_COM1 ? E_INVAL : term_cooked_read(dterm(d), b, n);
}
static long d_write(struct vnode *v, u64 off, const void *b, usize n) {
    int d = v->idx;
    if (d == D_NULL || d == D_ZERO || d == D_RANDOM || d == D_URANDOM) return (long)n;
    if (d == D_FULL) return E_NOSPC;
    if (d == D_COM1) {
        console_write(b, n);
        return (long)n;
    }
    if (d == D_KMSG) return E_ROFS;
    if (d >= D_DISK0) {
        long r = disk_io(d - D_DISK0, off, (void *)b, n, 1);
        return (!r && n) ? E_NOSPC : r;
    }
    term_write(dterm(d), b, n);
    return (long)n;
}
const struct fsops dev_ops = {.lookup = d_lookup, .read = d_read, .write = d_write, .readdir = d_readdir, .truncate = d_truncate};
int dev_isatty(const struct vnode *v) {
    if (!v || !v->mnt || v->mnt->ops != &dev_ops) return 0;
    int d = v->idx;
    return d == D_CON || d == D_TTY || d == D_COM1 || (d >= D_TTY0 && d < D_DISK0);
}