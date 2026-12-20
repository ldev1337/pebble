#include "ulib.h"
static int ic, fskip, cskip, wmax = -1, zterm;
static const char *skip(const char *s) {
    for (int f = 0; f < fskip && *s; f++) {
        while (*s == ' ' || *s == '\t') s++;
        while (*s && *s != ' ' && *s != '\t') s++;
    }
    for (int c = 0; c < cskip && *s; c++) s++;
    return s;
}
static int same(const char *a, const char *b) {
    a = skip(a);
    b = skip(b);
    for (int k = 0; wmax < 0 || k < wmax; k++, a++, b++) {
        if (!*a || !*b) return *a == *b;
        int x = (unsigned)(*a - 'A') < 26 ? *a + 32 : *a;
        int y = (unsigned)(*b - 'A') < 26 ? *b + 32 : *b;
        if ((ic ? x : *a) != (ic ? y : *b)) return 0;
    }
    return 1;
}
static int out_line(int fd, int c, long n, const char *s) {
    if (c) {
        char nb[24];
        itoa(n, nb, sizeof nb);
        int pad = 7 - (int)strlen(nb);
        while (pad-- > 0)
            if (writeall(fd, " ", 1) < 0) return 1;
        if (writeall(fd, nb, strlen(nb)) < 0 || writeall(fd, " ", 1) < 0) return 1;
    }
    if (writeall(fd, s, strlen(s)) < 0) return 1;
    return writeall(fd, zterm ? "\0" : "\n", 1) < 0;
}
int main(int argc, char **argv) {
    int c = 0, d = 0, D = 0, u = 0, i = 1;
    for (; i < argc && ((argv[i][0] == '-' && argv[i][1]) || (argv[i][0] == '+' && (unsigned)(argv[i][1] - '0') < 10));
         i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        char *p = argv[i];
        if (*p == '+') {
            unsigned long v;
            if (!parse_ulong(p + 1, 10, &v) || v > 2147483647UL) return die(2, "uniq: invalid count\n");
            cskip = (int)v;
            continue;
        }
        if ((unsigned)(p[1] - '0') < 10) {
            unsigned long v;
            if (!parse_ulong(p + 1, 10, &v) || v > 2147483647UL) return die(2, "uniq: invalid count\n");
            fskip = (int)v;
            continue;
        }
        for (p++; *p; p++) {
            if (*p == 'c') c = 1;
            else if (*p == 'd') d = 1;
            else if (*p == 'D') D = 1;
            else if (*p == 'u') u = 1;
            else if (*p == 'i') ic = 1;
            else if (*p == 'z') zterm = 1;
            else if (*p == 'f' || *p == 's' || *p == 'w') {
                char op = *p;
                const char *arg = p[1] ? p + 1 : (i + 1 < argc ? argv[++i] : 0);
                unsigned long x;
                if (!arg || !parse_ulong(arg, 10, &x) || x > 2147483647UL) return die(2, "uniq: invalid count\n");
                int v = (int)x;
                if (op == 'f') fskip = v;
                else if (op == 's') cskip = v;
                else wmax = v;
                break;
            } else return die(2, "usage: uniq [-cdDuiz] [-f N] [-s N] [-w N] [in [out]]\n");
        }
    }
    if (argc - i > 2) return die(2, "usage: uniq [-cdDuiz] [-f N] [-s N] [-w N] [in [out]]\n");
    if (D && (c || u)) return die(2, "uniq: -D is mutually exclusive with -c and -u\n");
    usize len = 0;
    char *b = (i < argc && strcmp(argv[i], "-")) ? slurp(argv[i], &len) : readfd(0, &len);
    if (!b) { return die(1, "uniq: cannot read input\n"); }
    int ofd = 1;
    if (i + 1 < argc && strcmp(argv[i + 1], "-")) {
        ofd = open(argv[i + 1], O_WRONLY | O_CREAT | O_TRUNC);
        if (ofd < 0) {
            errfile("uniq", argv[i + 1], ofd);
            free(b);
            return 1;
        }
    }
    char sep = zterm ? 0 : '\n', *p = b, *end = b + len, *prev = 0;
    long n = 0;
    int rc = 0;
    while (p < end) {
        char *line = p;
        while (p < end && *p != sep) p++;
        if (p < end) *p++ = 0;
        if (prev && same(prev, line)) {
            n++;
            if (D) {
                if (n == 2 && out_line(ofd, 0, 0, prev)) rc = 1;
                if (out_line(ofd, 0, 0, line)) rc = 1;
            }
        } else {
            if (prev && !D && (!d || n > 1) && (!u || n == 1) && out_line(ofd, c, n, prev)) rc = 1;
            prev = line;
            n = 1;
        }
    }
    if (prev && !D && (!d || n > 1) && (!u || n == 1) && out_line(ofd, c, n, prev)) rc = 1;
    if (ofd != 1 && close(ofd) < 0) rc = 1;
    free(b);
    return rc ? die(1, "uniq: write error\n") : 0;
}
