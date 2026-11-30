/* SlabFS on-disk format -- shared by the kernel, the bootloader and tools/mkimage.
 *
 *  LBA 0        MBR / stage 1 (512 B)
 *  LBA 1..16    stage 2 (8 KiB, real->long mode trampoline)
 *  LBA 32       superblock
 *  LBA 64..     kernel image (flat binary, max 896 sectors, loaded at 0x10000)
 *  LBA 1088..   name table: open-addressed hash table of 64-byte entries,
 *               keyed by FNV-1a of the *full path*  (no on-disk directory tree)
 *  data_lba..   file data: every file is ONE contiguous extent, 4 KiB aligned
 *               new/overwritten files are appended at free_lba (log-structured)
 *  entry.used   0 empty, 1 live, 2 tombstone (deleted)
 *
 * Lookup = 1 hash + ~1 probe (table lives in RAM after mount).
 * Read   = 1 ATA command for the whole file. No indirect blocks, no bitmaps.
 */
#ifndef SLAB_H
#define SLAB_H
#include <stdint.h>

#define SLAB_MAGIC        0x42414C53u      /* "SLAB" */
#define SLAB_SB_LBA       32
#define SLAB_KERNEL_LBA   64
#define SLAB_KERNEL_MAX   896              /* sectors: 0x10000..0x80000 */
#define SLAB_TABLE_LBA    1088
#define SLAB_ENT_SIZE     64
#define SLAB_PATH_MAX     40               /* incl. NUL */
#define SLAB_T_FILE       1
#define SLAB_T_DIR        2

struct slab_super {                        /* stage2 reads kernel_lba/sectors at +8/+12 */
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t kernel_lba;
    uint32_t kernel_sectors;
    uint32_t table_lba;
    uint32_t table_slots;                  /* power of two */
    uint32_t data_lba;
    uint32_t total_sectors;
    char     label[16];
    uint32_t free_lba;                     /* log-structured allocator: next free sector */
} __attribute__((packed));

struct slab_ent {
    uint32_t hash;
    uint8_t  used;
    uint8_t  type;
    uint16_t plen;
    uint32_t lba;                          /* absolute first sector */
    uint32_t size;                         /* bytes */
    uint32_t sectors;
    uint32_t reserved;
    char     path[SLAB_PATH_MAX];
} __attribute__((packed));

_Static_assert(sizeof(struct slab_ent) == SLAB_ENT_SIZE, "slab_ent must be 64 bytes");

static inline uint32_t slab_hash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h ? h : 1;
}
static inline uint32_t slab_crc_upd(uint32_t c, const void *p, uint32_t n)
{
    static const uint32_t T[16] = {0,0x1DB71064,0x3B6E20C8,0x26D930AC,0x76DC4190,0x6B6B51F4,0x4DB26158,0x5005713C,
        0xEDB88320,0xF00F9344,0xD6D6A3E8,0xCB61B38C,0x9B64C2B0,0x86D3D2D4,0xA00AE278,0xBDBDF21C};
    const uint8_t *b = p;
    while (n--) { c ^= *b++; c = (c >> 4) ^ T[c & 15]; c = (c >> 4) ^ T[c & 15]; }
    return c;
}
static inline uint32_t slab_crc32(const void *p, uint32_t n)
{ uint32_t c = ~slab_crc_upd(~0u, p, n); return c ? c : 1; }   /* 0 = "no checksum" (old images) */
#endif
