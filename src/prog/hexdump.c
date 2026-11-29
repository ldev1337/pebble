#include "ulib.h"
int main(int argc, char **argv){
    if (argc < 2) { puts("usage: hexdump file [maxbytes]\n"); return 1; }
    long max = 256; if (argc > 2) { max = 0; for (const char *p = argv[2]; *p >= '0' && *p <= '9'; p++) max = max * 10 + (*p - '0'); }
    int fd = k->open(argv[1], O_RDONLY);
    if (fd < 0) { printf("hexdump: cannot open %s\n", argv[1]); return 1; }
    unsigned char b[16]; long off = 0, n;
    while (off < max && (n = k->read(fd, b, 16)) > 0) {
        printf("%08lx  ", off);
        for (int i = 0; i < 16; i++) { if (i < n) printf("%02x ", b[i]); else puts("   "); if (i == 7) putchar(' '); }
        putchar('|'); for (int i = 0; i < n; i++) putchar(b[i] >= 32 && b[i] < 127 ? b[i] : '.'); puts("|\n");
        off += n;
    }
    k->close(fd);
    return 0;
}
