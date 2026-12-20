#include "../../arch/x86_64/io.h"
#include "dma.h"
#include "kernel.h"

static u8 bounce[4096] __attribute__((aligned(4096)));
void *dma_bounce(void) { return bounce; }

void *dma_alloc(usize n, usize a) {
    usize pad = a > 16 ? a - 16 : 0; /* kmalloc is 16-aligned */
    u8 *p = kcalloc(1, n + pad);
    return p ? (void *)(((uptr)p + a - 1) & ~(uptr)(a - 1)) : 0;
}

int dma_rw(int (*io)(void *, u64, u32, void *, int), void *c, u64 lba, u32 n, void *buf, int wr) {
    u8 *p = buf;
    u32 k;
    if (!((uptr)p & 3)) return io(c, lba, n, p, wr);
    for (; n; p += k << 9, lba += k, n -= k) {
        k = n > 8 ? 8 : n;
        if (wr) memcpy(bounce, p, k << 9);
        int r = io(c, lba, k, bounce, wr);
        if (r) return r;
        if (!wr) memcpy(p, bounce, k << 9);
    }
    return 0;
}

u32 pci_cfg(u8 b, u8 s, u8 f, u8 o, u32 v, int wr) {
    outl(0xCF8, 0x80000000u | ((u32)b << 16) | ((u32)s << 11) | ((u32)f << 8) | (o & 0xFC));
    if (wr) {
        outl(0xCFC, v);
        return 0;
    }
    return inl(0xCFC);
}
void pci_scan(u32 cls, u32 mask, void (*fn)(u8, u8, u8)) {
    for (u32 d = 0; d < 65536; d++) {
        u8 b = d >> 8, s = (d >> 3) & 31, f = d & 7;
        if (!f && (u16)pci_cfg(b, s, 0, 0, 0, 0) == 0xFFFF) {
            d |= 7;
            continue;
        }
        if ((u16)pci_cfg(b, s, f, 0, 0, 0) == 0xFFFF || ((pci_cfg(b, s, f, 8, 0, 0) >> 8) & mask) != cls) continue;
        fn(b, s, f);
    }
}

static u64 *pt_walk(u64 *t, usize i) {
    if (!(t[i] & 1)) {
        u64 *p = dma_alloc(4096, 4096);
        if (!p) return 0;
        t[i] = (uptr)p | 3;
    }
    return (u64 *)(uptr)(t[i] & ~0xFFFULL);
}
/* identity-map the uncached 2 MiB page holding pa (stage2 only maps 1 GiB) */
static void *mmio_map(u64 pa) {
    u64 cr3, *pd;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    u64 *pdpt = pt_walk((u64 *)(uptr)(cr3 & ~0xFFFULL), (pa >> 39) & 0x1FF);
    if (pdpt && !(pdpt[(pa >> 30) & 0x1FF] & 0x80) && (pd = pt_walk(pdpt, (pa >> 30) & 0x1FF))) {
        usize i = (pa >> 21) & 0x1FF;
        if (!(pd[i] & 1)) {
            pd[i] = (pa & ~0x1FFFFFULL) | 0x9B;
            __asm__ volatile("invlpg (%0)" ::"r"((uptr)pa) : "memory");
        }
    }
    return (void *)(uptr)pa;
}
void *pci_map(u8 b, u8 s, u8 f, u8 bar) {
    u8 o = 0x10 + bar * 4;
    u32 v = pci_cfg(b, s, f, o, 0, 0);
    u64 pa = (v & 1) ? (v & ~3u) : (v & ~15u);
    if (!(v & 1) && (v & 6) == 4) pa |= (u64)pci_cfg(b, s, f, o + 4, 0, 0) << 32; /* 64-bit BAR */
    pci_cfg(b, s, f, 4, (pci_cfg(b, s, f, 4, 0, 0) & 0xFFFF) | 7, 1);             /* keep status bits (W1C) clear */
    return !pa ? 0 : (v & 1) ? (void *)(uptr)pa : mmio_map(pa);
}