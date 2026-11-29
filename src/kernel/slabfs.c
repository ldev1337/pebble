#include "kernel.h"
#include <slab.h>
/* SlabFS driver. Name table cached in RAM; lookups are a hash + probe; file reads are one extent read.
 * Writes are log-structured: a saved file is appended as a fresh contiguous extent at free_lba, then the
 * superblock (free_lba) and the 64-byte name-table entry are flushed (in that order => crash-safe-ish). */
static struct slab_super sb; static u8 sbsec[512];
static struct slab_ent *tab; static u32 mask;

int slabfs_mount(void){
    if (ata_read(SLAB_SB_LBA, 1, sbsec)) return E_IO;
    memcpy(&sb, sbsec, sizeof sb);
    if (sb.magic != SLAB_MAGIC) return E_INVAL;
    size_t bytes = (size_t)sb.table_slots * SLAB_ENT_SIZE;
    tab = kmalloc(bytes); if (!tab) return E_NOMEM;
    if (ata_read(sb.table_lba, (u32)(bytes / 512), tab)) return E_IO;
    mask = sb.table_slots - 1;
    if (!sb.free_lba) sb.free_lba = sb.data_lba;
    return 0;
}
void slab_space(u32 *fr, u32 *tot){ *tot = sb.total_sectors; *fr = sb.total_sectors > sb.free_lba ? sb.total_sectors - sb.free_lba : 0; }
void slabfs_info(void){
    u32 files = 0, dirs = 0; u64 bytes = 0;
    for (u32 i = 0; tab && i < sb.table_slots; i++) if (tab[i].used == 1) {
        if (tab[i].type == SLAB_T_DIR) dirs++; else { files++; bytes += tab[i].size; }
    }
    u32 fr, tot; slab_space(&fr, &tot);
    kprintf("SlabFS v%u  label=%.16s\n", sb.version, sb.label);
    kprintf("  kernel  lba %u (%u sectors)\n", sb.kernel_lba, sb.kernel_sectors);
    kprintf("  names   lba %u (%u slots, %u dirs, %u files, load %u%%)\n", sb.table_lba, sb.table_slots, dirs, files, (dirs + files) * 100 / sb.table_slots);
    kprintf("  data    lba %u  %lu live bytes | log head %u | free %u KiB of %u KiB\n", sb.data_lba, (unsigned long)bytes, sb.free_lba, fr / 2, tot / 2);
}
static struct slab_ent *find(const char *p){
    if (!tab) return 0;
    u32 h = slab_hash(p), i = h & mask;
    for (u32 n = 0; n < sb.table_slots; n++, i = (i + 1) & mask) {
        struct slab_ent *e = &tab[i];
        if (!e->used) return 0;
        if (e->used == 1 && e->hash == h && !strcmp(e->path, p)) return e;
    }
    return 0;
}
static const char *base_of(const char *p){ const char *r = p; for (; *p; p++) if (*p == '/') r = p + 1; return r; }
static int s_lookup(struct mount *m, const char *rel, struct vnode *o){
    if (rel[0] == '/' && !rel[1]) { *o = (struct vnode){ m, 0, 0, -1, KT_DIR }; return 0; }
    struct slab_ent *e = find(rel);
    if (!e) return E_NOENT;
    *o = (struct vnode){ m, e->size, e->lba, (int)(e - tab), e->type == SLAB_T_DIR ? KT_DIR : KT_FILE };
    return 0;
}
static long s_read(struct vnode *v, u32 off, void *buf, size_t n){
    static u8 bounce[512];
    if (off >= v->size) return 0;
    if (n > v->size - off) n = v->size - off;
    u8 *d = buf; size_t done = 0; u32 lba = v->lba + off / 512, so = off % 512;
    if (so) {
        if (ata_read(lba, 1, bounce)) return E_IO;
        size_t c = 512 - so; if (c > n) c = n;
        memcpy(d, bounce + so, c); d += c; done += c; n -= c; lba++;
    }
    while (n >= 512) {
        size_t s = n / 512; if (s > 128) s = 128;
        if (ata_read(lba, (u32)s, d)) return E_IO;
        d += s * 512; done += s * 512; n -= s * 512; lba += (u32)s;
    }
    if (n) { if (ata_read(lba, 1, bounce)) return E_IO; memcpy(d, bounce, n); done += n; }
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
    int k = 0;
    for (u32 i = 0; i < sb.table_slots; i++) {
        const struct slab_ent *e = &tab[i];
        if (e->used != 1 || !is_child(e->path, rel)) continue;
        if (k++ != idx) continue;
        strlcpy(d->name, base_of(e->path), sizeof d->name);
        d->size = e->size; d->type = e->type == SLAB_T_DIR ? KT_DIR : KT_FILE;
        return 0;
    }
    return E_NOENT;
}

/* ---- writing ---- */
static int flush_slot(struct slab_ent *e){
    u32 sec = (u32)(((u8 *)e - (u8 *)tab) / 512);
    return ata_write(sb.table_lba + sec, 1, (u8 *)tab + sec * 512) ? E_IO : 0;
}
static int parent_ok(const char *rel){
    char par[SLAB_PATH_MAX]; strlcpy(par, rel, sizeof par);
    char *s = par + strlen(par); while (s > par && *s != '/') s--;
    if (s == par) return 0;                                  /* parent is the root */
    *s = 0;
    struct slab_ent *e = find(par); return (e && e->type == SLAB_T_DIR) ? 0 : E_NOENT;
}
static struct slab_ent *new_slot(const char *rel, u32 *used_count){
    u32 h = slab_hash(rel), i = h & mask, live = 0;
    for (u32 k = 0; k < sb.table_slots; k++) if (tab[k].used == 1) live++;
    *used_count = live;
    if (live * 4 >= sb.table_slots * 3) return 0;            /* keep probing short */
    for (u32 n = 0; n < sb.table_slots; n++, i = (i + 1) & mask) if (tab[i].used != 1) return &tab[i];
    return 0;
}
static int s_commit(struct mount *m, const char *rel, const void *buf, u32 n){
    (void)m;
    if (strlen(rel) >= SLAB_PATH_MAX) return E_INVAL;
    int r = parent_ok(rel); if (r) return r;
    struct slab_ent *e = find(rel);
    if (e && e->type == SLAB_T_DIR) return E_ISDIR;
    u32 cnt, sectors = (n + 511) / 512, lba = 0;
    if (!e) { e = new_slot(rel, &cnt); if (!e) return E_NOSPC; }
    if (n) {
        lba = (sb.free_lba + 7) & ~7u;
        if ((u64)lba + sectors > sb.total_sectors) return E_NOSPC;
        u32 full = n / 512;
        if (full && ata_write(lba, full, buf)) return E_IO;
        if (n % 512) { u8 t[512]; memset(t, 0, 512); memcpy(t, (const u8 *)buf + full * 512, n % 512); if (ata_write(lba + full, 1, t)) return E_IO; }
        sb.free_lba = lba + sectors;
        memcpy(sbsec, &sb, sizeof sb);
        if (ata_write(SLAB_SB_LBA, 1, sbsec)) return E_IO;   /* log head first, then the name entry */
    }
    memset(e, 0, sizeof *e);
    e->hash = slab_hash(rel); e->used = 1; e->type = SLAB_T_FILE; e->plen = (u16)strlen(rel);
    e->lba = lba; e->size = n; e->sectors = sectors; strlcpy(e->path, rel, SLAB_PATH_MAX);
    return flush_slot(e);
}
static int s_mkdir(struct mount *m, const char *rel){
    (void)m;
    if (strlen(rel) >= SLAB_PATH_MAX || (rel[0] == '/' && !rel[1])) return E_INVAL;
    if (find(rel)) return E_EXIST;
    int r = parent_ok(rel); if (r) return r;
    u32 cnt; struct slab_ent *e = new_slot(rel, &cnt); if (!e) return E_NOSPC;
    memset(e, 0, sizeof *e);
    e->hash = slab_hash(rel); e->used = 1; e->type = SLAB_T_DIR; e->plen = (u16)strlen(rel); strlcpy(e->path, rel, SLAB_PATH_MAX);
    return flush_slot(e);
}
static int s_unlink(struct mount *m, const char *rel){
    (void)m;
    struct slab_ent *e = find(rel); if (!e) return E_NOENT;
    if (e->type == SLAB_T_DIR) for (u32 i = 0; i < sb.table_slots; i++) if (tab[i].used == 1 && is_child(tab[i].path, rel)) return E_NOTEMPTY;
    e->used = 2;                                             /* tombstone keeps probe chains intact */
    return flush_slot(e);
}
const struct fsops slab_ops = { .lookup = s_lookup, .read = s_read, .readdir = s_readdir,
                                .unlink = s_unlink, .mkdir = s_mkdir, .commit = s_commit };
