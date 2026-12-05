#include "ulib.h"
int main(i32 argc, char **argv){
    if (argc != 3) { puts("usage: mv src dst\n"); return 1; }
    i32 in = open(argv[1], O_RDONLY); if (in < 0) { printf("mv: %s: %s\n", argv[1], strerror(in)); return 1; }
    i32 out = open(argv[2], O_WRONLY | O_CREAT | O_TRUNC); if (out < 0) { printf("mv: %s: %s\n", argv[2], strerror(out)); return 1; }
    char buf[1024]; i64 n;
    while ((n = read(in, buf, sizeof buf)) > 0) if (write(out, buf, n) != n) { puts("mv: write failed\n"); return 1; }
    close(in); close(out);
    i32 r = unlink(argv[1]); if (r) { printf("mv: unlink: %s\n", strerror(r)); return 1; }
    return 0;
}
