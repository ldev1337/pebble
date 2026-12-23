#include "slabutil.h"
int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) return die(2, "usage: mkfs.slabfs device [label]\n");
    const char *path = argv[1], *label = argc == 3 ? argv[2] : "PEBBLE";
    if (strlen(label) >= 16) return die(2, "mkfs.slabfs: label too long (max 15)\n");
    struct kstat st;
    if (slab_check_device("mkfs.slabfs", path, &st)) return 1;
    u32 total = st.size / 512, slots = 512, table_secs = slots * SLAB_ENT_SIZE / 512, data = (SLAB_TABLE_LBA + table_secs + 7) & ~7u;
    if (total <= data + 8) return die(1, "mkfs.slabfs: insufficient device space\n");
    int fd = open(path, O_WRONLY);
    if (fd < 0) {
        errfile("mkfs.slabfs", path, fd);
        return 1;
    }
    struct slab_super sb;
    memset(&sb, 0, sizeof sb);
    sb.magic = SLAB_MAGIC;
    sb.version = SLAB_VERSION;
    sb.kernel_lba = SLAB_KERNEL_LBA;
    sb.table_lba = SLAB_TABLE_LBA;
    sb.table_slots = slots;
    sb.data_lba = data;
    sb.total_sectors = total;
    sb.free_lba = data;
    sb.next_ino = 2;
    memcpy(sb.label, label, strlen(label));
    u8 zero[512] = {0};
    if (lseek(fd, (long)SLAB_TABLE_LBA * 512, KSEEK_SET) < 0) {
        close(fd);
        return die(1, "mkfs.slabfs: seek failed\n");
    }
    for (u32 n = 0; n < table_secs; n++)
        if (writeall(fd, zero, sizeof zero) < 0) {
            close(fd);
            return die(1, "mkfs.slabfs: table write failed\n");
        }
    u8 sec[512];
    memset(sec, 0, sizeof sec);
    memcpy(sec, &sb, sizeof sb);
    if (lseek(fd, (long)SLAB_SB_LBA * 512, KSEEK_SET) < 0 || writeall(fd, sec, sizeof sec) < 0) {
        close(fd);
        return die(1, "mkfs.slabfs: superblock write failed\n");
    }
    if (close(fd) < 0) return die(1, "mkfs.slabfs: close failed\n");
    printf("mkfs.slabfs: formatted %s: %u sectors, %u table slots, data@%u\n", path, total, slots, data);
    return 0;
}
