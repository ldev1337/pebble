#include "kernel.h"
/* /dev: flat device table, vnode.idx = table index. Reads/writes go through the normal F_FILE path.
 * disk0 is read-only (SlabFS owns the disk); ttyS0 is TX-only (COM1 RX feeds input_key()). */
enum { D_NULL, D_ZERO, D_FULL, D_CON, D_TTY, D_COM1, D_DISK, D_KMSG, D_TTY0 };
#define ND (D_TTY0 + NT)
static const char *const dnames[D_TTY0] = { "null", "zero", "full", "console", "tty", "ttyS0", "disk0", "kmsg" };
static void dname(int idx, char *out, usize n){
    if (idx < D_TTY0) strlcpy(out, dnames[idx], n); else ksnprintf(out, n, "tty%d", idx - D_TTY0 + 1);}
static int dterm(int d){
    if (d == D_TTY) return cur->proc ? cur->proc->term : 0; return d == D_CON ? 0 : d - D_TTY0;}
static u32 dsize(int d){
    if (d == D_KMSG) return klog_len;
    return d == D_DISK ? (block_sectors > 0x7FFFFF ? 0xFFFFFE00u : block_sectors << 9) : 0;
}
static int d_lookup(struct mount *m, const char *rel, struct vnode *o){
    if (rel[0] == '/' && !rel[1]) { *o = (struct vnode){ m, 0, 0, -1, KT_DIR }; return 0; }
    char nm[16];
    for (int i = 0; i < ND; i++) {
        dname(i, nm, sizeof nm);
        if (!strcmp(rel + 1, nm)) { *o = (struct vnode){ m, dsize(i), 0, i, KT_FILE }; return 0; }
    }
    return E_NOENT;
}
static int d_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d){
    (void)m; if (!(rel[0] == '/' && !rel[1])) return E_NOTDIR;
    if (idx < 0 || idx >= ND) return E_NOENT;
    dname(idx, d->name, sizeof d->name); d->size = dsize(idx); d->type = KT_FILE; return 0;
}
static int d_truncate(struct vnode *v){ (void)v; return 0; }
static long d_read(const struct vnode *v, u32 off, void *b, usize n){
    int d = v->idx;
    if (d == D_NULL) return 0;
    if (d == D_ZERO || d == D_FULL) { memset(b, 0, n); return (long)n; }
    if (d == D_KMSG) { if (off >= klog_len) return 0; if (n > klog_len - off) n = klog_len - off; memcpy(b, klog_buf + off, n); return (long)n; }
    if (d == D_DISK) {
        u8 s[512]; u8 *o = b; usize done = 0;
        while (done < n && (u64)off + done < (u64)block_sectors * 512) {
            u64 p = (u64)off + done; usize c = 512 - (usize)(p & 511);
            if (block_read((u32)(p >> 9), 1, s)) return done ? (long)done : E_IO;
            if (c > n - done) c = n - done;
            memcpy(o + done, s + (p & 511), c); done += c;
        }
        return (long)done;
    }
    return d == D_COM1 ? E_INVAL : term_cooked_read(dterm(d), b, n);
}
static long d_write(struct vnode *v, u32 off, const void *b, usize n){
    int d = v->idx; (void)off;
    if (d == D_NULL || d == D_ZERO) return (long)n;
    if (d == D_FULL) return E_NOSPC;
    if (d == D_COM1) { console_write(b, n); return (long)n; }
    if (d == D_DISK || d == D_KMSG) return E_ROFS;
    term_write(dterm(d), b, n); return (long)n;
}
const struct fsops dev_ops = { .lookup = d_lookup, .read = d_read, .write = d_write, .readdir = d_readdir, .truncate = d_truncate };