#include "ulib.h"

int main(int argc, char **argv) {
    unsigned long a = 0, v = 0, cnt = 1;
    int w = 1, has_w = 0, verb = 0, i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i++] + 1; *p; p++) {
            if (*p == 'b') {
                w = 1;
                has_w = 1;
            } else if (*p == 'h') {
                w = 2;
                has_w = 1;
            } else if (*p == 'w') {
                w = 4;
                has_w = 1;
            } else if (*p == 'q') {
                w = 8;
                has_w = 1;
            } else if (*p == 'v') verb = 1;
            else if (*p == 'n') {
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                if (!parse_num(arg, 10, 1, 1, &cnt) || !cnt) return die(2, "poke: invalid count\n");
                break;
            } else return die(2, "usage: poke [-bhwqv] [-n count] addr value [1|2|4|8]\n");
        }
    }

    int rem = argc - i;
    if (rem < 2 || rem > (has_w ? 2 : 3)) return die(2, "usage: poke [-bhwqv] [-n count] addr value [1|2|4|8]\n");
    if (!parse_ulong(argv[i], 16, &a)) return die(2, "poke: invalid address\n");
    if (!parse_ulong(argv[i + 1], 16, &v)) return die(2, "poke: invalid value\n");
    if (rem == 3) {
        unsigned long sz = 0;
        if (!parse_ulong(argv[i + 2], 10, &sz) || (sz != 1 && sz != 2 && sz != 4 && sz != 8))
            return die(2, "poke: size must be 1, 2, 4, or 8\n");
        w = (int)sz;
    }

    if ((w == 1 && v > 0xffUL) || (w == 2 && v > 0xffffUL) || (w == 4 && v > 0xffffffffUL))
        return die(2, "poke: value out of range\n");
    if (w > 1 && (a & (unsigned long)(w - 1))) return die(2, "poke: unaligned address\n");
    if (cnt > 0x40000000UL / (unsigned long)w) return die(1, "poke: address outside identity-mapped 1 GiB\n");

    unsigned long bytes = cnt * (unsigned long)w;
    if (a >= 0x40000000UL || bytes > 0x40000000UL - a) return die(1, "poke: address outside identity-mapped 1 GiB\n");

    int mismatch = 0;
    for (unsigned long o = 0; o < bytes; o += (unsigned long)w) {
        unsigned long p = a + o, rb = 0;
        if (w == 1) {
            *(volatile unsigned char *)p = (unsigned char)v;
            if (verb) rb = *(volatile unsigned char *)p;
        } else if (w == 2) {
            *(volatile unsigned short *)p = (unsigned short)v;
            if (verb) rb = *(volatile unsigned short *)p;
        } else if (w == 4) {
            *(volatile unsigned int *)p = (unsigned int)v;
            if (verb) rb = *(volatile unsigned int *)p;
        } else {
            *(volatile unsigned long *)p = v;
            if (verb) rb = *(volatile unsigned long *)p;
        }
        if (verb && rb != v) mismatch = 1;
    }

    if (cnt == 1) printf("[%08lx] <- 0x%0*lx (%d bytes)\n", a, w * 2, v, w);
    else printf("[%08lx..%08lx] <- 0x%0*lx (%lu x %d bytes)\n", a, a + bytes - 1, w * 2, v, cnt, w);

    if (mismatch) return die(1, "poke: verify failed\n");
    return 0;
}