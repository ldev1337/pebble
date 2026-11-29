#include "ulib.h"
int main(int argc, char **argv){
    if (argc < 2) { puts("usage: hexdump file [maxbytes]\n"); return 1; }
    long max = argc > 2 ? u_atoi(argv[2]) : 256;
    int fd = k->open(argv[1], O_RDONLY);
    if (fd < 0) { printf("hexdump: %s: %s\n", argv[1], k->strerror(fd)); return 1; }
    unsigned char b[16]; long off = 0, n;
    while (off < max && (n = k->read(fd, b, 16)) > 0) {
        printf("%08lx  ", off);
        for (int i = 0; i < 16; i++) { if (i < n) printf("%02x ", b[i]); else puts("   "); if (i == 7) putchar(' '); }
        putchar('|'); for (int i = 0; i < n; i++) putchar(b[i] >= 32 && b[i] < 127 ? b[i] : '.'); puts("|\n");
        off += n;
    }
    k->close(fd); return 0;
}
