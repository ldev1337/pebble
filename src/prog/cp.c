#include "ulib.h"
int main(i32 argc, char **argv){
    if (argc != 3) { puts("usage: cp src dst\n"); return 1; }
    i32 in = open(argv[1], O_RDONLY); if (in < 0) { printf("cp: %s: %s\n", argv[1], strerror(in)); return 1; }
    i32 out = open(argv[2], O_WRONLY | O_CREAT | O_TRUNC); if (out < 0) { printf("cp: %s: %s\n", argv[2], strerror(out)); return 1; }
    char buf[1024]; i64 n, total = 0;
    while ((n = read(in, buf, sizeof buf)) > 0) { if (write(out, buf, n) != n) { puts("cp: write failed\n"); return 1; } total += n; }
    close(in); close(out); return 0;
}
