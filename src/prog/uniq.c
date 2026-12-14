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
    a = skip(a); b = skip(b);
    for (int k = 0; wmax < 0 || k < wmax; k++, a++, b++) {
        if (!*a || !*b) return *a == *b;
        int x = (unsigned)(*a - 'A') < 26 ? *a + 32 : *a;
        int y = (unsigned)(*b - 'A') < 26 ? *b + 32 : *b;
        if ((ic ? x : *a) != (ic ? y : *b)) return 0;
    }
    return 1;
}
static void out_line(int fd, int c, long n, const char *s) {
    if (c) {
        char nb[24]; itoa(n, nb, sizeof nb);
        int pad = 7 - (int)strlen(nb);
        while (pad-- > 0) write(fd, " ", 1);
        write(fd, nb, strlen(nb));
        write(fd, " ", 1);
    }
    write(fd, s, strlen(s));
    write(fd, zterm ? "" : "\n", 1);
}
int main(int argc, char **argv) {
    int c = 0, d = 0, D = 0, u = 0, i = 1;
    for (; i < argc && ((argv[i][0] == '-' && argv[i][1]) || (argv[i][0] == '+' && (unsigned)(argv[i][1] - '0') < 10)); i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        char *p = argv[i];
        if (*p == '+') { cskip = atoi(p + 1); continue; }
        if ((unsigned)(p[1] - '0') < 10) { fskip = atoi(p + 1); continue; }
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
                if (!arg || (unsigned)(*arg - '0') >= 10) { puts("uniq: invalid count\n"); return 2; }
                int v = atoi(arg);
                if (op == 'f') fskip = v; else if (op == 's') cskip = v; else wmax = v;
                break;
            } else { puts("usage: uniq [-cdDuiz] [-f N] [-s N] [-w N] [in [out]]\n"); return 2; }
        }
    }
    if (argc - i > 2) { puts("usage: uniq [-cdDuiz] [-f N] [-s N] [-w N] [in [out]]\n"); return 2; }
    if (D && (c || u)) { puts("uniq: -D is mutually exclusive with -c and -u\n"); return 2; }
    usize len = 0;
    char *b = (i < argc && strcmp(argv[i], "-")) ? slurp(argv[i], &len) : readfd(0, &len);
    if (!b) { puts("uniq: cannot read input\n"); return 1; }
    int ofd = 1;
    if (i + 1 < argc && strcmp(argv[i + 1], "-")) {
        ofd = open(argv[i + 1], O_WRONLY | O_CREAT | O_TRUNC);
        if (ofd < 0) { puts("uniq: cannot open output\n"); free(b); return 1; }
    }
    char sep = zterm ? 0 : '\n', *p = b, *end = b + len, *prev = 0;
    long n = 0;
    while (p < end) {
        char *line = p;
        while (p < end && *p != sep) p++;
        if (p < end) *p++ = 0;
        if (prev && same(prev, line)) {
            n++;
            if (D) {
                if (n == 2) out_line(ofd, 0, 0, prev);
                out_line(ofd, 0, 0, line);
            }
        } else {
            if (prev && !D && (!d || n > 1) && (!u || n == 1)) out_line(ofd, c, n, prev);
            prev = line; n = 1;
        }
    }
    if (prev && !D && (!d || n > 1) && (!u || n == 1)) out_line(ofd, c, n, prev);
    if (ofd != 1) close(ofd);
    free(b);
    return 0;
}
