#include "ulib.h"
static int die(const char *s) { write(2, s, strlen(s)); return 2; }
static int pnum(const char *s, long *o) {
    if (!s || !*s) return 0;
    int neg = (*s == '-');
    if (*s == '-' || *s == '+') s++;
    if ((unsigned)(*s - '0') >= 10) return 0;
    unsigned long v = 0;
    while ((unsigned)(*s - '0') < 10) v = v * 10 + (unsigned)(*s++ - '0');
    if (*s) return 0;
    *o = neg ? -(long)v : (long)v;
    return 1;
}
static int wid(long v) {
    int w = v < 0;
    unsigned long u = v < 0 ? (unsigned long)(-(v + 1)) + 1 : (unsigned long)v;
    do w++; while (u /= 10);
    return w;
}
int main(int argc, char **argv) {
    const char *sep = "\n";
    int ew = 0, i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        if ((unsigned)(argv[i][1] - '0') < 10) break;
        for (char *p = argv[i++] + 1; *p; p++)
            if (*p == 'w') ew = 1;
            else if (*p == 's') { if (!(sep = p[1] ? p + 1 : (i < argc ? argv[i++] : 0))) return die("usage: seq [-w] [-s sep] [first [incr]] last\n"); break; }
            else return die("usage: seq [-w] [-s sep] [first [incr]] last\n");
    }
    int r = argc - i;
    long a = 1, d = 1, b = 1;
    if (r == 1 ? !pnum(argv[i], &b) : r == 2 ? (!pnum(argv[i], &a) || !pnum(argv[i + 1], &b)) : r == 3 ? (!pnum(argv[i], &a) || !pnum(argv[i + 1], &d) || !pnum(argv[i + 2], &b)) : 1)
        return die("usage: seq [-w] [-s sep] [first [incr]] last\n");
    if (!d) return die("seq: zero increment\n");
    int w = ew ? (wid(a) > wid(b) ? wid(a) : wid(b)) : 0, p = 0;
    for (long c = a; d > 0 ? c <= b : c >= b; c += d) {
        if (p) printf("%s", sep);
        if (ew) {
            unsigned long u = c < 0 ? (unsigned long)(-(c + 1)) + 1 : (unsigned long)c;
            if (c < 0) printf("-");
            for (int z = wid(c); z < w; z++) printf("0");
            printf("%lu", u);
        } else printf("%ld", c);
        p = 1;
        if ((d > 0 && c > b - d) || (d < 0 && c < b - d)) break;
    }
    if (p) printf("\n");
    return 0;
}