#include "kernel.h"
#include <pebble/slab.h>
#define CB 16
struct slabfs {
    struct slab_super sb;
    struct slab_ent *tab;
    u32 mask, nlive;
    int dev;
    struct {
        u32 lba, len;
    } cm[CB];
    u8 *cd;
    struct {
        char dir[SLAB_PATH_MAX];
        int idx, ok;
        u32 slot;
    } rd;
};
static struct slabfs *rootfs;
static struct slabfs *fs_of(struct mount *m) { return m ? (struct slabfs *)m->data : 0; }
static int super_valid(int d, const struct slab_super *s) {
    if ((unsigned)d >= (unsigned)block_ndevs || block_devs[d].sector_size != 512) return E_INVAL;
    if (s->magic != SLAB_MAGIC || s->version != 1 || !s->total_sectors || s->total_sectors > block_devs[d].sectors)
        return E_INVAL;
    if (s->table_slots < 8 || s->table_slots > 65536 || (s->table_slots & (s->table_slots - 1))) return E_INVAL;
    u64 ts = (u64)s->table_slots * SLAB_ENT_SIZE / 512, te = (u64)s->table_lba + ts;
    if (s->table_lba < SLAB_TABLE_LBA || te > s->total_sectors || s->data_lba < te || s->data_lba > s->total_sectors ||
        (s->data_lba & 7))
        return E_INVAL;
    return 0;
}
static int table_valid(struct slabfs *fs) {
    for (u32 i = 0; i < fs->sb.table_slots; i++) {
        struct slab_ent *e = &fs->tab[i];
        if (e->used > 2) return E_INVAL;
        if (e->used != 1) continue;
        if (!e->plen || e->plen >= SLAB_PATH_MAX || e->path[0] != '/' || e->path[e->plen] ||
            e->hash != slab_hash(e->path))
            return E_INVAL;
        for (u32 j = 0; j < e->plen; j++)
            if (!e->path[j]) return E_INVAL;
        if (e->type == SLAB_T_DIR) {
            if (e->size || e->lba || e->sectors) return E_INVAL;
        } else if (e->type == SLAB_T_FILE) {
            u32 need = (u32)(((u64)e->size + 511) / 512);
            if (e->sectors != need) return E_INVAL;
            if (e->sectors &&
                ((e->lba < fs->sb.data_lba) || (e->lba & 7) || (u64)e->lba + e->sectors > fs->sb.total_sectors))
                return E_INVAL;
            if (!e->sectors && e->lba && (e->lba < fs->sb.data_lba || e->lba > fs->sb.total_sectors)) return E_INVAL;
        } else return E_INVAL;
    }
    return 0;
}
static void head(struct slabfs *fs) {
    u32 end = fs->sb.data_lba;
    fs->nlive = 0;
    for (u32 i = 0; i < fs->sb.table_slots; i++)
        if (fs->tab[i].used == 1) {
            struct slab_ent *e = &fs->tab[i];
            fs->nlive++;
            if (e->type == SLAB_T_FILE && e->sectors) {
                u32 x = (e->lba + e->sectors + 7) & ~7u;
                if (x > end) end = x;
            }
        }
    fs->sb.free_lba = end;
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
    struct slabfs *fs = kmalloc(sizeof *fs);
    if (!fs) return E_NOMEM;
    memset(fs, 0, sizeof *fs);
    fs->sb = sb;
    fs->dev = found;
    usize bytes = (usize)sb.table_slots * SLAB_ENT_SIZE;
    fs->tab = kmalloc(bytes);
    fs->cd = kmalloc(CB * 4096);
    if (!fs->tab || !fs->cd) {
        kfree(fs->tab);
        kfree(fs->cd);
        kfree(fs);
        return E_NOMEM;
    }
    int r = block_read(found, sb.table_lba, (u32)(bytes / 512), fs->tab);
    if (!r) r = table_valid(fs);
    if (r) {
        kfree(fs->tab);
        kfree(fs->cd);
        kfree(fs);
        return r;
    }
    fs->mask = sb.table_slots - 1;
    head(fs);
    m->data = fs;
    m->dev = found;
    if (!strcmp(m->path, "/")) rootfs = fs;
    return 0;
}
void slabfs_detach(struct mount *m) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return;
    if (rootfs == fs) rootfs = 0;
    kfree(fs->tab);
    kfree(fs->cd);
    kfree(fs);
    m->data = 0;
}
void slab_space(u32 *fr, u32 *tot) {
    if (!rootfs) {
        *fr = *tot = 0;
        return;
    }
    *tot = rootfs->sb.total_sectors;
    *fr = *tot > rootfs->sb.free_lba ? *tot - rootfs->sb.free_lba : 0;
}
static u8 *cget(struct slabfs *fs, u32 blk, u32 vlen) {
    u32 ix = (blk >> 3) % CB;
    u8 *d = fs->cd + ix * 4096;
    u32 secs = (vlen + 511) / 512;
    if (fs->cm[ix].len && fs->cm[ix].lba == blk && fs->cm[ix].len >= vlen) return d;
    if (block_read(fs->dev, blk, secs, d)) {
        fs->cm[ix].len = 0;
        return 0;
    }
    fs->cm[ix].lba = blk;
    fs->cm[ix].len = secs * 512;
    return d;
}
static struct slab_ent *find(struct slabfs *fs, const char *p) {
    u32 h = slab_hash(p), i = h & fs->mask;
    for (u32 n = 0; n < fs->sb.table_slots; n++, i = (i + 1) & fs->mask) {
        struct slab_ent *e = &fs->tab[i];
        if (!e->used) return 0;
        if (e->used == 1 && e->hash == h && !strcmp(e->path, p)) return e;
    }
    return 0;
}
static int s_lookup(struct mount *m, const char *rel, struct vnode *o) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (rel[0] == '/' && !rel[1]) {
        *o = (struct vnode){m, 0, 0, -1, KT_DIR};
        return 0;
    }
    struct slab_ent *e = find(fs, rel);
    if (!e) return E_NOENT;
    *o = (struct vnode){m, e->size, e->lba, (int)(e - fs->tab), e->type == SLAB_T_DIR ? KT_DIR : KT_FILE};
    return 0;
}
static long s_read(const struct vnode *v, u32 off, void *buf, usize n) {
    struct slabfs *fs = fs_of(v->mnt);
    if (!fs) return E_IO;
    static u8 bounce[512];
    if (off >= v->size) return 0;
    if (n > v->size - off) n = v->size - off;
    u8 *d = buf;
    usize done = 0;
    if (n < 16384) {
        while (n) {
            u32 bo = off & 4095, base = off & ~4095u, vl = v->size - base;
            if (vl > 4096) vl = 4096;
            u8 *c = cget(fs, v->lba + base / 512, vl);
            if (!c) return done ? (long)done : E_IO;
            usize k = 4096 - bo;
            if (k > n) k = n;
            memcpy(d, c + bo, k);
            d += k;
            off += (u32)k;
            n -= k;
            done += k;
        }
        return (long)done;
    }
    u32 lba = v->lba + off / 512, so = off % 512;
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
        d->size = e->size;
        d->type = e->type == SLAB_T_DIR ? KT_DIR : KT_FILE;
        fs->rd.ok = 1;
        fs->rd.idx = idx;
        fs->rd.slot = i;
        strlcpy(fs->rd.dir, rel, sizeof fs->rd.dir);
        return 0;
    }
    fs->rd.ok = 0;
    return E_NOENT;
}
static int flush_slot(struct slabfs *fs, struct slab_ent *e) {
    usize off = (usize)((u8 *)e - (u8 *)fs->tab);
    u32 sec = (u32)(off >> 9);
    return block_write(fs->dev, fs->sb.table_lba + sec, 1, (u8 *)fs->tab + ((usize)sec << 9)) ? E_IO : 0;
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
static struct slab_ent *new_slot(struct slabfs *fs, const char *rel) {
    if (fs->nlive * 4 >= fs->sb.table_slots * 3) return 0;
    u32 i = slab_hash(rel) & fs->mask;
    for (u32 n = 0; n < fs->sb.table_slots; n++, i = (i + 1) & fs->mask)
        if (fs->tab[i].used != 1) return &fs->tab[i];
    return 0;
}
long slabfs_compact(struct mount *m) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (fo_slab_busy(m)) return E_BUSY;
    u32 before = fs->sb.free_lba;
    int rc = 0, moved;
    do {
        u32 cur = fs->sb.data_lba;
        moved = 0;
        for (;;) {
            struct slab_ent *e = 0;
            for (u32 i = 0; i < fs->sb.table_slots; i++) {
                struct slab_ent *x = &fs->tab[i];
                if (x->used == 1 && x->type == SLAB_T_FILE && x->sectors && x->lba >= cur && (!e || x->lba < e->lba))
                    e = x;
            }
            if (!e) break;
            u32 src = e->lba;
            if (cur < src && cur + e->sectors <= src) {
                for (u32 s = 0; s < e->sectors && !rc; s += 128) {
                    u32 c = e->sectors - s;
                    if (c > 128) c = 128;
                    if (block_read(fs->dev, src + s, c, fs->cd) || block_write(fs->dev, cur + s, c, fs->cd)) rc = E_IO;
                }
                if (rc) break;
                e->lba = cur;
                if (flush_slot(fs, e)) {
                    e->lba = src;
                    rc = E_IO;
                    break;
                }
                moved = 1;
            }
            cur = (e->lba + e->sectors + 7) & ~7u;
        }
    } while (moved && !rc);
    memset(fs->cm, 0, sizeof fs->cm);
    fs->rd.ok = 0;
    head(fs);
    return rc ? rc : (before > fs->sb.free_lba ? (long)(before - fs->sb.free_lba) : 0);
}
static int s_commit(struct mount *m, const char *rel, const void *buf, u32 n) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (strlen(rel) >= SLAB_PATH_MAX) return E_INVAL;
    int r = parent_ok(fs, rel);
    if (r) return r;
    struct slab_ent *e = find(fs, rel);
    if (e && e->type == SLAB_T_DIR) return E_ISDIR;
    u32 sectors = (u32)(((u64)n + 511) / 512), lba = 0;
    if (!e && !(e = new_slot(fs, rel))) return E_NOSPC;
    if (n) {
        lba = (fs->sb.free_lba + 7) & ~7u;
        if ((u64)lba + sectors > fs->sb.total_sectors) {
            long c = slabfs_compact(m);
            if (c < 0) return (int)c;
            lba = (fs->sb.free_lba + 7) & ~7u;
            if ((u64)lba + sectors > fs->sb.total_sectors) return E_NOSPC;
        }
        memset(fs->cm, 0, sizeof fs->cm);
        u32 full = n / 512;
        if (full && block_write(fs->dev, lba, full, buf)) return E_IO;
        if (n % 512) {
            u8 t[512];
            memset(t, 0, 512);
            memcpy(t, (const u8 *)buf + full * 512, n % 512);
            if (block_write(fs->dev, lba + full, 1, t)) return E_IO;
        }
        fs->sb.free_lba = lba + sectors;
    }
    int existed = e->used == 1;
    memset(e, 0, sizeof *e);
    e->hash = slab_hash(rel);
    e->used = 1;
    e->type = SLAB_T_FILE;
    e->plen = (u16)strlen(rel);
    e->lba = lba;
    e->size = n;
    e->sectors = sectors;
    e->reserved = n ? slab_crc32(buf, n) : 0;
    strlcpy(e->path, rel, SLAB_PATH_MAX);
    if (!existed) fs->nlive++;
    fs->rd.ok = 0;
    return flush_slot(fs, e);
}
static int s_mkdir(struct mount *m, const char *rel) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    if (strlen(rel) >= SLAB_PATH_MAX || (rel[0] == '/' && !rel[1])) return E_INVAL;
    if (find(fs, rel)) return E_EXIST;
    int r = parent_ok(fs, rel);
    if (r) return r;
    struct slab_ent *e = new_slot(fs, rel);
    if (!e) return E_NOSPC;
    memset(e, 0, sizeof *e);
    e->hash = slab_hash(rel);
    e->used = 1;
    e->type = SLAB_T_DIR;
    e->plen = (u16)strlen(rel);
    strlcpy(e->path, rel, SLAB_PATH_MAX);
    fs->nlive++;
    fs->rd.ok = 0;
    return flush_slot(fs, e);
}
static int s_unlink(struct mount *m, const char *rel) {
    struct slabfs *fs = fs_of(m);
    if (!fs) return E_IO;
    struct slab_ent *e = find(fs, rel);
    if (!e) return E_NOENT;
    if (e->type == SLAB_T_DIR)
        for (u32 i = 0; i < fs->sb.table_slots; i++)
            if (fs->tab[i].used == 1 && is_child(fs->tab[i].path, rel)) return E_NOTEMPTY;

    e->used = 2;
    fs->rd.ok = 0;
    head(fs);
    return flush_slot(fs, e);
}
const struct fsops slab_ops = {
    .lookup = s_lookup, .read = s_read, .readdir = s_readdir, .unlink = s_unlink, .mkdir = s_mkdir, .commit = s_commit};