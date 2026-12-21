/* SlabFS v2 on-disk format -- shared by kernel, bootloader and tools/mkimage.
 *  LBA 0 MBR | 1..16 stage2 | 32 superblock | 64.. kernel (max 896 sectors, 0x10000)
 *  table_lba..  dense array of 64-byte entries (full-path names, no directory tree); the table may
 *               move (it doubles when full), everything else is data
 *  files: ONE contiguous extent each, 4 KiB aligned/sized; free space = RAM bitmap built at mount
 *  entry.used: 0 free, 1 live */
#ifndef SLAB_H
#define SLAB_H
#include "../types.h"

#define SLAB_MAGIC 0x42414C53u /* "SLAB" */
#define SLAB_SB_LBA 32
#define SLAB_KERNEL_LBA 64
#define SLAB_KERNEL_MAX 896
#define SLAB_TABLE_LBA 1088
#define SLAB_ENT_SIZE 64
#define SLAB_PATH_MAX 40 /* incl. NUL */
#define SLAB_T_FILE 1
#define SLAB_T_DIR 2

struct slab_super { /* stage2 reads kernel_lba/sectors at +8/+12 */
    u32 magic;
    u16 version; /* 2 */
    u16 flags;
    u32 kernel_lba;
    u32 kernel_sectors;
    u32 table_lba;
    u32 table_slots; /* power of two, multiple of 64 */
    u32 data_lba;    /* informational */
    u32 total_sectors;
    char label[16];
    u32 free_lba; /* unused */
} __attribute__((packed));

struct slab_ent {
    u32 hash;
    u8 used, type;
    u16 plen;
    u64 size;
    u32 lba, sectors; /* sectors = allocated (multiple of 8) */
    char path[SLAB_PATH_MAX];
} __attribute__((packed));

_Static_assert(sizeof(struct slab_ent) == SLAB_ENT_SIZE, "slab_ent must be 64 bytes");

static inline u32 slab_hash(const char *s) {
    u32 h = 2166136261u;
    while (*s) {
        h ^= (u8)*s++;
        h *= 16777619u;
    }
    return h ? h : 1;
}
#endif