#include "dma.h"
#include "kernel.h"
#define TMO 5000000u
struct hba_port {
    u32 clb, clbu, fb, fbu, is, ie, cmd, r0, tfd, sig, ssts, sctl, serr, sact, ci, r1[17];
} __attribute__((packed));
struct hba_mem {
    u32 cap, ghc, is, pi, r[60];
    struct hba_port ports[32];
} __attribute__((packed));
struct hba_cmd_hdr {
    u16 flags, prdtl;
    u32 prdbc, ctba, ctbau, r[4];
} __attribute__((packed));
struct hba_cmd_tbl { /* one PRD: the identity-mapped buffer is physically contiguous */
    u8 cfis[64], acmd[16], r[48];
    u32 dba, dbau, pr, dbc;
} __attribute__((packed));
struct fis_h2d {
    u8 type, pm_c, cmd, featl, lba0, lba1, lba2, dev, lba3, lba4, lba5, feath, cntl, cnth, icc, ctrl, r[4];
} __attribute__((packed));
struct ahci_dev {
    volatile struct hba_port *p;
    struct hba_cmd_hdr *clb;
    struct hba_cmd_tbl *ct;
};

static int ahci_cmd(struct ahci_dev *ad, u8 cmd, u64 lba, u32 sec, void *buf, u32 len, int wr) {
    volatile struct hba_port *p = ad->p;
    struct hba_cmd_tbl *ct = ad->ct;
    u64 pa = (uptr)buf;
    p->is = (u32)-1;
    ad->clb[0].flags = 5 | (wr ? 64 : 0);
    ad->clb[0].prdtl = len ? 1 : 0;
    ad->clb[0].prdbc = 0;
    memset(ct, 0, sizeof *ct);
    if (len) {
        ct->dba = (u32)pa;
        ct->dbau = (u32)(pa >> 32);
        ct->dbc = len - 1;
    }
    *(struct fis_h2d *)ct->cfis = (struct fis_h2d){0x27,
                                                   0x80,
                                                   cmd,
                                                   0,
                                                   (u8)lba,
                                                   (u8)(lba >> 8),
                                                   (u8)(lba >> 16),
                                                   sec ? 64 : 0,
                                                   (u8)(lba >> 24),
                                                   (u8)(lba >> 32),
                                                   (u8)(lba >> 40),
                                                   0,
                                                   (u8)sec,
                                                   (u8)(sec >> 8)};
    for (u32 t = 0; t < TMO && (p->tfd & 0x88); t++);
    p->ci = 1;
    u32 t;
    for (t = 0; t < TMO && (p->ci & 1); t++)
        if (p->is & (1u << 30)) return E_IO;
    return (t == TMO || (p->tfd & 1)) ? E_IO : 0;
}
static int ahci_io(void *c, u64 lba, u32 n, void *buf, int wr) {
    for (u8 *p = buf; n;) {
        u32 k = n > 8192 ? 8192 : n; /* one PRD holds 4 MiB */
        if (ahci_cmd(c, wr ? 0x35 : 0x25, lba, k, p, k << 9, wr)) return E_IO;
        p += k << 9;
        lba += k;
        n -= k;
    }
    return 0;
}
static int ahci_read(void *c, u64 lba, u32 n, void *buf) { return dma_rw(ahci_io, c, lba, n, buf, 0); }
static int ahci_write(void *c, u64 lba, u32 n, const void *buf) {
    int r = dma_rw(ahci_io, c, lba, n, (void *)buf, 1);
    return r ? r : ahci_cmd(c, 0xEA, 0, 0, 0, 0, 0); /* flush */
}
static const struct block_ops ahci_ops = {.read = ahci_read, .write = ahci_write};

static void probe_port(volatile struct hba_port *p) {
    if ((p->ssts & 15) != 3 || p->sig != 0x101u) return;
    u8 *base = dma_alloc(1536, 1024); /* clb 1K | fis 256 | cmd table @1280 */
    struct ahci_dev *ad = kmalloc(sizeof *ad);
    if (!base || !ad) {
        kfree(ad);
        return;
    }
    *ad = (struct ahci_dev){p, (void *)base, (void *)(base + 1280)};
    p->cmd &= ~17u;
    for (u32 t = 0; t < TMO && (p->cmd & 0xC000u); t++);
    u64 cpa = (uptr)base, fpa = cpa + 1024, tpa = cpa + 1280;
    p->clb = (u32)cpa;
    p->clbu = (u32)(cpa >> 32);
    p->fb = (u32)fpa;
    p->fbu = (u32)(fpa >> 32);
    ad->clb[0].ctba = (u32)tpa;
    ad->clb[0].ctbau = (u32)(tpa >> 32);
    p->serr = p->is = (u32)-1;
    for (u32 t = 0; t < TMO && (p->cmd & 0x8000u); t++);
    p->cmd |= 17u;

    u16 *id = dma_bounce();
    if (ahci_cmd(ad, 0xEC, 0, 0, id, 512, 0)) goto fail;
    u64 secs = (id[83] & 1024) ? *(u64 *)(id + 100) : *(u32 *)(id + 60);
    if (!secs) goto fail;
    char model[41];
    for (int i = 0; i < 20; i++) {
        model[i * 2] = id[27 + i] >> 8;
        model[i * 2 + 1] = id[27 + i];
    }
    for (int i = 39; i >= 0 && model[i] == ' '; i--) model[i] = 0;
    model[40] = 0;
    if (block_register(model, secs, 512, &ahci_ops, ad) >= 0) return;
fail:
    kfree(ad);
}
static void ahci_ctrl(u8 b, u8 s, u8 f) {
    volatile struct hba_mem *hba = pci_map(b, s, f, 5);
    if (!hba) return;
    hba->ghc |= 1u << 31;
    for (u32 i = 0, pi = hba->pi; i < 32; i++)
        if (pi & (1u << i)) probe_port(&hba->ports[i]);
}
void ahci_init(void) { pci_scan(0x010601, 0xFFFFFF, ahci_ctrl); }