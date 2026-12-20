#include "ulib.h"
static int width(long v) {
    unsigned long n = v < 0 ? (unsigned long)(-(v + 1)) + 1 : (unsigned long)v;
    int w = v < 0;
    do w++;
    while (n /= 10);
    return w;
}
int main(int argc, char **argv) {
    const char *sep = "\n";
    int pad = 0, i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        if ((unsigned)(argv[i][1] - '0') < 10) break;
        for (char *p = argv[i++] + 1; *p; p++)
            if (*p == 'w') pad = 1;
            else if (*p == 's') {
                sep = p[1] ? p + 1 : i < argc ? argv[i++] : 0;
                if (!sep) return die(2, "usage: seq [-w] [-s separator] [first [increment]] last\n");
                break;
            } else return die(2, "usage: seq [-w] [-s separator] [first [increment]] last\n");
    }
    int n = argc - i;
    long a = 1, d = 1, b = 1;
    if (n == 1   ? !parse_long(argv[i], &b)
        : n == 2 ? (!parse_long(argv[i], &a) || !parse_long(argv[i + 1], &b))
        : n == 3 ? (!parse_long(argv[i], &a) || !parse_long(argv[i + 1], &d) || !parse_long(argv[i + 2], &b))
                 : 1)
        return die(2, "usage: seq [-w] [-s separator] [first [increment]] last\n");
    if (!d) return die(2, "seq: zero increment\n");
    int w = pad ? (width(a) > width(b) ? width(a) : width(b)) : 0, first = 1;
    long max = (long)(~0UL >> 1), min = -max - 1;
    for (long v = a; d > 0 ? v <= b : v >= b;) {
        if (!first) printf("%s", sep);
        if (pad) {
            unsigned long u = v < 0 ? (unsigned long)(-(v + 1)) + 1 : (unsigned long)v;
            if (v < 0) putchar('-');
            for (int z = width(v); z < w; z++) putchar('0');
            printf("%lu", u);
        } else printf("%ld", v);
        first = 0;
        if ((d > 0 && v > max - d) || (d < 0 && v < min - d)) break;
        long next = v + d;
        if (d > 0 ? next > b : next < b) break;
        v = next;
    }
    if (!first) putchar('\n');
    return 0;
}
