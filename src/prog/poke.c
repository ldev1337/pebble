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

int main(int argc, char **argv) {
    unsigned long a = 0, v = 0, cnt = 1;
    int w = 1, has_w = 0, verb = 0, i = 1;

    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i++] + 1; *p; p++) {
            if (*p == 'b') { w = 1; has_w = 1; }
            else if (*p == 'h') { w = 2; has_w = 1; }
            else if (*p == 'w') { w = 4; has_w = 1; }
            else if (*p == 'q') { w = 8; has_w = 1; }
            else if (*p == 'v') verb = 1;
            else if (*p == 'n') {
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                if (!pnum(arg, 10, &cnt) || !cnt) return die("poke: invalid count\n", 2);
                break;
            } else return die("usage: poke [-bhwqv] [-n count] addr value [1|2|4|8]\n", 2);
        }
    }

    int rem = argc - i;
    if (rem < 2 || rem > (has_w ? 2 : 3))
        return die("usage: poke [-bhwqv] [-n count] addr value [1|2|4|8]\n", 2);
    if (!pnum(argv[i], 16, &a))
        return die("poke: invalid address\n", 2);
    if (!pnum(argv[i + 1], 16, &v))
        return die("poke: invalid value\n", 2);
    if (rem == 3) {
        unsigned long sz = 0;
        if (!pnum(argv[i + 2], 10, &sz) || (sz != 1 && sz != 2 && sz != 4 && sz != 8))
            return die("poke: size must be 1, 2, 4, or 8\n", 2);
        w = (int)sz;
    }

    if ((w == 1 && v > 0xffUL) || (w == 2 && v > 0xffffUL) || (w == 4 && v > 0xffffffffUL))
        return die("poke: value out of range\n", 2);
    if (w > 1 && (a & (unsigned long)(w - 1)))
        return die("poke: unaligned address\n", 2);
    if (cnt > 0x40000000UL / (unsigned long)w)
        return die("poke: address outside identity-mapped 1 GiB\n", 1);

    unsigned long bytes = cnt * (unsigned long)w;
    if (a >= 0x40000000UL || bytes > 0x40000000UL - a)
        return die("poke: address outside identity-mapped 1 GiB\n", 1);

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

    if (mismatch) return die("poke: verify failed\n", 1);
    return 0;
}