#include "ulib.h"
int main(int argc, char **argv) {
    if (argc != 2) return die(2, "usage: umount directory\n");
    int r = umountfs(argv[1]);
    if (r) {
        errfile("umount", argv[1], r);
        return 1;
    }
    return 0;
}
