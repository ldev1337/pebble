#include "kernel.h"
#include <slab.h>
/* SlabFS: hash-named, one extent per file, log-structured. data -> name entry is the only commit order;
 * log head + live count are derived from the table (head()), CRC32 per file, in-place-safe compaction.
 * One 64 KiB buffer serves as block cache AND as scratch for compact/check. */
static struct slab_super sb; static u8 sbsec[512];
static struct slab_ent *tab; static u32 mask, nlive;

#define CB 16                                                /* 4 KiB blocks, direct mapped */
static struct { u32 lba, len; } cm[CB]; static u8 *cd;
static u8 *cget(u32 blk, u32 vlen){
    u32 ix = (blk >> 3) % CB; u8 *d = cd + ix * 4096, secs = (vlen + 511) / 512;
    if (cm[ix].len && cm[ix].lba == blk && cm[ix].len >= vlen) return d;
    if (block_read(blk, secs, d)) { cm[ix].len = 0; return 0; }
    cm[ix].lba = blk; cm[ix].len = secs * 512; return d;
}
static struct { char dir[SLAB_PATH_MAX]; int idx, ok; u32 slot; } rd;   /* readdir resume point */

static void head(void){                                      /* log head = end of highest live extent */
    u32 end = sb.data_lba; nlive = 0;
    for (u32 i = 0; i < sb.table_slots; i++) if (tab[i].used == 1) {
        nlive++;
        if (tab[i].type == SLAB_T_FILE && tab[i].sectors) { u32 x = (tab[i].lba + tab[i].sectors + 7) & ~7u; if (x > end) end = x; }
    }
    sb.free_lba = end;
}
int slabfs_mount(void){
    if (block_read(SLAB_SB_LBA, 1, sbsec)) return E_IO;
    memcpy(&sb, sbsec, sizeof sb);
    if (sb.magic != SLAB_MAGIC) return E_INVAL;
    size_t bytes = (size_t)sb.table_slots * SLAB_ENT_SIZE;
    tab = kmalloc(bytes); cd = kmalloc(CB * 4096); if (!tab || !cd) return E_NOMEM;
    if (block_read(sb.table_lba, (u32)(bytes / 512), tab)) return E_IO;
    mask = sb.table_slots - 1; head();
    return 0;
}
void slab_space(u32 *fr, u32 *tot){ *tot = sb.total_sectors; *fr = sb.total_sectors > sb.free_lba ? sb.total_sectors - sb.free_lba : 0; }
void slabfs_info(void){
    u32 files = 0, dirs = 0, fr, tot; u64 bytes = 0;
    for (u32 i = 0; i < sb.table_slots; i++) if (tab[i].used == 1) { if (tab[i].type == SLAB_T_DIR) dirs++; else { files++; bytes += tab[i].size; } }
    slab_space(&fr, &tot);
    kprintf("SlabFS v%u  label=%.16s  cache 64 KiB\n  kernel  lba %u (%u sectors)\n", sb.version, sb.label, sb.kernel_lba, sb.kernel_sectors);
    kprintf("  names   lba %u (%u slots, %u dirs, %u files, load %u%%)\n", sb.table_lba, sb.table_slots, dirs, files, nlive * 100 / sb.table_slots);
    kprintf("  data    lba %u  %lu live bytes | log head %u | free %u KiB of %u KiB\n  usage:  disk compact | disk check\n",
            sb.data_lba, (unsigned long)bytes, sb.free_lba, fr / 2, tot / 2);
}
static struct slab_ent *find(const char *p){
    u32 h = slab_hash(p), i = h & mask;
    for (u32 n = 0; n < sb.table_slots; n++, i = (i + 1) & mask) {
        struct slab_ent *e = &tab[i];
        if (!e->used) return 0;
        if (e->used == 1 && e->hash == h && !strcmp(e->path, p)) return e;
    }
    return 0;
}
static int s_lookup(struct mount *m, const char *rel, struct vnode *o){
    if (rel[0] == '/' && !rel[1]) { *o = (struct vnode){ m, 0, 0, -1, KT_DIR }; return 0; }
    struct slab_ent *e = find(rel);
    if (!e) return E_NOENT;
    *o = (struct vnode){ m, e->size, e->lba, (int)(e - tab), e->type == SLAB_T_DIR ? KT_DIR : KT_FILE };
    return 0;
}
static long s_read(const struct vnode *v, u32 off, void *buf, size_t n){
    static u8 bounce[512];
    if (off >= v->size) return 0;
    if (n > v->size - off) n = v->size - off;
    u8 *d = buf; size_t done = 0;
    if (n < 16384) {                                         /* small read: through the block cache */
        while (n) {
            u32 bo = off & 4095, base = off & ~4095u, vl = v->size - base; if (vl > 4096) vl = 4096;
            u8 *c = cget(v->lba + base / 512, vl); if (!c) return done ? (long)done : E_IO;
            size_t k = 4096 - bo; if (k > n) k = n;
            memcpy(d, c + bo, k); d += k; off += (u32)k; n -= k; done += k;
        }
        return (long)done;
    }
    u32 lba = v->lba + off / 512, so = off % 512;            /* bulk read: straight into the caller's buffer */
    if (so) {
        if (block_read(lba, 1, bounce)) return E_IO;
        size_t c = 512 - so; if (c > n) c = n;
        memcpy(d, bounce + so, c); d += c; done += c; n -= c; lba++;
    }
    while (n >= 512) {
        size_t s = n / 512; if (s > 128) s = 128;
        if (block_read(lba, (u32)s, d)) return E_IO;
        d += s * 512; done += s * 512; n -= s * 512; lba += (u32)s;
    }
    if (n) { if (block_read(lba, 1, bounce)) return E_IO; memcpy(d, bounce, n); done += n; }
    return (long)done;
}
static int is_child(const char *p, const char *dir){
    size_t dl = strlen(dir);
    if (dl == 1) return p[0] == '/' && p[1] && !strchr(p + 1, '/');
    return !strncmp(p, dir, dl) && p[dl] == '/' && p[dl + 1] && !strchr(p + dl + 1, '/');
}
static int s_readdir(struct mount *m, const char *rel, int idx, struct kdirent *d){
    (void)m;
    if (!(rel[0] == '/' && !rel[1])) {
        const struct slab_ent *e = find(rel);
        if (!e) return E_NOENT;
        if (e->type != SLAB_T_DIR) return E_NOTDIR;
    }
    u32 i = 0; int k = 0;
    if (rd.ok && idx > 0 && idx == rd.idx + 1 && !strcmp(rd.dir, rel)) { i = rd.slot + 1; k = idx; }   /* resume: ls is O(n) */
    for (; i < sb.table_slots; i++) {
        const struct slab_ent *e = &tab[i];
        if (e->used != 1 || !is_child(e->path, rel)) continue;
        if (k++ != idx) continue;
        const char *b = e->path; for (const char *p = b; *p; p++) if (*p == '/') b = p + 1;
        strlcpy(d->name, b, sizeof d->name); d->size = e->size; d->type = e->type == SLAB_T_DIR ? KT_DIR : KT_FILE;
        rd.ok = 1; rd.idx = idx; rd.slot = i; strlcpy(rd.dir, rel, sizeof rd.dir);
        return 0;
    }
    rd.ok = 0; return E_NOENT;
}

/* ---- writing ---- */
static int flush_slot(struct slab_ent *e){
    u32 sec = (u32)(((u8 *)e - (u8 *)tab) / 512);
    return block_write(sb.table_lba + sec, 1, (u8 *)tab + sec * 512) ? E_IO : 0;
}
static int parent_ok(const char *rel){
    char par[SLAB_PATH_MAX]; strlcpy(par, rel, sizeof par);
    char *s = par + strlen(par); while (s > par && *s != '/') s--;
    if (s == par) return 0;
    *s = 0;
    struct slab_ent *e = find(par); return (e && e->type == SLAB_T_DIR) ? 0 : E_NOENT;
}
static struct slab_ent *new_slot(const char *rel){
    if (nlive * 4 >= sb.table_slots * 3) return 0;           /* keep probing short */
    u32 i = slab_hash(rel) & mask;
    for (u32 n = 0; n < sb.table_slots; n++, i = (i + 1) & mask) if (tab[i].used != 1) return &tab[i];
    return 0;
}

/* Slide live files toward the data start, lowest extent first. A file moves only into free space that does
 * NOT overlap its old extent, so a crash at any point leaves the old (valid) entry intact. No sort, no alloc. */
long slabfs_compact(void){
    if (fo_slab_busy()) return E_BUSY;                       /* open vnodes hold raw lbas */
    u32 before = sb.free_lba; int rc = 0, moved;
    do {
        u32 cur = sb.data_lba; moved = 0;
        for (;;) {
            struct slab_ent *e = 0;
            for (u32 i = 0; i < sb.table_slots; i++) {
                struct slab_ent *x = &tab[i];
                if (x->used == 1 && x->type == SLAB_T_FILE && x->sectors && x->lba >= cur && (!e || x->lba < e->lba)) e = x;
            }
            if (!e) break;
            u32 src = e->lba;
            if (cur < src && cur + e->sectors <= src) {
                for (u32 s = 0; s < e->sectors && !rc; s += 128) {
                    u32 c = e->sectors - s; if (c > 128) c = 128;
                    if (block_read(src + s, c, cd) || block_write(cur + s, c, cd)) rc = E_IO;
                }
                if (rc) break;
                e->lba = cur;
                if (flush_slot(e)) { e->lba = src; rc = E_IO; break; }
                moved = 1;
            }
            cur = (e->lba + e->sectors + 7) & ~7u;
        }
    } while (moved && !rc);
    memset(cm, 0, sizeof cm); rd.ok = 0; head();
    return rc ? rc : before > sb.free_lba ? (long)(before - sb.free_lba) : 0;
}

int slabfs_check(void){
    int files = 0, bad = 0;
    for (u32 i = 0; i < sb.table_slots; i++) {
        struct slab_ent *e = &tab[i];
        if (e->used != 1 || e->type != SLAB_T_FILE) continue;
        files++;
        if (!e->reserved || !e->size) continue;
        u32 c = ~0u, left = e->size, lba = e->lba; int ok = 1;
        while (left && ok) {
            u32 s = (left + 511) / 512; if (s > 128) s = 128;
            if (block_read(lba, s, cd)) { ok = 0; break; }
            u32 b = s * 512; if (b > left) b = left;
            c = slab_crc_upd(c, cd, b); left -= b; lba += s;
        }
        c = ~c; if (!c) c = 1;
        if (!ok || c != e->reserved) { bad++; kprintf("  BAD  %s\n", e->path); }
    }
    memset(cm, 0, sizeof cm);                                /* cd was scratch */
    kprintf("check: %d files, %d bad\n", files, bad);
    return bad;
}

static int s_commit(struct mount *m, const char *rel, const void *buf, u32 n){
    (void)m;
    if (strlen(rel) >= SLAB_PATH_MAX) return E_INVAL;
    int r = parent_ok(rel); if (r) return r;
    struct slab_ent *e = find(rel);
    if (e && e->type == SLAB_T_DIR) return E_ISDIR;
    u32 sectors = (n + 511) / 512, lba = 0;
    if (!e && !(e = new_slot(rel))) return E_NOSPC;
    if (n) {
        lba = (sb.free_lba + 7) & ~7u;
        if ((u64)lba + sectors > sb.total_sectors) {         /* log full: reclaim dead extents once */
            if (slabfs_compact() >= 0) lba = (sb.free_lba + 7) & ~7u;
            if ((u64)lba + sectors > sb.total_sectors) return E_NOSPC;
        }
        memset(cm, 0, sizeof cm);
        u32 full = n / 512;
        if (full && block_write(lba, full, buf)) return E_IO;
        if (n % 512) { u8 t[512]; memset(t, 0, 512); memcpy(t, (const u8 *)buf + full * 512, n % 512); if (block_write(lba + full, 1, t)) return E_IO; }
        sb.free_lba = lba + sectors;                         /* RAM only: derived again at mount */
    }
    int existed = e->used == 1;
    memset(e, 0, sizeof *e);
    e->hash = slab_hash(rel); e->used = 1; e->type = SLAB_T_FILE; e->plen = (u16)strlen(rel);
    e->lba = lba; e->size = n; e->sectors = sectors; e->reserved = n ? slab_crc32(buf, n) : 0;
    strlcpy(e->path, rel, SLAB_PATH_MAX);
    if (!existed) nlive++;
    rd.ok = 0;
    return flush_slot(e);                                    /* the single commit point */
}
static int s_mkdir(struct mount *m, const char *rel){
    (void)m;
    if (strlen(rel) >= SLAB_PATH_MAX || (rel[0] == '/' && !rel[1])) return E_INVAL;
    if (find(rel)) return E_EXIST;
    int r = parent_ok(rel); if (r) return r;
    struct slab_ent *e = new_slot(rel); if (!e) return E_NOSPC;
    memset(e, 0, sizeof *e);
    e->hash = slab_hash(rel); e->used = 1; e->type = SLAB_T_DIR; e->plen = (u16)strlen(rel); strlcpy(e->path, rel, SLAB_PATH_MAX);
    nlive++; rd.ok = 0;
    return flush_slot(e);
}
static int s_unlink(struct mount *m, const char *rel){
    (void)m;
    struct slab_ent *e = find(rel); if (!e) return E_NOENT;
    if (e->type == SLAB_T_DIR) for (u32 i = 0; i < sb.table_slots; i++) if (tab[i].used == 1 && is_child(tab[i].path, rel)) return E_NOTEMPTY;
    e->used = 2; rd.ok = 0;                                  /* tombstone keeps probe chains intact */
    head();                                                  /* freed tail space and live count are exact immediately */
    return flush_slot(e);
}
const struct fsops slab_ops = { .lookup = s_lookup, .read = s_read, .readdir = s_readdir,
                                .unlink = s_unlink, .mkdir = s_mkdir, .commit = s_commit };