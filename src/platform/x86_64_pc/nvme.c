#include "dma.h"
#include "kernel.h"
#define TMO 5000000u
struct nq {
    u32 *sq;
    volatile u32 *cq, *sdb, *cdb;
    u32 t, ph;
};
struct nvme {
    struct nq q;
    u64 *list;
};
static struct nq mkq(volatile u32 *r, u32 sh, u32 id, void *m) {
    volatile u32 *db = r + 0x400 + ((2 * id) << sh);
    return (struct nq){m, (void *)((u8 *)m + 4096), db, db + (1u << sh), 0, 1};
}
static int submit(struct nq *q, u32 op, u32 nsid, u64 p1, u64 p2, u32 d10, u32 d11, u32 d12) {
    u32 i = q->t, *e = q->sq + i * 16;
    volatile u32 *c = q->cq + i * 4;
    memset(e, 0, 64);
    e[0] = op;
    e[1] = nsid;
    *(u64 *)(e + 6) = p1;
    *(u64 *)(e + 8) = p2;
    e[10] = d10;
    e[11] = d11;
    e[12] = d12;
    q->t ^= 1;
    __asm__ volatile("" ::: "memory");
    *q->sdb = q->t;
    for (u32 t = 0; ((c[3] >> 16) & 1) != q->ph;)
        if (++t == TMO) return E_IO;
    u32 st = c[3] >> 17;
    *q->cdb = q->t;
    if (!q->t) q->ph ^= 1;
    return st ? E_IO : 0;
}
static int nvme_io(void *ctx, u64 lba, u32 n, void *buf, int wr) {
    struct nvme *d = ctx;
    for (uptr p = (uptr)buf; n;) {
        u32 k = n > 128 ? 128 : n, len = k << 9, first = 4096 - (p & 4095);
        u64 p2 = 0;
        if (len > first) {
            uptr a = (p + 4096) & ~4095UL;
            u32 r = len - first;
            if (r <= 4096) p2 = a;
            else {
                for (u32 i = 0; r > i * 4096; i++) d->list[i] = a + i * 4096;
                p2 = (uptr)d->list;
            }
        }
        int r = submit(&d->q, wr ? 1 : 2, 1, p, p2, (u32)lba, (u32)(lba >> 32), k - 1);
        if (r) return r;
        p += len;
        lba += k;
        n -= k;
    }
    return 0;
}
static int nvme_read(void *c, u64 lba, u32 n, void *buf) { return dma_rw(nvme_io, c, lba, n, buf, 0); }
static int nvme_write(void *c, u64 lba, u32 n, const void *buf) { return dma_rw(nvme_io, c, lba, n, (void *)buf, 1); }
static const struct block_ops nvme_ops = {.read = nvme_read, .write = nvme_write};

static int rdy(volatile u32 *r, u32 v) {
    for (u32 t = 0; t < TMO; t++)
        if ((r[7] & 1) == v) return 0;
    return E_IO;
}
static void nvme_ctrl(u8 b, u8 s, u8 f) {
    volatile u32 *r = pci_map(b, s, f, 0);
    if (!r) return;
    u8 *m = dma_alloc(16384, 4096);
    struct nvme *d = 0;
    if (!m || !(d = kmalloc(sizeof *d))) goto fail;
    r[3] = ~0u;
    r[5] = 0;
    if (rdy(r, 0)) goto fail;
    struct nq a = mkq(r, r[1] & 15, 0, m), q = mkq(r, r[1] & 15, 1, m + 8192);
    r[9] = 0x10001;
    *(volatile u64 *)(r + 10) = (uptr)m;
    *(volatile u64 *)(r + 12) = (uptr)a.cq;
    r[5] = 1 | 6u << 16 | 4u << 20;
    if (rdy(r, 1)) goto fail;
    u8 *id = dma_bounce();
    if (submit(&a, 6, 1, (uptr)id, 0, 0, 0, 0) || !*(u64 *)id || id[128 + (id[26] & 15) * 4 + 2] != 9 ||
        submit(&a, 5, 0, (uptr)q.cq, 0, 1u << 16 | 1, 1, 0) ||
        submit(&a, 1, 0, (uptr)q.sq, 0, 1u << 16 | 1, 1u << 16 | 1, 0))
        goto fail;
    *d = (struct nvme){q, (u64 *)(m + 256)};
    if (block_register("NVMe", *(u64 *)id, 512, &nvme_ops, d) >= 0) return;
fail:
    kfree(d);
}
void nvme_init(void) { pci_scan(0x010802, 0xFFFFFF, nvme_ctrl); }
