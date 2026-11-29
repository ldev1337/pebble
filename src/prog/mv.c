#include "ulib.h"
int main(int argc, char **argv){
    if (argc != 3) { puts("usage: mv src dst\n"); return 1; }
    int in = k->open(argv[1], O_RDONLY); if (in < 0) { printf("mv: %s: %s\n", argv[1], k->strerror(in)); return 1; }
    int out = k->open(argv[2], O_WRONLY | O_CREAT | O_TRUNC); if (out < 0) { printf("mv: %s: %s\n", argv[2], k->strerror(out)); return 1; }
    char buf[1024]; long n;
    while ((n = k->read(in, buf, sizeof buf)) > 0) if (k->write(out, buf, n) != n) { puts("mv: write failed\n"); return 1; }
    k->close(in); k->close(out);
    int r = k->unlink(argv[1]); if (r) { printf("mv: unlink: %s\n", k->strerror(r)); return 1; }
    return 0;
}
