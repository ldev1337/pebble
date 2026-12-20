#include "kernel.h"

struct block_dev *block_devs;
int block_ndevs;
static int block_cap;

int block_register(const char *model, u64 sectors, u32 sector_size, const struct block_ops *ops, void *ctx) {
    if (!ops || !ops->read || !sectors) return E_INVAL;
    if (block_ndevs == block_cap) {
        int ncap = block_cap ? block_cap * 2 : 4;
        struct block_dev *nd = krealloc(block_devs, (usize)ncap * sizeof *nd);
        if (!nd) return E_NOMEM;
        block_devs = nd;
        block_cap = ncap;
    }
    struct block_dev *bd = &block_devs[block_ndevs];
    memset(bd, 0, sizeof *bd);
    strlcpy(bd->model, model && *model ? model : "unknown", sizeof bd->model);
    bd->sectors = sectors;
    bd->sector_size = sector_size ? sector_size : 512;
    bd->ops = ops;
    bd->ctx = ctx;
    return block_ndevs++;
}

int block_read(int dev, u64 lba, u32 count, void *buf) {
    if ((unsigned)dev >= (unsigned)block_ndevs) return E_NOENT;
    if (!count) return 0;
    struct block_dev *bd = &block_devs[dev];
    if (!buf || lba >= bd->sectors || count > bd->sectors - lba) return E_INVAL;
    return bd->ops->read(bd->ctx, lba, count, buf);
}

int block_write(int dev, u64 lba, u32 count, const void *buf) {
    if ((unsigned)dev >= (unsigned)block_ndevs) return E_NOENT;
    if (!count) return 0;
    struct block_dev *bd = &block_devs[dev];
    if (!bd->ops->write) return E_ROFS;
    if (!buf || lba >= bd->sectors || count > bd->sectors - lba) return E_INVAL;
    return bd->ops->write(bd->ctx, lba, count, buf);
}

void ata_init(void);
void ahci_init(void);

int block_init(void) {
    ata_init();
    ahci_init();
    /* Future storage controllers register themselves the exact same way:
     * nvme_init();
     */
    return block_ndevs ? 0 : -1;
}