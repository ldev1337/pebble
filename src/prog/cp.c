#include "ulib.h"
int main(int argc, char **argv){
    if (argc != 3) { puts("usage: cp src dst\n"); return 1; }
    int in = k->open(argv[1], O_RDONLY); if (in < 0) { printf("cp: %s: %s\n", argv[1], k->strerror(in)); return 1; }
    int out = k->open(argv[2], O_WRONLY | O_CREAT | O_TRUNC); if (out < 0) { printf("cp: %s: %s\n", argv[2], k->strerror(out)); return 1; }
    char buf[1024]; long n, total = 0;
    while ((n = k->read(in, buf, sizeof buf)) > 0) { if (k->write(out, buf, n) != n) { puts("cp: write failed\n"); return 1; } total += n; }
    k->close(in); k->close(out); return 0;
}
