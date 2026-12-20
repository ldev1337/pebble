#include "../../arch/x86_64/io.h"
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

struct hba_cmd_tbl {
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
    u8 *dma;
};

static u32 pci(u8 b, u8 s, u8 f, u8 o, u32 v, int wr) {
    outl(0xCF8, 0x80000000u | ((u32)b << 16) | ((u32)s << 11) | ((u32)f << 8) | (o & 0xFC));
    if (wr) {
        outl(0xCFC, v);
        return 0;
    }
    return inl(0xCFC);
}

static u64 *pt_walk(u64 *t, usize idx) {
    if (!(t[idx] & 1)) {
        u8 *raw = kmalloc(8192);
        if (!raw) return 0;
        u64 *p = (u64 *)(((usize)raw + 4095) & ~4095ULL);
        memset(p, 0, 4096);
        t[idx] = (usize)p | 3;
    }
    return (u64 *)(usize)(t[idx] & ~0xFFFULL);
}

static void map_mmio_2m(u64 pa) {
    u64 cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    u64 *pdpt = pt_walk((u64 *)(usize)(cr3 & ~0xFFFULL), (pa >> 39) & 0x1FF), *pd;
    if (!pdpt || (pdpt[(pa >> 30) & 0x1FF] & 0x80) || !(pd = pt_walk(pdpt, (pa >> 30) & 0x1FF))) return;
    usize i2 = (pa >> 21) & 0x1FF;
    if (!(pd[i2] & 1)) {
        pd[i2] = (pa & ~0x1FFFFFULL) | 0x9B;
        __asm__ volatile("invlpg (%0)" ::"r"((usize)pa) : "memory");
    }
}

static int ahci_cmd(struct ahci_dev *ad, u8 cmd, u64 lba, u32 sec, u32 len, int wr) {
    volatile struct hba_port *p = ad->p;
    struct hba_cmd_tbl *ct = ad->ct;
    u64 pa = (usize)ad->dma;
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

static int ahci_rw(struct ahci_dev *ad, u64 lba, u32 cnt, void *buf, int wr) {
    for (u8 *ptr = buf; cnt;) {
        u32 c = cnt > 128 ? 128 : cnt, b = c << 9;
        if (wr) memcpy(ad->dma, ptr, b);
        if (ahci_cmd(ad, wr ? 0x35 : 0x25, lba, c, b, wr)) return E_IO;
        if (!wr) memcpy(ptr, ad->dma, b);
        ptr += b;
        lba += c;
        cnt -= c;
    }
    return wr ? ahci_cmd(ad, 0xEA, 0, 0, 0, 0) : 0;
}

static int ahci_read(void *ctx, u64 lba, u32 cnt, void *buf) { return ahci_rw(ctx, lba, cnt, buf, 0); }
static int ahci_write(void *ctx, u64 lba, u32 cnt, const void *buf) { return ahci_rw(ctx, lba, cnt, (void *)buf, 1); }
static const struct block_ops ahci_ops = {.read = ahci_read, .write = ahci_write};

static void probe_port(volatile struct hba_port *p) {
    if ((p->ssts & 15) != 3 || p->sig != 0x101u) return;
    u8 *raw = kmalloc(73728);
    struct ahci_dev *ad = kmalloc(sizeof *ad);
    if (!raw || !ad) {
        kfree(raw);
        kfree(ad);
        return;
    }
    usize base = ((usize)raw + 1023) & ~1023ULL;
    memset((void *)base, 0, 2048);
    *ad = (struct ahci_dev){p, (void *)base, (void *)(base + 1280), (u8 *)(base + 4096)};

    p->cmd &= ~17u;
    for (u32 t = 0; t < TMO && (p->cmd & 0xC000u); t++);
    u64 cpa = base, fpa = base + 1024, tpa = base + 1280;
    p->clb = (u32)cpa;
    p->clbu = (u32)(cpa >> 32);
    p->fb = (u32)fpa;
    p->fbu = (u32)(fpa >> 32);
    ad->clb[0].ctba = (u32)tpa;
    ad->clb[0].ctbau = (u32)(tpa >> 32);
    p->serr = p->is = (u32)-1;
    for (u32 t = 0; t < TMO && (p->cmd & 0x8000u); t++);
    p->cmd |= 17u;

    u16 *id = (u16 *)ad->dma;
    if (ahci_cmd(ad, 0xEC, 0, 0, 512, 0)) goto fail;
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
    kfree(raw);
    kfree(ad);
}

void ahci_init(void) {
    for (u32 d = 0; d < 65536; d++) {
        u8 b = d >> 8, s = (d >> 3) & 31, f = d & 7;
        if (!f && (u16)pci(b, s, 0, 0, 0, 0) == 0xFFFF) {
            d |= 7;
            continue;
        }
        if ((u16)pci(b, s, f, 0, 0, 0) == 0xFFFF || (pci(b, s, f, 8, 0, 0) >> 8) != 0x010601u) continue;
        pci(b, s, f, 4, (pci(b, s, f, 4, 0, 0) | 6u) & ~1024u, 1);
        u64 abar = pci(b, s, f, 0x24, 0, 0) & ~15ULL;
        if (!abar) continue;
        map_mmio_2m(abar);
        volatile struct hba_mem *hba = (void *)(usize)abar;
        hba->ghc |= 1u << 31;
        for (u32 i = 0, pi = hba->pi; i < 32; i++)
            if (pi & (1u << i)) probe_port(&hba->ports[i]);
    }
}