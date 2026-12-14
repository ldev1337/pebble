#include "ulib.h"
static int on, orev, ou, of, ob, oc;
static int die(const char *s) { write(2, s, strlen(s)); return 2; }
static const char *skipb(const char *s) { while (*s == ' ' || *s == '\t') s++; return s; }
static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static i64 pnum(const char *s) {
    s = skipb(s);
    int neg = (*s == '-');
    if (*s == '-' || *s == '+') s++;
    i64 v = 0;
    while ((unsigned)(*s - '0') < 10) v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}
static int cmp(const char *a, const char *b) {
    int r = 0;
    if (on) { i64 x = pnum(a), y = pnum(b); r = (x > y) - (x < y); }
    if (!r) {
        if (ob) { a = skipb(a); b = skipb(b); }
        if (of) {
            while (*a && *b && up(*a) == up(*b)) a++, b++;
            r = ((unsigned char)up(*a) > (unsigned char)up(*b)) - ((unsigned char)up(*a) < (unsigned char)up(*b));
        } else r = strcmp(a, b);
    }
    return orev ? -r : r;
}
static void shellsort(char **a, int n) {
    static const int ciura[] = {1, 4, 10, 23, 57, 132, 301, 701};
    int gaps[32], ng = 0, g = 701;
    for (int i = 0; i < 8 && ciura[i] < n; i++) gaps[ng++] = ciura[i];
    while ((g = (g * 9) >> 2) < n && ng < 32) gaps[ng++] = g;
    while (ng--) {
        g = gaps[ng];
        for (int i = g; i < n; i++) {
            char *t = a[i]; int j = i;
            for (; j >= g && cmp(a[j - g], t) > 0; j -= g) a[j] = a[j - g];
            a[j] = t;
        }
    }
}
int main(int argc, char **argv) {
    const char *out = 0; int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *f = argv[i] + 1; *f; f++)
            if (*f == 'r') orev = 1; else if (*f == 'n') on = 1; else if (*f == 'u') ou = 1;
            else if (*f == 'f') of = 1; else if (*f == 'b') ob = 1; else if (*f == 'c') oc = 1;
            else if (*f == 'o') { if (!(out = f[1] ? f + 1 : (i + 1 < argc ? argv[++i] : 0))) return die("usage: sort [-bcfinru] [-o file] [file ...]\n"); break; }
            else return die("usage: sort [-bcfinru] [-o file] [file ...]\n");
    }
    usize cap = 4096, len = 0; char *buf = malloc(cap);
    if (!buf) return 2;
    int nf = argc - i;
    for (int k = 0; k < (nf ? nf : 1); k++) {
        const char *fn = nf ? argv[i + k] : "-";
        int is_in = !strcmp(fn, "-"), fd = is_in ? 0 : open(fn, O_RDONLY);
        if (fd < 0) { free(buf); return die("sort: cannot open input\n"); }
        usize fl = 0; char *fb = readfd(fd, &fl);
        if (!is_in) close(fd);
        if (!fb) { free(buf); return 2; }
        int nl = fl && fb[fl - 1] != '\n';
        if (len + fl + (usize)nl + 1 > cap) {
            while (len + fl + (usize)nl + 1 > cap) cap *= 2;
            char *nb = malloc(cap);
            if (!nb) { free(fb); free(buf); return 2; }
            memcpy(nb, buf, len); free(buf); buf = nb;
        }
        memcpy(buf + len, fb, fl); len += fl;
        if (nl) buf[len++] = '\n';
        free(fb);
    }
    buf[len] = 0;
    int n = 0;
    for (usize x = 0; x < len; x++) if (buf[x] == '\n') n++;
    char **a = n ? malloc((usize)n * sizeof *a) : 0;
    if (n && !a) { free(buf); return 2; }
    char *p = buf;
    for (usize x = 0, idx = 0; x < len; x++) if (buf[x] == '\n') { buf[x] = 0; a[idx++] = p; p = buf + x + 1; }
    if (oc) {
        for (int k = 1; k < n; k++) {
            int c = cmp(a[k - 1], a[k]);
            if (c > 0 || (ou && !c)) { write(2, "sort: disorder\n", 15); free(a); free(buf); return 1; }
        }
        free(a); free(buf); return 0;
    }
    shellsort(a, n);
    int fd = out ? open(out, O_WRONLY | O_CREAT | O_TRUNC) : 1;
    if (fd < 0) { free(a); free(buf); return die("sort: cannot open output\n"); }
    for (int k = 0; k < n; k++) {
        if (ou && k && !cmp(a[k - 1], a[k])) continue;
        usize sl = strlen(a[k]);
        if (sl) write(fd, a[k], sl);
        write(fd, "\n", 1);
    }
    if (fd != 1) close(fd);
    free(a); free(buf);
    return 0;
}