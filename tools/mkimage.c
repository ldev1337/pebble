/* mkimage: build a bootable Pebble disk image (SlabFS v3).
 *   mkimage out.img stage1.bin stage2.bin kernel.bin rootdir                    */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../include/pebble/slab.h"

struct item { char path[SLAB_PATH_MAX]; int type; uint32_t mode; uint64_t mtime, ctime; unsigned char *data; uint32_t size; };
static struct item *items; static int nitems, cap;

static void die(const char *m, const char *a){ fprintf(stderr, "mkimage: %s %s\n", m, a ? a : ""); exit(1); }
static unsigned char *slurp(const char *p, uint32_t *n){
    FILE *f = fopen(p, "rb"); if (!f) die("cannot open", p);
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(sz ? sz : 1);
    if (fread(b, 1, sz, f) != (size_t)sz) die("read failed", p);
    fclose(f); *n = (uint32_t)sz; return b;
}
static void add(const char *path, int type, uint32_t mode, uint64_t mtime, uint64_t ctime, unsigned char *data, uint32_t size){
    if (strlen(path) >= SLAB_PATH_MAX) die("path too long:", path);
    for (int i = 0; i < nitems; i++) if (!strcmp(items[i].path, path)) return;
    if (nitems == cap) { cap = cap ? cap * 2 : 64; items = realloc(items, cap * sizeof *items); }
    struct item *it = &items[nitems++]; memset(it, 0, sizeof *it);
    strcpy(it->path, path); it->type = type; it->mode = mode; it->mtime = mtime; it->ctime = ctime; it->data = data; it->size = size;
}
static void walk(const char *fs, const char *rel){
    DIR *d = opendir(fs); if (!d) die("cannot read dir", fs);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;                       /* skip dotfiles */
        char f[1024], r[1024];
        snprintf(f, sizeof f, "%s/%s", fs, e->d_name); snprintf(r, sizeof r, "%s/%s", rel, e->d_name);
        struct stat st; if (lstat(f, &st)) continue;
        if (S_ISLNK(st.st_mode)) {                               /* keep symlinks: toolchains are full of them */
            char *t = malloc(SLAB_PATH_MAX); ssize_t n = readlink(f, t, SLAB_PATH_MAX);
            if (n <= 0 || n >= SLAB_PATH_MAX) die("bad symlink", f);
            add(r, SLAB_T_LINK, 0777, (uint64_t)st.st_mtime, (uint64_t)st.st_ctime, (unsigned char *)t, (uint32_t)n);
        }
        else
        if (S_ISDIR(st.st_mode)) { add(r, SLAB_T_DIR, st.st_mode & 07777, (uint64_t)st.st_mtime, (uint64_t)st.st_ctime, 0, 0); walk(f, r); }
        else if (S_ISREG(st.st_mode)) { uint32_t n; unsigned char *b = slurp(f, &n); add(r, SLAB_T_FILE, st.st_mode & 07777, (uint64_t)st.st_mtime, (uint64_t)st.st_ctime, b, n); }
    }
    closedir(d);
}
static int cmp(const void *a, const void *b){ return strcmp(((const struct item *)a)->path, ((const struct item *)b)->path); }
static uint32_t align_up(uint32_t v, uint32_t a){ return (v + a - 1) / a * a; }

int main(int argc, char **argv){
    if (argc != 6) { fprintf(stderr, "usage: %s out.img stage1.bin stage2.bin kernel.bin rootdir\n", argv[0]); return 1; }
    uint32_t n1, n2, nk;
    unsigned char *s1 = slurp(argv[2], &n1), *s2 = slurp(argv[3], &n2), *kn = slurp(argv[4], &nk);
    if (n1 != 512) die("stage1 must be exactly 512 bytes", 0);
    if (n2 > 16 * 512) die("stage2 larger than 16 sectors", 0);
    uint32_t ksec = (nk + 511) / 512;
    if (ksec > SLAB_KERNEL_MAX) die("kernel too large (max 448 KiB)", 0);

    walk(argv[5], ""); add("/tmp", SLAB_T_DIR, 0777, 0, 0, 0, 0); add("/proc", SLAB_T_DIR, 0555, 0, 0, 0, 0); add("/mnt", SLAB_T_DIR, 0755, 0, 0, 0, 0);   /* mount points */
    qsort(items, nitems, sizeof *items, cmp);

    uint32_t slots = 512; while (slots < (uint32_t)nitems * 2) slots <<= 1;
    uint32_t table_sectors = slots * SLAB_ENT_SIZE / 512;
    uint32_t data_lba = align_up(SLAB_TABLE_LBA + table_sectors, 8), lba = data_lba;
    struct slab_ent *tab = calloc(slots, sizeof *tab);
    for (int i = 0; i < nitems; i++) {                           /* dense table: slot i = item i */
        struct item *it = &items[i]; struct slab_ent *e = &tab[i];
        e->hash = slab_hash(it->path); e->used = 1; e->type = (uint8_t)it->type;
        e->plen = (uint16_t)strlen(it->path); strcpy(e->path, it->path);
        e->ino = (uint32_t)(i + 2); e->mode = it->mode; e->mtime = it->mtime; e->ctime = it->ctime;
        if (it->type != SLAB_T_DIR) {
            e->size = it->size; e->sectors = align_up((it->size + 511) / 512, 8);
            if (e->sectors) { e->lba = lba; lba += e->sectors; }
        }
    }
    uint32_t mb = getenv("PEBBLE_IMG_MB") ? (uint32_t)atoi(getenv("PEBBLE_IMG_MB")) : 16;
    uint32_t total = align_up(lba, 2048) + 4096;                 /* data + at least 2 MiB free */
    if (total < mb * 2048) total = mb * 2048;
    unsigned char *img = calloc(total, 512);
    memcpy(img, s1, 512); memcpy(img + 512, s2, n2);
    struct slab_super sb; memset(&sb, 0, sizeof sb);
    sb.magic = SLAB_MAGIC; sb.version = SLAB_VERSION; sb.next_ino = (uint32_t)nitems + 2; sb.kernel_lba = SLAB_KERNEL_LBA; sb.kernel_sectors = ksec;
    sb.table_lba = SLAB_TABLE_LBA; sb.table_slots = slots; sb.data_lba = data_lba; sb.total_sectors = total;
    memcpy(sb.label, "PEBBLE", 6);
    memcpy(img + SLAB_SB_LBA * 512, &sb, sizeof sb);
    memcpy(img + SLAB_KERNEL_LBA * 512, kn, nk);
    memcpy(img + SLAB_TABLE_LBA * 512, tab, (size_t)slots * SLAB_ENT_SIZE);
    for (int i = 0; i < nitems; i++) if (items[i].type != SLAB_T_DIR && tab[i].sectors) memcpy(img + (size_t)tab[i].lba * 512, items[i].data, items[i].size);
    FILE *o = fopen(argv[1], "wb"); if (!o) die("cannot write", argv[1]);
    fwrite(img, 512, total, o); fclose(o);
    printf("mkimage: %s  %u MiB | kernel %u sect | %d entries / %u slots | data@%u | %u KiB free\n",
           argv[1], total / 2048, ksec, nitems, slots, data_lba, (total - lba) / 2);
    return 0;
}