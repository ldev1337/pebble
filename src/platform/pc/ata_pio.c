#include "kernel.h"
#include "../../arch/x86_64/io.h"
/* ATA PIO, primary bus, master drive, LBA28. Polled, no IRQs. */
#define IO   0x1F0
#define CTRL 0x3F6
char block_model[41];
u32  block_sectors;
static int present;

static int wait(int need_drq){
    for (int i = 0; i < 4; i++) inb(CTRL);               /* 400 ns */
    for (long t = 0; t < 5000000; t++) {
        u8 s = inb(IO + 7);
        if (s & 0x80) continue;                          /* BSY: other bits are not valid */
        if (s & 0x21) return -1;                         /* ERR / DF */
        if (!need_drq || (s & 0x08)) return 0;
    }
    return -1;
}
int block_init(void){
    outb(IO + 6, 0xE0);
    for (int i = 0; i < 4; i++) inb(CTRL);
    if (inb(IO + 7) == 0xFF) return -1;                  /* floating bus */
    outb(IO + 2, 0); outb(IO + 3, 0); outb(IO + 4, 0); outb(IO + 5, 0);
    outb(IO + 7, 0xEC);                                  /* IDENTIFY */
    if (inb(IO + 7) == 0) return -1;
    if (wait(1)) return -1;
    u16 id[256]; insw(IO, id, 256);
    block_sectors = id[60] | ((u32)id[61] << 16);
    for (int i = 0; i < 20; i++) { block_model[i*2] = id[27+i] >> 8; block_model[i*2+1] = id[27+i] & 0xFF; }
    block_model[40] = 0;
    for (int i = 39; i >= 0 && block_model[i] == ' '; i--) block_model[i] = 0;
    present = 1;
    return 0;
}
static void setup(u32 lba, u32 n, u8 cmd){
    outb(IO + 6, 0xE0 | ((lba >> 24) & 0x0F));
    outb(IO + 2, (u8)n);                                 /* 0 == 256 */
    outb(IO + 3, (u8)lba); outb(IO + 4, (u8)(lba >> 8)); outb(IO + 5, (u8)(lba >> 16));
    outb(IO + 7, cmd);
}
int block_read(u32 lba, u32 count, void *buf){
    if (!present) return -1;
    u8 *p = buf;
    while (count) {
        u32 n = count > 128 ? 128 : count;
        setup(lba, n, 0x20);
        for (u32 i = 0; i < n; i++) { if (wait(1)) return -1; insw(IO, p, 256); p += 512; }
        lba += n; count -= n;
    }
    return 0;
}
int block_write(u32 lba, u32 count, const void *buf){
    if (!present) return -1;
    const u8 *p = buf;
    while (count) {
        u32 n = count > 128 ? 128 : count;
        setup(lba, n, 0x30);
        for (u32 i = 0; i < n; i++) { if (wait(1)) return -1; outsw(IO, p, 256); p += 512; }
        outb(IO + 7, 0xE7);                              /* cache flush */
        if (wait(0)) return -1;
        lba += n; count -= n;
    }
    return 0;
}
