#include "ulib.h"
int main(i32 argc, char **argv){
    if (argc < 2) { puts("usage: hexdump file [maxbytes]\n"); return 1; }
    i64 max = argc > 2 ? atoi(argv[2]) : 256;
    i32 fd = open(argv[1], O_RDONLY);
    if (fd < 0) { printf("hexdump: %s: %s\n", argv[1], strerror(fd)); return 1; }
    u8 b[16]; i64 off = 0, n;
    while (off < max && (n = read(fd, b, 16)) > 0) {
        printf("%08lx  ", off);
        for (i32 i = 0; i < 16; i++) { if (i < n) printf("%02x ", b[i]); else puts("   "); if (i == 7) putchar(' '); }
        putchar('|'); for (i32 i = 0; i < n; i++) putchar(b[i] >= 32 && b[i] < 127 ? b[i] : '.'); puts("|\n");
        off += n;
    }
    close(fd); return 0;
}
