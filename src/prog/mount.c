#include "ulib.h"
int main(int argc, char **argv) {
    if (argc == 1) {
        int fd = open("/proc/mounts", O_RDONLY);
        if (fd < 0) return die(1, "mount: cannot read /proc/mounts\n");
        long r = copyfd(fd, 1);
        close(fd);
        return r < 0 ? die(1, "mount: read error\n") : 0;
    }
    const char *type = "slabfs";
    int flags = 0, i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        if (!strcmp(argv[i], "-t")) {
            if (++i >= argc) return die(2, "usage: mount [-t type] [-o ro|rw] source target\n");
            type = argv[i];
            continue;
        }
        if (!strcmp(argv[i], "-o")) {
            if (++i >= argc) return die(2, "usage: mount [-t type] [-o ro|rw] source target\n");
            if (!strcmp(argv[i], "ro")) flags |= MNT_RDONLY;
            else if (!strcmp(argv[i], "rw")) flags &= ~MNT_RDONLY;
            else return die(2, "mount: supported options: ro,rw\n");
            continue;
        }
        return die(2, "usage: mount [-t type] [-o ro|rw] source target\n");
    }
    if (argc - i != 2) return die(2, "usage: mount [-t type] [-o ro|rw] source target\n");
    int r = mountfs(argv[i], argv[i + 1], type, flags);
    if (r) {
        errfile("mount", argv[i + 1], r);
        return 1;
    }
    return 0;
}
