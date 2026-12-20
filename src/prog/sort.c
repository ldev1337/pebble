#include "ulib.h"
static int on, orev, ou, of, ob, oi, oc;
static const char *skipb(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    return s;
}
static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static i64 pnum(const char *s) {
    s = skipb(s);
    int neg = *s == '-';
    if (*s == '-' || *s == '+') s++;
    unsigned long long lim = neg ? 1ULL << 63 : 0x7fffffffffffffffULL, v = 0;
    while ((unsigned)(*s - '0') < 10) {
        unsigned d = *s++ - '0';
        if (v > (lim - d) / 10) v = lim;
        else if (v < lim) v = v * 10 + d;
    }
    return neg ? (v == lim ? (-0x7fffffffffffffffLL - 1) : -(i64)v) : (i64)v;
}
static int str_cmp(const char *a, const char *b) {
    for (;;) {
        unsigned char x = *a, y = *b;
        while (oi && x && !(x >= 32 && x <= 126)) x = *++a;
        while (oi && y && !(y >= 32 && y <= 126)) y = *++b;
        x = of ? (unsigned char)up(x) : x;
        y = of ? (unsigned char)up(y) : y;
        if (x != y) return (x > y) - (x < y);
        if (!x) return 0;
        a++;
        b++;
    }
}
static int cmp(const char *a, const char *b) {
    int r = 0;
    if (on) {
        i64 x = pnum(a), y = pnum(b);
        r = (x > y) - (x < y);
    }
    if (!r) {
        if (ob) {
            a = skipb(a);
            b = skipb(b);
        }
        r = str_cmp(a, b);
    }
    return orev ? -r : r;
}
static void shellsort(char **a, int n) {
    static const int ciura[] = {1,        4,         10,        23,        57,        132,      301,
                                701,      1750,      3937,      8858,      19930,     44842,    100894,
                                227011,   510774,    1149241,   2585792,   5818032,   13090572, 29453787,
                                66271020, 149109795, 335497038, 754868335, 1698453753};
    int ng = 0;
    while (ng < 26 && ciura[ng] < n) ng++;
    while (ng--) {
        int g = ciura[ng];
        for (int i = g; i < n; i++) {
            char *t = a[i];
            int j = i;
            for (; j >= g && cmp(a[j - g], t) > 0; j -= g) a[j] = a[j - g];
            a[j] = t;
        }
    }
}
int main(int argc, char **argv) {
    const char *out = 0;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *f = argv[i] + 1; *f; f++)
            if (*f == 'r') orev = 1;
            else if (*f == 'n') on = 1;
            else if (*f == 'u') ou = 1;
            else if (*f == 'f') of = 1;
            else if (*f == 'i') oi = 1;
            else if (*f == 'b') ob = 1;
            else if (*f == 'c') oc = 1;
            else if (*f == 'o') {
                if (!(out = f[1] ? f + 1 : (i + 1 < argc ? argv[++i] : 0)))
                    return die(2, "usage: sort [-bcfinru] [-o file] [file ...]\n");
                break;
            } else return die(2, "usage: sort [-bcfinru] [-o file] [file ...]\n");
    }
    usize cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (!buf) return die(2, "sort: out of memory\n");
    int nf = argc - i, rc = 0;
    for (int k = 0; k < (nf ? nf : 1); k++) {
        const char *fn = nf ? argv[i + k] : "-";
        int is_in = !strcmp(fn, "-"), fd = is_in ? 0 : open(fn, O_RDONLY);
        if (fd < 0) {
            errfile("sort", fn, fd);
            free(buf);
            return 1;
        }
        usize fl = 0;
        char *fb = readfd(fd, &fl);
        if (!is_in) close(fd);
        if (!fb) {
            errfile("sort", fn, E_IO);
            free(buf);
            return 1;
        }
        int nl = fl && fb[fl - 1] != '\n';
        if (fl > (~(usize)0) - len - (usize)nl - 1) {
            free(fb);
            free(buf);
            return die(2, "sort: input too large\n");
        }
        if (len + fl + (usize)nl + 1 > cap) {
            usize need = len + fl + (usize)nl + 1;
            while (need > cap) {
                if (cap > (~(usize)0) / 2) {
                    free(fb);
                    free(buf);
                    return die(2, "sort: input too large\n");
                }
                cap *= 2;
            }
            char *nb = malloc(cap);
            if (!nb) {
                free(fb);
                free(buf);
                return die(2, "sort: out of memory\n");
            }
            memcpy(nb, buf, len);
            free(buf);
            buf = nb;
        }
        memcpy(buf + len, fb, fl);
        len += fl;
        if (nl) buf[len++] = '\n';
        free(fb);
    }
    buf[len] = 0;
    int n = 0;
    for (usize x = 0; x < len; x++)
        if (buf[x] == '\n') n++;
    char **a = n ? malloc((usize)n * sizeof *a) : 0;
    if (n && !a) {
        free(buf);
        return die(2, "sort: out of memory\n");
    }
    char *p = buf;
    for (usize x = 0, idx = 0; x < len; x++)
        if (buf[x] == '\n') {
            buf[x] = 0;
            a[idx++] = p;
            p = buf + x + 1;
        }
    if (oc) {
        for (int k = 1; k < n; k++) {
            int c = cmp(a[k - 1], a[k]);
            if (c > 0 || (ou && !c)) {
                die(1, "sort: disorder\n");
                free(a);
                free(buf);
                return 1;
            }
        }
        free(a);
        free(buf);
        return 0;
    }
    shellsort(a, n);
    int fd = out ? open(out, O_WRONLY | O_CREAT | O_TRUNC) : 1;
    if (fd < 0) {
        errfile("sort", out, fd);
        free(a);
        free(buf);
        return 1;
    }
    for (int k = 0; k < n; k++) {
        if (ou && k && !cmp(a[k - 1], a[k])) continue;
        usize sl = strlen(a[k]);
        if ((sl && writeall(fd, a[k], sl) < 0) || writeall(fd, "\n", 1) < 0) {
            errfile("sort", out ? out : "stdout", E_IO);
            rc = 1;
            break;
        }
    }
    if (fd != 1 && close(fd) < 0) rc = 1;
    free(a);
    free(buf);
    return rc;
}