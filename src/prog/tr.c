#include "ulib.h"
static int put(unsigned char *b, int *n, int c) {
    if (*n == 512) return 0;
    b[(*n)++] = (unsigned char)c;
    return 1;
}
static int cls(const char *s, unsigned char *b, int *n) {
    int st = *n;
    if (!strcmp(s, "lower") || !strcmp(s, "alpha") || !strcmp(s, "alnum")) {
        if (!strcmp(s, "lower")) {
            for (int c = 'a'; c <= 'z'; c++)
                if (!put(b, n, c)) return -1;
        } else {
            for (int c = 'A'; c <= 'Z'; c++)
                if (!put(b, n, c)) return -1;
            for (int c = 'a'; c <= 'z'; c++)
                if (!put(b, n, c)) return -1;
            if (!strcmp(s, "alnum"))
                for (int c = '0'; c <= '9'; c++)
                    if (!put(b, n, c)) return -1;
        }
    } else if (!strcmp(s, "upper")) {
        for (int c = 'A'; c <= 'Z'; c++)
            if (!put(b, n, c)) return -1;
    } else if (!strcmp(s, "digit")) {
        for (int c = '0'; c <= '9'; c++)
            if (!put(b, n, c)) return -1;
    } else if (!strcmp(s, "xdigit")) {
        for (int c = '0'; c <= '9'; c++)
            if (!put(b, n, c)) return -1;
        for (int c = 'a'; c <= 'f'; c++)
            if (!put(b, n, c)) return -1;
        for (int c = 'A'; c <= 'F'; c++)
            if (!put(b, n, c)) return -1;
    } else if (!strcmp(s, "blank")) {
        if (!put(b, n, ' ') || !put(b, n, '\t')) return -1;
    } else if (!strcmp(s, "space")) {
        if (!put(b, n, ' ')) return -1;
        for (int c = '\t'; c <= '\r'; c++)
            if (!put(b, n, c)) return -1;
    } else if (!strcmp(s, "cntrl")) {
        for (int c = 0; c < 32; c++)
            if (!put(b, n, c)) return -1;
        if (!put(b, n, 127)) return -1;
    } else if (!strcmp(s, "graph") || !strcmp(s, "print")) {
        for (int c = 33; c <= 126; c++)
            if (!put(b, n, c)) return -1;
        if (!strcmp(s, "print") && !put(b, n, ' ')) return -1;
    } else if (!strcmp(s, "punct")) {
        for (int c = 33; c <= 126; c++)
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) && !put(b, n, c))
                return -1;
    } else return 0;
    return *n - st;
}
static int chr(const char **p) {
    unsigned char c = *(*p)++;
    if (c != '\\' || !**p) return c;
    c = *(*p)++;
    if (c == 'n') return '\n';
    if (c == 't') return '\t';
    if (c == 'r') return '\r';
    if (c == 'a') return '\a';
    if (c == 'b') return '\b';
    if (c == 'f') return '\f';
    if (c == 'v') return '\v';
    if (c >= '0' && c <= '7') {
        int v = c - '0', n = 1;
        while (n < 3 && **p >= '0' && **p <= '7') {
            v = v * 8 + *(*p)++ - '0';
            n++;
        }
        return v & 255;
    }
    return c;
}
static int decode(const char *s, unsigned char *b) {
    int n = 0;
    while (*s && n < 512) {
        if (s[0] == '[' && s[1] == ':') {
            char name[16];
            int k = 0;
            const char *p = s + 2;
            while (*p && !(p[0] == ':' && p[1] == ']') && k < 15) name[k++] = *p++;
            name[k] = 0;
            if (p[0] == ':' && p[1] == ']') {
                if (cls(name, b, &n) <= 0) return -1;
                s = p + 2;
                continue;
            }
        }
        int c = chr(&s);
        if (*s == '-' && s[1]) {
            const char *p = s + 1;
            int e = chr(&p);
            if (e < c) return -1;
            while (c <= e && n < 512) b[n++] = (unsigned char)c++;
            if (c <= e) return -1;
            s = p;
        } else b[n++] = (unsigned char)c;
    }
    return *s ? -1 : n;
}
int main(int argc, char **argv) {
    int del = 0, squeeze = 0, comp = 0, i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'd') del = 1;
            else if (*p == 's') squeeze = 1;
            else if (*p == 'c' || *p == 'C') comp = 1;
            else return die(2, "usage: tr [-Ccsd] string1 [string2]\n");
    }
    int min = del && squeeze ? 2 : !del && !squeeze ? 2 : 1, max = !del || squeeze ? 2 : 1;
    if (argc - i < min || argc - i > max) return die(2, "usage: tr [-Ccsd] string1 [string2]\n");
    unsigned char a[512], b[512], in[512], out[512], set1[256] = {0}, set2[256] = {0}, map[256];
    int na = decode(argv[i++], a), nb = i < argc ? decode(argv[i], b) : 0;
    if (na < 0 || nb < 0 || (!del && !squeeze && !nb)) return die(2, "tr: invalid character set\n");
    for (int k = 0; k < 256; k++) map[k] = (unsigned char)k;
    if (comp) {
        unsigned char t[256] = {0};
        for (int k = 0; k < na; k++) t[a[k]] = 1;
        na = 0;
        for (int k = 0; k < 256; k++)
            if (!t[k]) a[na++] = (unsigned char)k;
    }
    for (int k = 0; k < na; k++) {
        set1[a[k]] = 1;
        if (!del && nb) map[a[k]] = b[k < nb ? k : nb - 1];
    }
    for (int k = 0; k < nb; k++) set2[b[k]] = 1;
    const unsigned char *sq = squeeze ? (nb ? set2 : set1) : set1;
    int prev = -1;
    long r;
    while ((r = read(0, in, sizeof in)) > 0) {
        int n = 0;
        for (int j = 0; j < r; j++) {
            unsigned char c = in[j];
            if (del && set1[c]) continue;
            if (!del) c = map[c];
            if (squeeze && sq[c] && c == prev) continue;
            out[n++] = c;
            prev = c;
        }
        if (n && writeall(1, out, n) < 0) return die(1, "tr: write error\n");
    }
    if (r < 0) { return die(1, "tr: read error\n"); }
    return 0;
}
