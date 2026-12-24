#include "kernel.h"
#include <pebble/slab.h>
/* SlabFS v3: one contiguous extent per file (1 DMA run per read, no file fragmentation). Files grow in
 * place if the next slabs are free, else relocate with geometric over-allocation; the tail is trimmed
 * on close. Free space is a RAM bitmap (1 bit / 4 KiB slab); when no run fits, compact() slides every
 * extent and the name table down. Kernel calls run with IRQs off, so moving data is atomic w.r.t. fds
 * (vnodes hold only the table slot). */
#define CB 16
#define CHUNK 64
struct slabfs {
    struct slab_super sb;
    struct slab_ent *tab;
    u32 *bk, *nx, *bm; /* hash buckets / chain (slot+1), slab bitmap */
    u32 mask, nslab, hint;
    int dev;
    struct { u32 lba, len; } cm[CB];
    u8 *cd;
    struct {
        char dir[SLAB_PATH_MAX];
        int idx, ok;
        u32 slot;
    } rd;
};
static struct slabfs *rootfs;
static struct slabfs *fs_of(struct mount *m) { return m ? (struct slabfs *)m->data : 0; }

/* ---- free-space bitmap ---- */
static void bm_set(struct slabfs *fs, u32 s, u32 n, int v) {
    for (; n--; s++) {
        if (v) fs->bm[s >> 5] |= 1u << (s & 31);
        else fs->bm[s >> 5] &= ~(1u << (s & 31));
    }
}
static int bm_free(struct slabfs *fs, u64 s, u64 n) {
    if (s + n > fs->nslab) return 0;
    for (; n--; s++)
        if (fs->bm[s >> 5] >> (s & 31) & 1) return 0;
    return 1;
}
static long bm_find(struct slabfs *fs, u32 n) { /* first fit */
    u32 run = 0, st = 0;
    for (u32 i = 0; i < fs->nslab; i++) {
        if (!(i & 31) && fs->bm[i >> 5] == ~0u) {
            i += 31;
            run = 0;
            continue;
        }
        if (fs->bm[i >> 5] >> (i & 31) & 1) run = 0;
        else {
            if (!run) st = i;
            if (++run == n) return st;
        }
    }
    return -1;
}
static int bm_use(struct slabfs *fs, u32 lba, u32 secs) {
    if (!bm_free(fs, lba >> 3, secs >> 3)) return E_INVAL; /* out of range or overlap */
    bm_set(fs, lba >> 3, secs >> 3, 1);
    return 0;
}
static int bm_rebuild(struct slabfs *fs) {
    memset(fs->bm, 0, (usize)((fs->nslab + 31) / 32) * 4);
    int r = bm_use(fs, 0, SLAB_TABLE_LBA);
    if (!r) r = bm_use(fs, fs->sb.table_lba, fs->sb.table_slots / 2);
    for (u32 i = 0; !r && i < fs->sb.table_slots; i++)
        if (fs->tab[i].used == 1 && fs->tab[i].sectors) r = bm_use(fs, fs->tab[i].lba, fs->tab[i].sectors);
    return r;
}

/* ---- name index: chained buckets over the dense table ---- */
static void idx_add(struct slabfs *fs, u32 i) {
    u32 h = fs->tab[i].hash & fs->mask;
    fs->nx[i] = fs->bk[h];
    fs->bk[h] = i + 1;
}
static void idx_del(struct slabfs *fs, u32 i) {
    u32 *p = &fs->bk[fs->tab[i].hash & fs->mask];
    while (*p != i + 1) p = &fs->nx[*p - 1];
    *p = fs->nx[i];
}
static struct slab_ent *find(struct slabfs *fs, const char *p) {
    u32 h = slab_hash(p);
    for (u32 s = fs->bk[h & fs->mask]; s; s = fs->nx[s - 1])
        if (fs->tab[s - 1].hash == h && !strcmp(fs->tab[s - 1].path, p)) return &fs->tab[s - 1];
    return 0;
}

/* ---- metadata I/O ---- */
static int flush(struct slabfs *fs, struct slab_ent *e) { /* write the sector holding e */
    u32 sec = (u32)(e - fs->tab) >> 1;
    return block_write(fs->dev, fs->sb.table_lba + sec, 1, fs->tab + (sec << 1)) ? E_IO : 0;
}
static int wsb(struct slabfs *fs) {
    u8 sec[512];
    memset(sec, 0, sizeof sec);
    memcpy(sec, &fs->sb, sizeof fs->sb);
    return block_write(fs->dev, SLAB_SB_LBA, 1, sec) ? E_IO : 0;
}
static int copy(struct slabfs *fs, u32 src, u32 dst, u32 n) { /* ascending: dst <= src overlap is safe */
    u8 *b = kmalloc(CHUNK * 512);
    int r = 0;
    if (!b) return E_NOMEM;
    for (u32 i = 0; i < n && !r; i += CHUNK) {
        u32 c = n - i < CHUNK ? n - i : CHUNK;
        r = block_read(fs->dev, src + i, c, b);
        if (!r) r = block_write(fs->dev, dst + i, c, b);
    }
    kfree(b);
    memset(fs->cm, 0, sizeof fs->cm);
    return r ? E_IO : 0;
}

/* ---- compaction: slide every extent and the table (item == table_slots) to the front ---- */
static u32 xl(struct slabfs *fs, u32 i) { return i == fs->sb.table_slots ? fs->sb.table_lba : fs->tab[i].lba; }
static u32 xs(struct slabfs *fs, u32 i) { return i == fs->sb.table_slots ? fs->sb.table_slots / 2 : fs->tab[i].sectors; }
static long compact(struct slabfs *fs) {
    u32 n = 0, cur = SLAB_TABLE_LBA, *o;
    int r = 0;
    o = kmalloc(((usize)fs->sb.table_slots + 1) * 4);
    if (!o) return E_NOMEM;
    for (u32 i = 0; i < fs->sb.table_slots; i++)
        if (fs->tab[i].used == 1 && fs->tab[i].sectors) o[n++] = i;
    o[n++] = fs->sb.table_slots;
    for (u32 g = n / 2; g; g /= 2)
        for (u32 i = g; i < n; i++) {
            u32 t = o[i], j = i;
            for (; j >= g && xl(fs, o[j - g]) > xl(fs, t); j -= g) o[j] = o[j - g];
            o[j] = t;
        }
    for (u32 k = 0; k < n && !r; k++) {
        u32 i = o[k], src = xl(fs, i), sz = xs(fs, i);
        if (src != cur) {
            if (i == fs->sb.table_slots) { /* RAM copy is authoritative: rewrite it at the new spot */
                fs->sb.table_lba = cur;
                r = block_write(fs->dev, cur, sz, fs->tab) ? E_IO : wsb(fs);
                if (r) fs->sb.table_lba = src;
            } else if (!(r = copy(fs, src, cur, sz))) {
                fs->tab[i].lba = cur;
                r = flush(fs, &fs->tab[i]);
            }
        }
        cur += sz;
    }
    kfree(o);
    int b = bm_rebuild(fs);
    return r ? r : b;
}
long slabfs_compact(struct mount *m) { return fs_of(m) ? compact(fs_of(m)) : E_IO; }

/* ---- file growth ---- */
static int relocate(struct slabfs *fs, struct slab_ent *e, u32 s, u32 k) {
    u32 old = e->lba, cs = e->sectors >> 3;
    bm_set(fs, s, k, 1);
    if (e->size && copy(fs, old, s * 8, (u32)((e->size + 511) / 512))) {
        bm_set(fs, s, k, 0);
        return E_IO;
    }
    if (cs) bm_set(fs, old >> 3, cs, 0);
    e->lba = s * 8;
    e->sectors = k * 8;
    return cs ? flush(fs, e) : 0; /* old data must not be reused before the entry points at the copy */
}
static int grow(struct slabfs *fs, struct slab_ent *e, u64 end) {
    u64 ns = (end + 4095) >> 12;
    u32 cs = e->sectors >> 3, want, k;
    if (ns <= cs) return 0;
    if (ns > fs->nslab) return E_NOSPC;
    want = cs * 2 > cs + 4096 ? cs + 4096 : cs * 2;
    if (want < 16) want = 16;
    if (want < ns) want = (u32)ns;
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {
            long c = compact(fs);
            if (c) return (int)c;
        }
        k = want;
        for (;;) {
            if (cs && bm_free(fs, e->lba / 8 + cs, k - cs)) {
                bm_set(fs, e->lba / 8 + cs, k - cs, 1);
                e->sectors = k * 8;
                return 0;
            }
            long s = bm_find(fs, k);
            if (s >= 0) return relocate(fs, e, (u32)s, k);
            if (k == ns) break;
            k = (u32)ns;
        }
    }
    return E_NOSPC;
}

/* ---- name table: dense array, doubles on demand ---- */
static int grow_tab(struct slabfs *fs) {
    u32 on = fs->sb.table_slots, ns = on * 2, nts = ns / 2, olba, *nnx, *nbk;
    struct slab_ent *nt;
    long s;
    if (ns > (1u << 24)) return E_NOSPC;
    s = bm_find(fs, nts >> 3);
    if (s < 0) {
        if (compact(fs)) return E_IO;
        s = bm_find(fs, nts >> 3);
    }
    if (s < 0) return E_NOSPC;
    olba = fs->sb.table_lba; /* compaction may have moved it */
    if (!(nt = krealloc(fs->tab, (usize)ns * SLAB_ENT_SIZE))) return E_NOMEM;
    fs->tab = nt;
    if (!(nnx = krealloc(fs->nx, (usize)ns * 4))) return E_NOMEM;
    fs->nx = nnx;
    if (!(nbk = kcalloc(ns, 4))) return E_NOMEM;
    memset(nt + on, 0, (usize)on * SLAB_ENT_SIZE);
    bm_set(fs, (u32)s, nts >> 3, 1);
    fs->sb.table_lba = (u32)s * 8;
    fs->sb.table_slots = ns;
    if (block_write(fs->dev, (u32)s * 8, nts, nt) || wsb(fs)) {
        fs->sb.table_lba = olba;
        fs->sb.table_slots = on;
        bm_set(fs, (u32)s, nts >> 3, 0);
        kfree(nbk);
        return E_IO;
    }
    bm_set(fs, olba >> 3, (on / 2) >> 3, 0);
    kfree(fs->bk);
    fs->bk = nbk;
    fs->mask = ns - 1;
    for (u32 i = 0; i < on; i++)
        if (fs->tab[i].used == 1) idx_add(fs, i);
    return 0;
}
static long new_slot(struct slabfs *fs) {
    for (;;) {
        for (u32 i = fs->hint; i < fs->sb.table_slots; i++)
            if (!fs->tab[i].used) return fs->hint = i + 1, (long)i;
        int r = grow_tab(fs);
        if (r) return r;
    }
}
static int parent_ok(struct slabfs *fs, const char *rel) {
    char par[SLAB_PATH_MAX];
    strlcpy(par, rel, sizeof par);
    char *s = par + strlen(par);
    while (s > par && *s != '/') s--;
    if (s == par) return 0;
    *s = 0;
    struct slab_ent *e = find(fs, par);
    return e && e->type == SLAB_T_DIR ? 0 : E_NOENT;
}
static long add(struct slabfs *fs, const char *rel, int type) { /* slot index or -errno */
    if (strlen(rel) >= SLAB_PATH_MAX) return E_NAMETOOLONG;
    int r = parent_ok(fs, rel);
    if (r) return r;
    long i = new_slot(fs);
    if (i < 0) return i;
    u64 now = unix_time();
    u32 ino = fs->sb.next_ino < 2 ? 2 : fs->sb.next_ino;
    fs->sb.next_ino = ino + 1;
    struct slab_ent *e = &fs->tab[i];
    memset(e, 0, sizeof *e);
    e->hash = slab_hash(rel);
    e->used = 1;
    e->type = (u8)type;
    e->plen = (u16)strlen(rel);
    e->ino = ino;
    e->mode = type == SLAB_T_DIR ? 0755 : type == SLAB_T_LINK ? 0777 : 0644;
    e->mtime = e->ctime = now;
    strlcpy(e->path, rel, SLAB_PATH_MAX);
    idx_add(fs, (u32)i);
    fs->rd.ok = 0;
    r = flush(fs, e);
    if (!r) r = wsb(fs);
    return r ? r : i;
}

/* ---- mount ---- */
static int super_valid(int d, const struct slab_super *s) {
    u32 n = s->table_slots;
    if ((unsigned)d >= (unsigned)block_ndevs || block_devs[d].sector_size != 512) return E_INVAL;
    if (s->magic != SLAB_MAGIC || s->version != SLAB_VERSION || !s->total_sectors || s->total_sectors > block_devs[d].sectors) return E_INVAL;
    if (n < 64 || n > (1u << 24) || (n & (n - 1))) return E_INVAL;
    if (s->table_lba < SLAB_TABLE_LBA || (s->table_lba & 7) || (u64)s->table_lba + n / 2 > s->total_sectors) return E_INVAL;
    return 0;
}
static int ent_valid(struct slabfs *fs, const struct slab_ent *e) {
    if (!e->used) return 0;
    if (e->used != 1 || !e->plen || e->plen >= SLAB_PATH_MAX || e->path[0] != '/' || e->path[e->plen] || strlen(e->path) != e->plen || e->hash != slab_hash(e->path)) return E_INVAL;
    if (e->type == SLAB_T_DIR) return e->size || e->lba || e->sectors ? E_INVAL : 0;
    if ((e->type != SLAB_T_FILE && e->type != SLAB_T_LINK) || (e->sectors & 7) || (e->lba & 7) || e->size > (u64)e->sectors * 512) return E_INVAL;
    return !e->sectors || (e->lba >= SLAB_TABLE_LBA && (u64)e->lba + e->sectors <= (u64)fs->nslab * 8) ? 0 : E_INVAL;
}
static void fs_free(struct slabfs *fs) {
    kfree(fs->tab);
    kfree(fs->bk);
    kfree(fs->nx);
    kfree(fs->bm);
    kfree(fs->cd);
    kfree(fs);
}
int slabfs_attach(struct mount *m, int dev) {
    int first = dev < 0 ? 0 : dev, last = dev < 0 ? block_ndevs : dev + 1, found = -1;
    struct slab_super sb;
    u8 sec[512];
    for (int d = first; d < last; d++) {
        if ((unsigned)d >= (unsigned)block_ndevs || block_devs[d].sector_size != 512) continue;
        if (block_read(d, SLAB_SB_LBA, 1, sec)) continue;
        memcpy(&sb, sec, sizeof sb);
        if (!super_valid(d, &sb)) {
            found = d;
            break;
        }
    }
    if (found < 0) return dev < 0 ? E_INVAL : E_IO;
    struct slabfs *fs = kcalloc(1, sizeof *fs);
    if (!fs) return E_NOMEM;
    u32 n = sb.table_slots;
    fs->sb = sb;
    fs->dev = found;
    fs->mask = n - 1;
    fs->nslab = sb.total_sectors >> 3;
    fs->tab = kmalloc((usize)n * SLAB_ENT_SIZE);
    fs->bk = kcalloc(n, 4);
    fs->nx = kmalloc((usize)n * 4);
    fs->bm = kcalloc((fs->nslab + 31) / 32, 4);
    fs->cd = kmalloc(CB * 4096);
    int r = fs->tab && fs->bk && fs->nx && fs->bm && fs->cd ? 0 : E_NOMEM;
    if (!r && block_read(found, sb.table_lba, n / 2, fs->tab)) r = E_IO;
    for (u32 i = 0; !r && i < n; i++) {
        r = ent_valid(fs, &fs->tab[i]);
        if (!r && fs->tab[i].used == 1) {
            if (fs->tab[i].ino >= fs->sb.next_ino) fs->sb.next_ino = fs->tab[i].ino + 1;
            idx_add(fs, i);
        }
    }
    if (!r) r = bm_rebuild(fs);
    if (r) {
        fs_free(fs);
        return r;
    }
    m->data = fs;
    m->dev = found;
    if (!strcmp(m->path, "/")) rootfs = fs;
    return 0;
}
void slabfs_detach(struct mount *m) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return;
    if (rootfs == fs) rootfs = 0;
    fs_free(fs);
    m->data = 0;
}
void slab_space(u32 *fr, u32 *tot) {
    u32 f = 0;
    if (!rootfs) {
        *fr = *tot = 0;
        return;
    }
    for (u32 i = 0; i < rootfs->nslab; i++) f += !(rootfs->bm[i >> 5] >> (i & 31) & 1);
    *tot = rootfs->sb.total_sectors;
    *fr = f * 8;
}

/* ---- VFS ops ---- */
static u8 *cget(struct slabfs *fs, u32 blk, u32 vlen) {
    u32 ix = (blk >> 3) % CB, secs = (vlen + 511) / 512;
    u8 *d = fs->cd + ix * 4096;
    if (fs->cm[ix].len && fs->cm[ix].lba == blk && fs->cm[ix].len >= vlen) return d;
    if (block_read(fs->dev, blk, secs, d)) {
        fs->cm[ix].len = 0;
        return 0;
    }
    fs->cm[ix].lba = blk;
    fs->cm[ix].len = secs * 512;
    return d;
}
static void fill_vn(struct mount *m, struct slabfs *fs, struct slab_ent *e, struct vnode *o) {
    u8 t = e->type == SLAB_T_DIR ? KT_DIR : e->type == SLAB_T_LINK ? KT_LINK : KT_FILE;
    *o = (struct vnode){m, e->size, e->mtime, e->ctime, 0, e->ino ? e->ino : (u32)(e - fs->tab) + 2, e->mode, (int)(e - fs->tab), t};
}
static int s_lookup(struct mount *m, const char *rel, struct vnode *o) {
    struct slabfs *fs = fs_of(m);
    struct slab_ent *e;
    if (!fs) return E_IO;
    if (rel[0] == '/' && !rel[1]) {
        *o = (struct vnode){m, 0, 0, 0, 0, 1, 0755, -1, KT_DIR};
        return 0;
    }
    if (!(e = find(fs, rel))) return E_NOENT;
    fill_vn(m, fs, e, o);
    return 0;
}
static long s_read(const struct vnode *v, u64 off, void *buf, usize n) {
    struct slabfs *fs = fs_of(v->mnt);
    struct slab_ent *e;
    static u8 bounce[512];
    if (!fs || v->idx < 0) return E_IO;
    e = &fs->tab[v->idx];
    if (e->used != 1) return E_IO;
    if (off >= e->size) return 0;
    if (n > e->size - off) n = (usize)(e->size - off);
    u8 *d = buf;
    usize done = 0;
    if (n < 16384) {
        while (n) {
            u32 bo = off & 4095;
            u64 base = off & ~4095ULL, vl = e->size - base;
            if (vl > 4096) vl = 4096;
            u8 *c = cget(fs, e->lba + (u32)(base >> 9), (u32)vl);
            if (!c) return done ? (long)done : E_IO;
            usize k = 4096 - bo;
            if (k > n) k = n;
            memcpy(d, c + bo, k);
            d += k;
            off += k;
            n -= k;
            done += k;
        }
        return (long)done;
    }
    u32 lba = e->lba + (u32)(off >> 9), so = off & 511;
    if (so) {
        if (block_read(fs->dev, lba, 1, bounce)) return E_IO;
        usize c = 512 - so;
        if (c > n) c = n;
        memcpy(d, bounce + so, c);
        d += c;
        done += c;
        n -= c;
        lba++;
    }
    while (n >= 512) {
        usize s = n / 512;
        if (s > 128) s = 128;
        if (block_read(fs->dev, lba, (u32)s, d)) return done ? (long)done : E_IO;
        d += s * 512;
        done += s * 512;
        n -= s * 512;
        lba += (u32)s;
    }
    if (n) {
        if (block_read(fs->dev, lba, 1, bounce)) return done ? (long)done : E_IO;
        memcpy(d, bounce, n);
        done += n;
    }
    return (long)done;
}
static int s_trunc(struct vnode *v, u64 size);
static long s_write(struct vnode *v, u64 off, const void *buf, usize n) {
    struct slabfs *fs = fs_of(v->mnt);
    struct slab_ent *e;
    static u8 bn[512];
    const u8 *s = buf;
    if (!fs || v->idx < 0) return E_IO;
    e = &fs->tab[v->idx];
    if (e->used != 1) return E_INVAL;
    if (off > e->size) { /* no holes on disk: zero-fill up to the write (linkers seek past the end) */
        int z = s_trunc(v, off);
        if (z) return z;
    }
    if (!n) return 0;
    int r = grow(fs, e, off + n);
    if (r) return r;
    memset(fs->cm, 0, sizeof fs->cm);
    u32 lba = e->lba + (u32)(off >> 9), so = off & 511;
    usize left = n;
    if (so) {
        usize c = 512 - so;
        if (c > left) c = left;
        if (block_read(fs->dev, lba, 1, bn)) return E_IO;
        memcpy(bn + so, s, c);
        if (block_write(fs->dev, lba, 1, bn)) return E_IO;
        s += c;
        left -= c;
        lba++;
    }
    while (left >= 512) {
        usize k = left / 512;
        if (k > 128) k = 128;
        if (block_write(fs->dev, lba, (u32)k, s)) return E_IO;
        s += k * 512;
        left -= k * 512;
        lba += (u32)k;
    }
    if (left) {
        if (block_read(fs->dev, lba, 1, bn)) return E_IO;
        memcpy(bn, s, left);
        if (block_write(fs->dev, lba, 1, bn)) return E_IO;
    }
    if (off + n > e->size) e->size = off + n;
    e->mtime = e->ctime = unix_time();
    v->size = e->size;
    v->mtime = e->mtime;
    v->ctime = e->ctime;
    return (long)n;
}
static int s_create(struct mount *m, const char *rel, struct vnode *o) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    long i = add(fs, rel, SLAB_T_FILE);
    if (i < 0) return (int)i;
    fill_vn(m, fs, &fs->tab[i], o);
    return 0;
}
static int s_trunc(struct vnode *v, u64 size) { /* keeps the allocation on shrink; trimmed on close/sync */
    struct slabfs *fs = fs_of(v->mnt);
    if (!fs || v->idx < 0) return E_IO;
    struct slab_ent *e = &fs->tab[v->idx];
    if (e->used != 1) return E_IO;
    if (e->type == SLAB_T_DIR) return E_ISDIR;
    if (size > e->size) {
        u8 z[512];
        memset(z, 0, sizeof z);
        u64 off = e->size;
        while (off < size) {
            usize c = size - off < sizeof z ? (usize)(size - off) : sizeof z;
            long w = s_write(v, off, z, c);
            if (w < 0) return (int)w;
            off += (u64)w;
        }
        return flush(fs, e);
    }
    e->size = size;
    e->mtime = e->ctime = unix_time();
    v->size = size;
    v->mtime = e->mtime;
    v->ctime = e->ctime;
    memset(fs->cm, 0, sizeof fs->cm);
    return flush(fs, e);
}
static int s_sync(struct vnode *v) {
    struct slabfs *fs = fs_of(v->mnt);
    struct slab_ent *e;
    if (!fs || v->idx < 0 || (e = &fs->tab[v->idx])->used != 1) return E_IO;
    u32 keep = (u32)((e->size + 4095) >> 12), cs = e->sectors >> 3;
    if (keep < cs) {
        bm_set(fs, e->lba / 8 + keep, cs - keep, 0);
        e->sectors = keep * 8;
        if (!keep) e->lba = 0;
    }
    return flush(fs, e);
}
static void s_close(struct vnode *v) { /* last close of a writer: trim over-allocation, persist size */
    if (s_sync(v)) klog("slabfs: metadata flush failed\n");
}
static int is_child(const char *p, const char *dir) {
    usize dl = strlen(dir);
    if (dl == 1) return p[0] == '/' && p[1] && !strchr(p + 1, '/');
    return !strncmp(p, dir, dl) && p[dl] == '/' && p[dl + 1] && !strchr(p + dl + 1, '/');
}
static int s_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (idx < 0) return E_INVAL;
    if (!(rel[0] == '/' && !rel[1])) {
        const struct slab_ent *e = find(fs, rel);
        if (!e) return E_NOENT;
        if (e->type != SLAB_T_DIR) return E_NOTDIR;
    }
    u32 i = 0;
    int k = 0;
    if (fs->rd.ok && idx > 0 && idx == fs->rd.idx + 1 && !strcmp(fs->rd.dir, rel)) {
        i = fs->rd.slot + 1;
        k = idx;
    }
    for (; i < fs->sb.table_slots; i++) {
        const struct slab_ent *e = &fs->tab[i];
        if (e->used != 1 || !is_child(e->path, rel)) continue;
        if (k++ != idx) continue;
        const char *b = e->path;
        for (const char *p = b; *p; p++)
            if (*p == '/') b = p + 1;
        strlcpy(d->name, b, sizeof d->name);
        d->size = e->size > 0xFFFFFFFFu ? 0xFFFFFFFFu : (u32)e->size;
        d->type = e->type == SLAB_T_DIR ? KT_DIR : e->type == SLAB_T_LINK ? KT_LINK : KT_FILE;
        fs->rd.ok = 1;
        fs->rd.idx = idx;
        fs->rd.slot = i;
        strlcpy(fs->rd.dir, rel, sizeof fs->rd.dir);
        return 0;
    }
    fs->rd.ok = 0;
    return E_NOENT;
}
static int s_mkdir(struct mount *m, const char *rel) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (rel[0] == '/' && !rel[1]) return E_INVAL;
    if (find(fs, rel)) return E_EXIST;
    long r = add(fs, rel, SLAB_T_DIR);
    return r < 0 ? (int)r : 0;
}
static int s_unlink(struct mount *m, const char *rel) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    struct slab_ent *e = find(fs, rel);
    if (!e) return E_NOENT;
    if (e->type == SLAB_T_DIR)
        for (u32 i = 0; i < fs->sb.table_slots; i++)
            if (fs->tab[i].used == 1 && is_child(fs->tab[i].path, rel)) return E_NOTEMPTY;
    u32 i = (u32)(e - fs->tab);
    idx_del(fs, i);
    if (e->sectors) bm_set(fs, e->lba >> 3, e->sectors >> 3, 0);
    memset(e, 0, sizeof *e);
    if (i < fs->hint) fs->hint = i;
    fs->rd.ok = 0;
    memset(fs->cm, 0, sizeof fs->cm);
    return flush(fs, e);
}
static int s_rename(struct mount *m, const char *oldrel, const char *newrel) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if ((oldrel[0] == '/' && !oldrel[1]) || (newrel[0] == '/' && !newrel[1])) return E_INVAL;
    if (strlen(newrel) >= SLAB_PATH_MAX) return E_NAMETOOLONG;
    struct slab_ent *oe = find(fs, oldrel);
    if (!oe) return E_NOENT;
    if (!strcmp(oldrel, newrel)) return 0;
    int r = parent_ok(fs, newrel);
    if (r) return r;
    usize ol = strlen(oldrel), nl = strlen(newrel);
    if (oe->type == SLAB_T_DIR) {
        if (!strncmp(newrel, oldrel, ol) && newrel[ol] == '/') return E_INVAL;
        for (u32 i = 0; i < fs->sb.table_slots; i++) {
            struct slab_ent *c = &fs->tab[i];
            if (c->used == 1 && !strncmp(c->path, oldrel, ol) && c->path[ol] == '/')
                if (nl + strlen(c->path + ol) >= SLAB_PATH_MAX) return E_NAMETOOLONG;
        }
    }
    struct slab_ent *ne = find(fs, newrel);
    if (ne) {
        if (oe->type == SLAB_T_DIR && ne->type != SLAB_T_DIR) return E_NOTDIR;
        if (oe->type != SLAB_T_DIR && ne->type == SLAB_T_DIR) return E_ISDIR;
        if (ne->type == SLAB_T_DIR) {
            for (u32 i = 0; i < fs->sb.table_slots; i++)
                if (fs->tab[i].used == 1 && is_child(fs->tab[i].path, newrel)) return E_NOTEMPTY;
        }
        u32 ni = (u32)(ne - fs->tab);
        idx_del(fs, ni);
        if (ne->sectors) bm_set(fs, ne->lba >> 3, ne->sectors >> 3, 0);
        memset(ne, 0, sizeof *ne);
        if (ni < fs->hint) fs->hint = ni;
        r = flush(fs, ne);
        if (r) return r;
    }
    u64 now = unix_time();
    if (oe->type == SLAB_T_DIR) {
        char np[SLAB_PATH_MAX];
        for (u32 i = 0; i < fs->sb.table_slots; i++) {
            struct slab_ent *c = &fs->tab[i];
            if (c->used != 1 || c == oe) continue;
            if (!strncmp(c->path, oldrel, ol) && c->path[ol] == '/') {
                idx_del(fs, i);
                memcpy(np, newrel, nl);
                strlcpy(np + nl, c->path + ol, SLAB_PATH_MAX - nl);
                strlcpy(c->path, np, SLAB_PATH_MAX);
                c->plen = (u16)strlen(c->path);
                c->hash = slab_hash(c->path);
                c->ctime = now;
                idx_add(fs, i);
                if ((r = flush(fs, c))) return r;
            }
        }
    }
    u32 oi = (u32)(oe - fs->tab);
    idx_del(fs, oi);
    strlcpy(oe->path, newrel, SLAB_PATH_MAX);
    oe->plen = (u16)nl;
    oe->hash = slab_hash(oe->path);
    oe->ctime = now;
    idx_add(fs, oi);
    fs->rd.ok = 0;
    memset(fs->cm, 0, sizeof fs->cm);
    return flush(fs, oe);
}
static int s_chmod(struct mount *m, const char *rel, u32 mode) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (rel[0] == '/' && !rel[1]) return 0;
    struct slab_ent *e = find(fs, rel);
    if (!e) return E_NOENT;
    e->mode = mode & 07777u;
    e->ctime = unix_time();
    return flush(fs, e);
}
static int s_symlink(struct mount *m, const char *target, const char *rel) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (!target || !*target) return E_INVAL;
    if (find(fs, rel)) return E_EXIST;
    usize len = strlen(target);
    if (len >= SLAB_PATH_MAX) return E_NAMETOOLONG;
    long i = add(fs, rel, SLAB_T_LINK);
    if (i < 0) return (int)i;
    struct vnode vn;
    fill_vn(m, fs, &fs->tab[i], &vn);
    long w = s_write(&vn, 0, target, len);
    if (w < 0) {
        s_unlink(m, rel);
        return (int)w;
    }
    return flush(fs, &fs->tab[i]);
}
static long s_readlink(struct mount *m, const char *rel, char *buf, usize n) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    struct slab_ent *e = find(fs, rel);
    if (!e) return E_NOENT;
    if (e->type != SLAB_T_LINK) return E_INVAL;
    struct vnode vn;
    fill_vn(m, fs, e, &vn);
    usize want = e->size < n ? (usize)e->size : n;
    return s_read(&vn, 0, buf, want);
}
const struct fsops slab_ops = {.lookup = s_lookup,
                               .read = s_read,
                               .write = s_write,
                               .readdir = s_readdir,
                               .create = s_create,
                               .truncate = s_trunc,
                               .unlink = s_unlink,
                               .mkdir = s_mkdir,
                               .rename = s_rename,
                               .chmod = s_chmod,
                               .symlink = s_symlink,
                               .readlink = s_readlink,
                               .sync = s_sync,
                               .close = s_close};