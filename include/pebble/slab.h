/* SlabFS v3 on-disk format -- shared by kernel, bootloader and tools/mkimage.
 *  LBA 0 MBR | 1..16 stage2 | 32 superblock | 64.. kernel (max 896 sectors, 0x10000)
 *  table_lba..  dense array of 256-byte entries (2 per sector, full-path names up to 207 chars);
 *               the table may move (it doubles when full), everything else is data
 *  files/links: ONE contiguous extent each, 4 KiB aligned/sized; free space = RAM bitmap built at mount
 *  entry.used: 0 free, 1 live */
#ifndef SLAB_H
#define SLAB_H
#include "../types.h"

#define SLAB_MAGIC 0x42414C53u /* "SLAB" */
#define SLAB_VERSION 3
#define SLAB_SB_LBA 32
#define SLAB_KERNEL_LBA 64
#define SLAB_KERNEL_MAX 896
#define SLAB_TABLE_LBA 1088
#define SLAB_ENT_SIZE 256
#define SLAB_PATH_MAX 208 /* incl. NUL */
#define SLAB_T_FILE 1
#define SLAB_T_DIR 2
#define SLAB_T_LINK 3

struct slab_super {     /* stage2 reads kernel_lba/sectors at +8/+12 */
    u32 magic;          /* +0 */
    u16 version;        /* +4: 3 */
    u16 flags;          /* +6 */
    u32 kernel_lba;     /* +8 */
    u32 kernel_sectors; /* +12 */
    u32 table_lba;      /* +16 */
    u32 table_slots;    /* +20: power of two, multiple of 64 */
    u32 data_lba;       /* +24: informational */
    u32 total_sectors;  /* +28 */
    char label[16];     /* +32 */
    u32 free_lba;       /* +48: unused */
    u32 next_ino;       /* +52: monotonic inode counter (root = 1) */
} __attribute__((packed));

struct slab_ent {
    u32 hash;                 /* +0 */
    u8 used, type;            /* +4 */
    u16 plen;                 /* +6 */
    u64 size;                 /* +8 */
    u32 lba;                  /* +16 */
    u32 sectors;              /* +20: allocated (multiple of 8) */
    u32 mode;                 /* +24: POSIX permission bits */
    u32 ino;                  /* +28: persistent inode number */
    u64 mtime;                /* +32: Unix epoch seconds */
    u64 ctime;                /* +40: Unix epoch seconds */
    char path[SLAB_PATH_MAX]; /* +48 */
} __attribute__((packed));

_Static_assert(sizeof(struct slab_ent) == SLAB_ENT_SIZE, "slab_ent must be 256 bytes");

static inline u32 slab_hash(const char *s) {
    u32 h = 2166136261u;
    while (*s) {
        h ^= (u8)*s++;
        h *= 16777619u;
    }
    return h ? h : 1;
}
#endif