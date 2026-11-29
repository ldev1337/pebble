#include "kernel.h"
#include <slab.h>
/* SlabFS driver: read-only, name table cached in RAM, hash lookup, extent reads. */
static struct slab_super sb;
static struct slab_ent *tab;
static u32 mask;

int slabfs_mount(struct mount *m){
    (void)m;
    static u8 sec[512];
    if (ata_read(SLAB_SB_LBA, 1, sec)) return E_IO;
    memcpy(&sb, sec, sizeof sb);
    if (sb.magic != SLAB_MAGIC) return E_INVAL;
    size_t bytes = (size_t)sb.table_slots * SLAB_ENT_SIZE;
    tab = kmalloc(bytes);
    if (!tab) return E_NOMEM;
    if (ata_read(sb.table_lba, (u32)(bytes / 512), tab)) return E_IO;
    mask = sb.table_slots - 1;
    return 0;
}
void slabfs_info(void){
    u32 files = 0, dirs = 0; u64 bytes = 0;
    for (u32 i = 0; tab && i < sb.table_slots; i++) if (tab[i].used) {
        if (tab[i].type == SLAB_T_DIR) dirs++; else { files++; bytes += tab[i].size; }
    }
    kprintf("SlabFS v%u  label=%.16s\n", sb.version, sb.label);
    kprintf("  kernel  lba %u (%u sectors)\n", sb.kernel_lba, sb.kernel_sectors);
    kprintf("  names   lba %u (%u slots, %u dirs, %u files, load %u%%)\n",
            sb.table_lba, sb.table_slots, dirs, files, (dirs + files) * 100 / sb.table_slots);
    kprintf("  data    lba %u  (%lu bytes in extents, 4K aligned)\n", sb.data_lba, (unsigned long)bytes);
}
static const char *strrchr_(const char *p){ const char *r = p; for (; *p; p++) if (*p == '/') r = p + 1; return r; }
static const struct slab_ent *find(const char *p){
    if (!tab) return 0;
    u32 h = slab_hash(p), i = h & mask;
    for (u32 n = 0; n < sb.table_slots; n++, i = (i + 1) & mask) {
        const struct slab_ent *e = &tab[i];
        if (!e->used) return 0;
        if (e->hash == h && !strcmp(e->path, p)) return e;
    }
    return 0;
}
static int s_lookup(struct mount *m, const char *rel, struct vnode *o){
    if (rel[0] == '/' && !rel[1]) { *o = (struct vnode){ m, 0, 0, -1, KT_DIR }; return 0; }
    const struct slab_ent *e = find(rel);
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
    while (n >= 512) {                         /* bulk: straight into caller memory */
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
        if (!e->used || !is_child(e->path, rel)) continue;
        if (k++ != idx) continue;
        const char *nm = strrchr_(e->path);
        strlcpy(d->name, nm, sizeof d->name);
        d->size = e->size; d->type = e->type == SLAB_T_DIR ? KT_DIR : KT_FILE;
        return 0;
    }
    return E_NOENT;                            /* end of directory */
}
const struct fsops slab_ops = { .lookup = s_lookup, .read = s_read, .readdir = s_readdir };
