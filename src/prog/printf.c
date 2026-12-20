#include "ulib.h"
static int stop;
static void out(char c) { putchar(c); }
static void repeat(char c, int n) {
    while (n-- > 0) out(c);
}
static void escapes(const char **pp) {
    const char *p = *pp;
    if (*p != '\\') {
        out(*p++);
        *pp = p;
        return;
    }
    p++;
    switch (*p) {
    case 'a':
        out('\a');
        p++;
        break;
    case 'b':
        out('\b');
        p++;
        break;
    case 'f':
        out('\f');
        p++;
        break;
    case 'n':
        out('\n');
        p++;
        break;
    case 'r':
        out('\r');
        p++;
        break;
    case 't':
        out('\t');
        p++;
        break;
    case 'v':
        out('\v');
        p++;
        break;
    case '\\':
        out('\\');
        p++;
        break;
    case 'c':
        stop = 1;
        p++;
        break;
    default:
        if (*p >= '0' && *p <= '7') {
            int v = 0, k = 0;
            while (k++ < 3 && *p >= '0' && *p <= '7') v = v * 8 + *p++ - '0';
            out(v);
        } else out('\\');
        break;
    }
    *pp = p;
}
static int escbuf(const char **pp, char *out) {
    const char *p = *pp;
    if (*p != '\\') {
        *out = *p;
        *pp = p + 1;
        return 1;
    }
    p++;
    switch (*p) {
    case 'a':
        *out = '\a';
        p++;
        break;
    case 'b':
        *out = '\b';
        p++;
        break;
    case 'f':
        *out = '\f';
        p++;
        break;
    case 'n':
        *out = '\n';
        p++;
        break;
    case 'r':
        *out = '\r';
        p++;
        break;
    case 't':
        *out = '\t';
        p++;
        break;
    case 'v':
        *out = '\v';
        p++;
        break;
    case '\\':
        *out = '\\';
        p++;
        break;
    case 'c': *pp = p + 1; return -1;
    case '0': {
        int v = 0, k = 0;
        p++;
        while (k++ < 3 && *p >= '0' && *p <= '7') v = v * 8 + *p++ - '0';
        *out = (char)v;
        break;
    }
    default: *out = '\\'; break;
    }
    *pp = p;
    return 1;
}
static unsigned long num(const char *s, int base, int *neg) {
    unsigned long v = 0;
    *neg = 0;
    if (*s == '-' || *s == '+') {
        *neg = *s == '-';
        s++;
    }
    if (base == 0) {
        base = 10;
        if (s[0] == '0') {
            base = 8;
            if (s[1] == 'x' || s[1] == 'X') base = 16, s += 2;
        }
    } else if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (; *s; s++) {
        unsigned d = *s >= '0' && *s <= '9'   ? (unsigned)(*s - '0')
                     : *s >= 'a' && *s <= 'f' ? (unsigned)(*s - 'a' + 10)
                     : *s >= 'A' && *s <= 'F' ? (unsigned)(*s - 'A' + 10)
                                              : base;
        if (d >= base) break;
        v = v * base + d;
    }
    return v;
}
static int digit(char c) { return c >= '0' && c <= '9'; }
static void format(const char *f, int argc, char **argv, int *ai) {
    while (*f && !stop) {
        if (*f != '%') {
            escapes(&f);
            continue;
        }
        f++;
        if (*f == '%') {
            out('%');
            f++;
            continue;
        }
        int left = 0, plus = 0, space = 0, alt = 0, zero = 0;
        for (;; f++) {
            if (*f == '-') left = 1;
            else if (*f == '+') plus = 1;
            else if (*f == ' ') space = 1;
            else if (*f == '#') alt = 1;
            else if (*f == '0') zero = 1;
            else break;
        }
        int width = 0, prec = -1;
        if (*f == '*') {
            int neg = 0;
            width = (int)num(*ai < argc ? argv[(*ai)++] : "0", 10, &neg);
            if (neg) {
                left = 1;
                if (width < 0) width = width == (-2147483647 - 1) ? 2147483647 : -width;
            }
            f++;
        } else
            while (digit(*f)) {
                if (width < 10000) width = width * 10 + *f - '0';
                f++;
            }
        if (*f == '.') {
            f++;
            prec = 0;
            if (*f == '*') {
                int neg = 0;
                prec = (int)num(*ai < argc ? argv[(*ai)++] : "0", 10, &neg);
                if (neg) prec = -1;
                f++;
            } else
                while (digit(*f)) {
                    if (prec < 10000) prec = prec * 10 + *f - '0';
                    f++;
                }
        }
        while (*f == 'h' || *f == 'l' || *f == 'L' || *f == 'z' || *f == 't' || *f == 'j') f++;
        char c = *f ? *f++ : 0;
        if (!c) break;
        if (!strchr("diuoxXcsb", c)) {
            out('%');
            out(c);
            continue;
        }
        const char *s = *ai < argc ? argv[*ai] : "";
        if (*ai < argc) (*ai)++;
        if (c == 's' || c == 'c' || c == 'b') {
            char b[1024];
            int n = 0;
            if (c == 'c') {
                b[n++] = *s;
            } else if (c == 's') {
                while (*s && n < 1023 && (prec < 0 || n < prec)) b[n++] = *s++;
            } else {
                while (*s && n < 1023) {
                    const char *q = s;
                    int r = escbuf(&q, &b[n]);
                    if (r < 0) {
                        stop = 1;
                        break;
                    }
                    n++;
                    s = q;
                }
            }
            int pad = width - n;
            if (!left) repeat(' ', pad);
            for (int j = 0; j < n; j++) out(b[j]);
            if (left) repeat(' ', pad);
            continue;
        }
        int base = (c == 'o' ? 8 : (c == 'x' || c == 'X' ? 16 : 10)), neg = 0;
        unsigned long v = num(s, 0, &neg);
        if (!v) neg = 0;
        int nonzero = v != 0;
        if (c != 'd' && c != 'i') {
            if (neg) v = 0UL - v;
            neg = 0;
        }
        char b[32];
        int n = 0;
        do {
            unsigned d = v % (unsigned)base;
            b[n++] = d < 10 ? '0' + d : (c == 'X' ? 'A' : 'a') + d - 10;
            v /= (unsigned)base;
        } while (v);
        if (prec == 0 && n == 1 && b[0] == '0') n = 0;
        int z = prec > n ? prec - n : 0;
        char sign = neg ? '-' : plus && (c == 'd' || c == 'i') ? '+' : space && (c == 'd' || c == 'i') ? ' ' : 0;
        int prefix = alt && base == 16 && nonzero                  ? 2
                     : alt && base == 8 && (!n || b[n - 1] != '0') ? 1
                                                                   : 0,
            pad = width - n - z - prefix - (sign != 0);
        if (!left && !zero) repeat(' ', pad);
        if (sign) out(sign);
        if (prefix) {
            out('0');
            if (base == 16) out(c == 'X' ? 'X' : 'x');
        }
        if (!left && zero && prec < 0) repeat('0', pad);
        repeat('0', z);
        while (n) out(b[--n]);
        if (left) repeat(' ', pad);
    }
}
int main(int argc, char **argv) {
    if (argc < 2) return 0;
    int i = 2;
    do {
        int old = i;
        format(argv[1], argc, argv, &i);
        if (i == old) break;
    } while (i < argc && !stop);
    return 0;
}
