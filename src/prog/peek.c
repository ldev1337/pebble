#include "ulib.h"

static void dump(unsigned long a, const unsigned char *b, int n, int w) {
    printf("%08lx  ", a);
    if (w == 1) {
        for (int i = 0; i < 16; i++) {
            if (i < n) printf("%02x ", b[i]);
            else printf("   ");
            if (i == 7) putchar(' ');
        }
        putchar('|');
        for (int i = 0; i < n; i++) putchar(b[i] >= 32 && b[i] < 127 ? b[i] : '.');
        putchar('|');
    } else {
        for (int i = 0; i < n; i += w) {
            if (w == 2) printf("%04x ", *(const unsigned short *)(b + i));
            else if (w == 4) printf("%08x ", *(const unsigned int *)(b + i));
            else printf("%016lx ", *(const unsigned long *)(b + i));
        }
    }
    printf("\n");
}

int main(int argc, char **argv) {
    unsigned long a = 0, n = 64;
    int w = 1, verb = 0, has_n = 0, i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i++] + 1; *p; p++) {
            if (*p == 'C') w = 1;
            else if (*p == 'b') w = 1;
            else if (*p == 'h') w = 2;
            else if (*p == 'w') w = 4;
            else if (*p == 'q') w = 8;
            else if (*p == 'v') verb = 1;
            else if (*p == 'n') {
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                if (!parse_num(arg, 10, 1, 1, &n)) return die(2, "peek: invalid length\n");
                has_n = 1;
                break;
            } else return die(2, "usage: peek [-Cbhwqv] [-n len] addr [len]\n");
        }
    }

    int rem = argc - i;
    if (rem < 1 || rem > (has_n ? 1 : 2)) return die(2, "usage: peek [-Cbhwqv] [-n len] addr [len]\n");
    if (!parse_ulong(argv[i], 16, &a)) return die(2, "peek: invalid address\n");
    if (rem == 2 && !parse_num(argv[i + 1], 10, 1, 1, &n)) return die(2, "peek: invalid length\n");
    if (w > 1 && ((a & (unsigned long)(w - 1)) || (n & (unsigned long)(w - 1))))
        return die(2, "peek: unaligned address or length\n");
    if (a >= 0x40000000UL || n > 0x40000000UL - a) return die(1, "peek: address outside identity-mapped 1 GiB\n");

    unsigned char row[16], prev[16];
    int has_prev = 0, star = 0;
    for (unsigned long o = 0; o < n; o += 16) {
        int m = (n - o < 16) ? (int)(n - o) : 16;
        for (int j = 0; j < m; j += w) {
            unsigned long p = a + o + (unsigned long)j;
            if (w == 1) row[j] = *(volatile unsigned char *)p;
            else if (w == 2) *(unsigned short *)(row + j) = *(volatile unsigned short *)p;
            else if (w == 4) *(unsigned int *)(row + j) = *(volatile unsigned int *)p;
            else *(unsigned long *)(row + j) = *(volatile unsigned long *)p;
        }
        if (!verb && m == 16 && has_prev && !memcmp(row, prev, 16)) {
            if (!star) {
                printf("*\n");
                star = 1;
            }
        } else {
            dump(a + o, row, m, w);
            if (m == 16) {
                memcpy(prev, row, 16);
                has_prev = 1;
            }
            star = 0;
        }
    }
    if (n) printf("%08lx\n", a + n);
    return 0;
}