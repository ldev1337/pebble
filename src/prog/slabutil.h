#ifndef SLABUTIL_H
#define SLABUTIL_H
#include "ulib.h"
#include <pebble/slab.h>
static inline int slab_disk_path(const char *p) {
    if (strncmp(p, "/dev/disk", 9)) return 0;
    p += 9;
    if (!*p) return 0;
    for (; *p; p++)
        if (*p < '0' || *p > '9') return 0;
    return 1;
}
static inline int slab_disk_mounted(const char *dev) {
    char *list = slurp("/proc/mounts", 0);
    if (!list) return -1;
    char needle[64];
    strlcpy(needle, dev, sizeof needle);
    append(needle, sizeof needle, " ");
    int r = strstr(list, needle) != 0;
    free(list);
    return r;
}
static inline int slab_check_device(const char *cmd, const char *path, struct kstat *st) {
    if (!slab_disk_path(path)) return die(2, "expected a raw /dev/diskN device\n");
    int m = slab_disk_mounted(path);
    if (m < 0) return die(1, "cannot read /proc/mounts\n");
    if (m) return die(1, "refusing to operate on a mounted device\n");
    int r = stat(path, st);
    if (r) {
        errfile(cmd, path, r);
        return 1;
    }
    if (st->type != KT_FILE || st->size / 512 < 1160) return die(1, "device is too small\n");
    return 0;
}
static inline int slab_read_exact(int fd, void *buf, usize n) {
    u8 *p = buf;
    usize done = 0;
    while (done < n) {
        long r = read(fd, p + done, n - done);
        if (r <= 0) return r < 0 ? (int)r : E_IO;
        done += (usize)r;
    }
    return 0;
}
#endif
