#include "ulib.h"
int main(int argc, char **argv) {
    int nocreate = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'c') nocreate = 1;
            else return die(2, "usage: touch [-c] [--] file... (timestamp updates are not available)\n");
    }
    if (i == argc) return die(2, "usage: touch [-c] [--] file...\n");
    for (; i < argc; i++) {
        struct vnode v;
        const char *fn = argv[i];
        int st = vfs_stat(fn, &v);
        if (!st) {
            static const char m[] = "touch: timestamp updates are unavailable\n";
            writeall(2, m, sizeof m - 1);
            rc = 1;
            continue;
        }
        if (nocreate && st == E_NOENT) continue;
        if (st != E_NOENT) {
            errfile("touch", fn, st);
            rc = 1;
            continue;
        }
        int fd = open(fn, O_WRONLY | O_CREAT);
        if (fd < 0) {
            errfile("touch", fn, fd);
            rc = 1;
        } else if (close(fd) < 0) {
            errfile("touch", fn, E_IO);
            rc = 1;
        }
    }
    return rc;
}
