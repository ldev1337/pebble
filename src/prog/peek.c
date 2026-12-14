#include "ulib.h"

static int die(const char *s, int rc) { write(2, s, strlen(s)); return rc; }

static int pnum(const char *s, int base, unsigned long *out) {
    if (!s || !*s) return 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    unsigned long v = 0;
    int ok = 0;
    while (*s) {
        unsigned d = (unsigned)(*s - '0');
        if (d >= 10 && base == 16) {
            if (*s >= 'a' && *s <= 'f') d = (unsigned)(*s - 'a' + 10);
            else if (*s >= 'A' && *s <= 'F') d = (unsigned)(*s - 'A' + 10);
        }
        if (d >= (unsigned)base) break;
        ok = 1;
        v = v * (unsigned long)base + d;
        s++;
    }
    if (!ok) return 0;
    if (*s) {
        if (s[1] || base == 16) return 0;
        if (*s == 'b') v *= 512UL;
        else if (*s == 'k' || *s == 'K') v *= 1024UL;
        else if (*s == 'm' || *s == 'M') v *= 1048576UL;
        else return 0;
    }
    *out = v;
    return 1;
}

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
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i++] + 1; *p; p++) {
            if (*p == 'C') w = 1;
            else if (*p == 'b') w = 1;
            else if (*p == 'h') w = 2;
            else if (*p == 'w') w = 4;
            else if (*p == 'q') w = 8;
            else if (*p == 'v') verb = 1;
            else if (*p == 'n') {
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                if (!pnum(arg, 10, &n)) return die("peek: invalid length\n", 2);
                has_n = 1;
                break;
            } else return die("usage: peek [-Cbhwqv] [-n len] addr [len]\n", 2);
        }
    }

    int rem = argc - i;
    if (rem < 1 || rem > (has_n ? 1 : 2))
        return die("usage: peek [-Cbhwqv] [-n len] addr [len]\n", 2);
    if (!pnum(argv[i], 16, &a))
        return die("peek: invalid address\n", 2);
    if (rem == 2 && !pnum(argv[i + 1], 10, &n))
        return die("peek: invalid length\n", 2);
    if (w > 1 && ((a & (unsigned long)(w - 1)) || (n & (unsigned long)(w - 1))))
        return die("peek: unaligned address or length\n", 2);
    if (a >= 0x40000000UL || n > 0x40000000UL - a)
        return die("peek: address outside identity-mapped 1 GiB\n", 1);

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
            if (!star) { printf("*\n"); star = 1; }
        } else {
            dump(a + o, row, m, w);
            if (m == 16) { memcpy(prev, row, 16); has_prev = 1; }
            star = 0;
        }
    }
    if (n) printf("%08lx\n", a + n);
    return 0;
}