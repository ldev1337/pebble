/* mkimage: build a bootable Pebble disk image.
 *   mkimage out.img stage1.bin stage2.bin kernel.bin rootdir                    */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include "../include/slab.h"

struct item { char path[SLAB_PATH_MAX]; i32 dir; u8 *data; u32 size; };
static struct item *items; static i32 nitems, cap;

static void die(const char *m, const char *a){ fprintf(stderr, "mkimage: %s %s\n", m, a ? a : ""); exit(1); }
static u8 *slurp(const char *p, u32 *n){
    FILE *f = fopen(p, "rb"); if (!f) die("cannot open", p);
    fseek(f, 0, SEEK_END); i64 sz = ftell(f); fseek(f, 0, SEEK_SET);
    u8 *b = malloc(sz ? sz : 1);
    if (fread(b, 1, sz, f) != (usize)sz) die("read failed", p);
    fclose(f); *n = (u32)sz; return b;
}
static void add(const char *path, i32 dir, u8 *data, u32 size){
    if (strlen(path) >= SLAB_PATH_MAX) die("path too i64 (max 39 chars):", path);
    for (i32 i = 0; i < nitems; i++) if (!strcmp(items[i].path, path)) return;
    if (nitems == cap) { cap = cap ? cap * 2 : 64; items = realloc(items, cap * sizeof *items); }
    struct item *it = &items[nitems++]; memset(it, 0, sizeof *it);
    strcpy(it->path, path); it->dir = dir; it->data = data; it->size = size;
}
static void walk(const char *fs, const char *rel){
    DIR *d = opendir(fs); if (!d) die("cannot read dir", fs);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;                       /* skip dotfiles */
        char f[1024], r[1024];
        snprintf(f, sizeof f, "%s/%s", fs, e->d_name); snprintf(r, sizeof r, "%s/%s", rel, e->d_name);
        struct stat st; if (stat(f, &st)) continue;
        if (S_ISDIR(st.st_mode)) { add(r, 1, 0, 0); walk(f, r); }
        else if (S_ISREG(st.st_mode)) { u32 n; u8 *b = slurp(f, &n); add(r, 0, b, n); }
    }
    closedir(d);
}
static i32 cmp(const void *a, const void *b){ return strcmp(((const struct item *)a)->path, ((const struct item *)b)->path); }
static u32 align_up(u32 v, u32 a){ return (v + a - 1) / a * a; }

int main(i32 argc, char **argv){
    if (argc != 6) { fprintf(stderr, "usage: %s out.img stage1.bin stage2.bin kernel.bin rootdir\n", argv[0]); return 1; }
    u32 n1, n2, nk;
    u8 *s1 = slurp(argv[2], &n1), *s2 = slurp(argv[3], &n2), *kn = slurp(argv[4], &nk);
    if (n1 != 512) die("stage1 must be exactly 512 bytes", 0);
    if (n2 > 16 * 512) die("stage2 larger than 16 sectors", 0);
    u32 ksec = (nk + 511) / 512;
    if (ksec > SLAB_KERNEL_MAX) die("kernel too large (max 448 KiB)", 0);

    walk(argv[5], ""); add("/tmp", 1, 0, 0); add("/proc", 1, 0, 0);   /* mount points */
    qsort(items, nitems, sizeof *items, cmp);

    u32 slots = 512; while (slots < (u32)nitems * 2) slots <<= 1;
    u32 table_sectors = slots * SLAB_ENT_SIZE / 512;
    u32 data_lba = align_up(SLAB_TABLE_LBA + table_sectors, 8);
    u32 lba = data_lba;
    struct slab_ent *tab = calloc(slots, sizeof *tab);
    for (i32 i = 0; i < nitems; i++) {
        struct item *it = &items[i]; struct slab_ent e; memset(&e, 0, sizeof e);
        e.hash = slab_hash(it->path); e.used = 1; e.type = it->dir ? SLAB_T_DIR : SLAB_T_FILE;
        e.plen = (u16)strlen(it->path); strcpy(e.path, it->path);
        if (!it->dir) { e.size = it->size; e.sectors = (it->size + 511) / 512; e.lba = lba; lba = align_up(lba + e.sectors, 8); e.reserved = it->size ? slab_crc32(it->data, it->size) : 0;}
        u32 s = e.hash & (slots - 1);
        while (tab[s].used) s = (s + 1) & (slots - 1);
        tab[s] = e;
    }
    u32 mb = getenv("PEBBLE_IMG_MB") ? (u32)atoi(getenv("PEBBLE_IMG_MB")) : 16;
    u32 total = align_up(lba, 2048) + 4096;                 /* data + at least 2 MiB of free log space */
    if (total < mb * 2048) total = mb * 2048;
    u8 *img = calloc(total, 512);
    memcpy(img, s1, 512); memcpy(img + 512, s2, n2);
    struct slab_super sb; memset(&sb, 0, sizeof sb);
    sb.magic = SLAB_MAGIC; sb.version = 1; sb.kernel_lba = SLAB_KERNEL_LBA; sb.kernel_sectors = ksec;
    sb.table_lba = SLAB_TABLE_LBA; sb.table_slots = slots; sb.data_lba = data_lba; sb.total_sectors = total; sb.free_lba = lba;
    memcpy(sb.label, "PEBBLE", 6);
    memcpy(img + SLAB_SB_LBA * 512, &sb, sizeof sb);
    memcpy(img + SLAB_KERNEL_LBA * 512, kn, nk);
    memcpy(img + SLAB_TABLE_LBA * 512, tab, slots * SLAB_ENT_SIZE);
    for (i32 i = 0; i < slots; i++) if (tab[i].used && tab[i].type == SLAB_T_FILE) {
        const struct slab_ent *e = &tab[i];
        for (i32 k = 0; k < nitems; k++) if (!strcmp(items[k].path, e->path)) memcpy(img + (usize)e->lba * 512, items[k].data, e->size);
    }
    FILE *o = fopen(argv[1], "wb"); if (!o) die("cannot write", argv[1]);
    fwrite(img, 512, total, o); fclose(o);
    printf("mkimage: %s  %u MiB | kernel %u sect | %d entries / %u slots | data@%u | log head@%u (%u KiB free)\n",
           argv[1], total / 2048, ksec, nitems, slots, data_lba, lba, (total - lba) / 2);
    return 0;
}
