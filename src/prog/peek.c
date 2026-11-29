#include "ulib.h"
/* peek ADDR [LEN]  -- hex dump of memory (identity-mapped, first 1 GiB). Try: peek 0xb8000 64 (VGA), peek 0x10000 (kernel) */
int main(int argc, char **argv){
    if (argc < 2) { puts("usage: peek addr [len]   (hex addr; < 0x40000000)\n"); return 1; }
    unsigned long a = u_atoul(argv[1], 16), n = argc > 2 ? u_atoul(argv[2], 10) : 64;
    if (a + n > 0x40000000UL || a + n < a) { puts("peek: address outside the identity-mapped 1 GiB\n"); return 1; }
    for (unsigned long o = 0; o < n; o += 16) {
        printf("%08lx  ", a + o);
        for (int i = 0; i < 16; i++) { if (o + i < n) printf("%02x ", *(volatile unsigned char *)(a + o + i)); else puts("   "); if (i == 7) putchar(' '); }
        putchar('|'); for (int i = 0; i < 16 && o + i < n; i++) { unsigned char c = *(volatile unsigned char *)(a + o + i); putchar(c >= 32 && c < 127 ? c : '.'); } puts("|\n");
    }
    return 0;
}
