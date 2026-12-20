#include "../../arch/x86_64/io.h"
#include "kernel.h"

#define BSY 0x80
#define DRQ 8
#define ERR 0x21
#define TIMEOUT 5000000u
#define MAX_LBA28 (1ULL << 28)

struct ata_dev {
    u16 io;
    u8 slave, mult;
};

static inline void delay(u16 io) {
    u16 c = io + 0x206;
    inb(c);
    inb(c);
    inb(c);
    inb(c);
}

static int wait(u16 io, int d) {
    for (u32 t = 0; t < TIMEOUT; t++) {
        u8 s = inb(io + 7);
        if (!s || s == 255) return -1;
        if (s & BSY) continue;
        if (d && (s & DRQ)) return 0;
        if (s & ERR) return -1;
        if (!d && !(s & DRQ)) return 0;
    }
    return -1;
}

static inline void setup(u16 io, u8 slave, u32 l, u32 n, u8 c) {
    outb(io + 6, 0xE0 | (slave << 4) | (u8)((l >> 24) & 0x0F));
    delay(io);
    outb(io + 2, (u8)n);
    outb(io + 3, (u8)l);
    outb(io + 4, (u8)(l >> 8));
    outb(io + 5, (u8)(l >> 16));
    outb(io + 7, c);
    delay(io);
}

static int transfer(struct ata_dev *ad, u64 lba, u32 n, void *buf, int wr) {
    if (lba >= MAX_LBA28 || n > MAX_LBA28 - lba) return E_INVAL;
    u16 io = ad->io;
    u8 slave = ad->slave, m = ad->mult, *p = buf;
    u32 l = (u32)lba;
    while (n) {
        u32 c = n > 256 ? 256 : n, left = c;
        u8 cmd = wr ? (m > 1 ? 0xC5 : 0x30) : (m > 1 ? 0xC4 : 0x20);
        setup(io, slave, l, c, cmd);
        while (left) {
            u32 b = m > 1 ? (left < m ? left : m) : 1;
            if (wait(io, 1)) return E_IO;
            if (wr) outsw(io, p, b << 8);
            else insw(io, p, b << 8);
            p += b << 9;
            left -= b;
        }
        if (wait(io, 0)) return E_IO;
        l += c;
        n -= c;
    }
    return 0;
}

static int ata_read(void *ctx, u64 lba, u32 count, void *buf) { return transfer(ctx, lba, count, buf, 0); }

static int ata_write(void *ctx, u64 lba, u32 count, const void *buf) {
    struct ata_dev *ad = ctx;
    int r = transfer(ad, lba, count, (void *)buf, 1);
    if (r) return r;
    outb(ad->io + 7, 0xE7);
    delay(ad->io);
    return wait(ad->io, 0) ? E_IO : 0;
}

static const struct block_ops ata_ops = {.read = ata_read, .write = ata_write};

void ata_init(void) {
    static const u16 ports[] = {0x1F0, 0x170, 0x1E8, 0x168};
    u16 id[256];
    char model[41];
    for (usize c = 0; c < sizeof ports / sizeof ports[0]; c++) {
        u16 io = ports[c];
        u8 bus = inb(io + 7);
        if (!bus || bus == 255) continue;
        for (u8 slave = 0; slave < 2; slave++) {
            if (!slave) outb(io + 0x206, 2);
            outb(io + 6, 0xE0 | (slave << 4));
            delay(io);
            u8 st = inb(io + 7);
            if (!st || st == 255 || wait(io, 0)) continue;
            outb(io + 2, 0);
            outb(io + 3, 0);
            outb(io + 4, 0);
            outb(io + 5, 0);
            outb(io + 7, 0xEC);
            delay(io);
            if (wait(io, 1)) continue;
            insw(io, id, 256);
            if (wait(io, 0) || (id[0] & 0x8000) || !(id[49] & 0x200)) continue;
            u32 n = (u32)id[60] | ((u32)id[61] << 16);
            if (!n) continue;
            struct ata_dev *ad = kmalloc(sizeof *ad);
            if (!ad) return;
            ad->io = io;
            ad->slave = slave;
            ad->mult = 1;
            for (int i = 0; i < 20; i++) {
                model[i * 2] = id[27 + i] >> 8;
                model[i * 2 + 1] = id[27 + i];
            }
            for (int i = 39; i >= 0 && model[i] == ' '; i--) model[i] = 0;
            model[40] = 0;
            u32 m, maxm = id[47] & 255;
            if ((id[47] >> 8) == 0x80 && maxm > 1) {
                for (m = 1; m < 128 && (m << 1) <= maxm; m <<= 1);
                outb(io + 2, (u8)m);
                outb(io + 7, 0xC6);
                delay(io);
                if (!wait(io, 0)) ad->mult = (u8)m;
            }
            if (block_register(model, n, 512, &ata_ops, ad) < 0) kfree(ad);
        }
    }
}