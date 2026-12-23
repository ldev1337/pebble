#include "slabutil.h"
struct extent { u32 lba, sectors; };
static int path_valid(const struct slab_ent *e) {
    if (!e->plen || e->plen >= SLAB_PATH_MAX || e->path[0] != '/' || e->path[e->plen] || e->hash != slab_hash(e->path)) return 0;
    for (u32 i = 0; i < e->plen; i++)
        if (!e->path[i]) return 0;
    for (u32 i = 1; i < e->plen;) {
        u32 j = i;
        while (j < e->plen && e->path[j] != '/') j++;
        u32 n = j - i;
        if (!n || (n == 1 && e->path[i] == '.') || (n == 2 && e->path[i] == '.' && e->path[i + 1] == '.')) return 0;
        i = j + 1;
    }
    return e->path[e->plen - 1] != '/';
}
static int find_dir(const struct slab_ent *tab, u32 slots, const char *path) {
    if (!strcmp(path, "/")) return 1;
    for (u32 i = 0; i < slots; i++)
        if (tab[i].used == 1 && tab[i].type == SLAB_T_DIR && path_valid(&tab[i]) && !strcmp(tab[i].path, path)) return 1;
    return 0;
}
static int parent_exists(const struct slab_ent *tab, u32 slots, const char *path) {
    char p[SLAB_PATH_MAX];
    strlcpy(p, path, sizeof p);
    char *s = p + strlen(p);
    while (s > p && *s != '/') s--;
    if (s == p) return 1;
    *s = 0;
    return find_dir(tab, slots, p);
}
static int extent_cmp(struct extent a, struct extent b) { return a.lba < b.lba ? -1 : a.lba > b.lba ? 1 : 0; }
static void sift(struct extent *a, u32 root, u32 end) {
    for (;;) {
        u32 child = root * 2 + 1;
        if (child >= end) return;
        if (child + 1 < end && extent_cmp(a[child], a[child + 1]) < 0) child++;
        if (extent_cmp(a[root], a[child]) >= 0) return;
        struct extent t = a[root];
        a[root] = a[child];
        a[child] = t;
        root = child;
    }
}
static void sort_extents(struct extent *a, u32 n) {
    for (u32 i = n / 2; i; i--) sift(a, i - 1, n);
    for (u32 end = n; end > 1;) {
        struct extent t = a[0];
        a[0] = a[--end];
        a[end] = t;
        sift(a, 0, end);
    }
}
int main(int argc, char **argv) {
    if (argc != 2) return die(2, "usage: fsck.slabfs device\n");
    const char *path = argv[1];
    struct kstat st;
    if (slab_check_device("fsck.slabfs", path, &st)) return 1;
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        errfile("fsck.slabfs", path, fd);
        return 1;
    }
    u8 sec[512];
    struct slab_super sb;
    if (lseek(fd, (long)SLAB_SB_LBA * 512, KSEEK_SET) < 0 || slab_read_exact(fd, sec, sizeof sec)) {
        close(fd);
        return die(1, "fsck.slabfs: cannot read superblock\n");
    }
    memcpy(&sb, sec, sizeof sb);
    u64 bytes = (u64)sb.table_slots * SLAB_ENT_SIZE, sectors = bytes / 512;
    if (sb.magic != SLAB_MAGIC || sb.version != SLAB_VERSION || !sb.total_sectors || sb.total_sectors > st.size / 512 || sb.table_slots < 64 || sb.table_slots > (1u << 24) || (sb.table_slots & (sb.table_slots - 1)) || sb.table_lba < SLAB_TABLE_LBA ||
        (sb.table_lba & 7) || (u64)sb.table_lba + sectors > sb.total_sectors) {
        close(fd);
        return die(1, "fsck.slabfs: invalid superblock or geometry\n");
    }
    struct slab_ent *tab = malloc((usize)bytes);
    struct extent *ext = malloc(((usize)sb.table_slots + 2) * sizeof *ext);
    if (!tab || !ext) {
        free(tab);
        free(ext);
        close(fd);
        return die(1, "fsck.slabfs: out of memory\n");
    }
    if (lseek(fd, (long)sb.table_lba * 512, KSEEK_SET) < 0 || slab_read_exact(fd, tab, (usize)bytes)) {
        free(tab);
        free(ext);
        close(fd);
        return die(1, "fsck.slabfs: cannot read name table\n");
    }
    int files = 0, dirs = 0, errors = 0;
    u32 ne = 0;
    ext[ne++] = (struct extent){0, SLAB_TABLE_LBA};
    ext[ne++] = (struct extent){sb.table_lba, (u32)sectors};
    for (u32 i = 0; i < sb.table_slots; i++) {
        struct slab_ent *e = &tab[i];
        if (e->used > 1) {
            printf("bad entry %u: invalid state\n", i);
            errors++;
            continue;
        }
        if (!e->used) continue;
        int ok = path_valid(e) && parent_exists(tab, sb.table_slots, e->path);
        if (e->type == SLAB_T_DIR) {
            if (e->size || e->lba || e->sectors) ok = 0;
            dirs++;
        } else if (e->type == SLAB_T_FILE || e->type == SLAB_T_LINK) {
            if ((e->sectors & 7) || (e->lba & 7) || e->size > (u64)e->sectors * 512) ok = 0;
            if (e->sectors && (e->lba < SLAB_TABLE_LBA || (u64)e->lba + e->sectors > sb.total_sectors)) ok = 0;
            if (ok && e->sectors) ext[ne++] = (struct extent){e->lba, e->sectors};
            files++;
        } else ok = 0;
        if (!ok) {
            printf("bad entry %u: invalid metadata or parent (%s)\n", i, path_valid(e) ? e->path : "invalid path");
            errors++;
        }
    }
    sort_extents(ext, ne);
    for (u32 i = 1; i < ne; i++)
        if ((u64)ext[i - 1].lba + ext[i - 1].sectors > ext[i].lba) {
            printf("overlapping extents at LBA %u\n", ext[i].lba);
            errors++;
        }
    printf("fsck.slabfs: %s: %d files, %d directories, %d errors\n", path, files, dirs, errors);
    free(tab);
    free(ext);
    close(fd);
    return errors ? 1 : 0;
}