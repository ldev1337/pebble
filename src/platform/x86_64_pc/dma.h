#ifndef DMA_H
#define DMA_H
/* Heap is identity-mapped < 4 GiB: virtual == bus address, so buffers are DMAed in place. */
void *dma_alloc(usize n, usize align); /* zeroed, never freed; align = power of 2 */
void *dma_bounce(void);                /* shared 4 KiB page (single user: kernel calls run with IRQs off) */
/* io() on aligned buffers directly, else through the bounce page, 8 sectors at a time */
int dma_rw(int (*io)(void *c, u64 lba, u32 n, void *buf, int wr), void *c, u64 lba, u32 n, void *buf, int wr);
/* bytes from p to the next bnd boundary (power of 2), clipped to n */
static inline usize dma_chunk(uptr p, usize n, usize bnd) {
    usize c = bnd - (p & (bnd - 1));
    return c < n ? c : n;
}
u32 pci_cfg(u8 b, u8 s, u8 f, u8 o, u32 v, int wr);
void pci_scan(u32 cls, u32 mask, void (*fn)(u8 b, u8 s, u8 f)); /* cls = class<<16|sub<<8|progif */
void *pci_map(u8 b, u8 s, u8 f, u8 bar);                        /* enables io/mem/bus-master; I/O BAR -> port, MMIO BAR -> mapped ptr */
#endif