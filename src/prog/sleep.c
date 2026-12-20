#include "ulib.h"
static int duration(const char *s, unsigned long *ms) {
    if (*s == '+') s++;
    if ((unsigned)(*s - '0') >= 10) return 0;
    unsigned long sec = 0, frac = 0;
    while ((unsigned)(*s - '0') < 10) {
        unsigned d = *s++ - '0';
        if (sec > (~0UL - d) / 10) return 0;
        sec = sec * 10 + d;
    }
    if (*s == '.') {
        s++;
        int k = 0;
        while ((unsigned)(*s - '0') < 10) {
            if (k < 3) frac = frac * 10 + (*s - '0');
            s++;
            k++;
        }
        while (k++ < 3) frac *= 10;
    }
    unsigned long mul = *s ? *s == 's' ? 1 : *s == 'm' ? 60 : *s == 'h' ? 3600 : *s == 'd' ? 86400 : 0 : 1;
    if ((*s && s[1]) || !mul) return 0;
    if (sec > (~0UL - frac) / 1000) return 0;
    unsigned long v = sec * 1000 + frac;
    if (v > ~0UL / mul) return 0;
    *ms = v * mul;
    return 1;
}
int main(int argc, char **argv) {
    int i = 1;
    if (i < argc && !strcmp(argv[i], "--")) i++;
    if (i == argc) return die(2, "usage: sleep seconds[.frac][smhd] ...\n");
    unsigned long total = 0;
    for (; i < argc; i++) {
        unsigned long v;
        if (!duration(argv[i], &v) || v > ~0UL - total) return die(2, "sleep: invalid time interval\n");
        total += v;
    }
    if (total > (~(u64)0) / 1000000ULL) return die(2, "sleep: interval out of range\n");
    if (total) nanosleep(MSEC(total), 0);
    return 0;
}
