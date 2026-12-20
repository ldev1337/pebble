#include "ulib.h"
static int ic, fix;
static char lo(char c) { return ic && (unsigned)(c - 'A') < 26 ? c + 32 : c; }
static int mhere(const char *p, const char *s);
static int mstar(const char *p, const char *p2, const char *s) {
    const char *e = s;
    while (*e && mhere(p, e)) e++;
    while (e >= s)
        if (mhere(p2, e--)) return 1;
    return 0;
}
static int mhere(const char *p, const char *s) {
    if (!*p) return 1;
    if (*p == '$' && !p[1]) return !*s;
    const char *nx = p + 1;
    int ok = 0;
    if (*p == '\\' && p[1]) {
        nx = p + 2;
        ok = *s && lo(p[1]) == lo(*s);
    } else if (*p == '[') {
        const char *q = p + 1;
        int neg = (*q == '^');
        if (neg) q++;
        while (*q && (*q != ']' || q == p + 1 + neg)) {
            if (q[1] == '-' && q[2] && q[2] != ']') {
                if (lo(*s) >= lo(*q) && lo(*s) <= lo(q[2])) ok = 1;
                q += 3;
            } else {
                if (lo(*s) == lo(*q)) ok = 1;
                q++;
            }
        }
        if (*q == ']') nx = q + 1;
        ok = *s && (ok != neg);
    } else {
        ok = *s && (*p == '.' || lo(*p) == lo(*s));
    }
    if (*nx == '*') {
        char tok[258];
        usize k = (usize)(nx - p);
        if (k > 256) k = 256;
        memcpy(tok, p, k);
        tok[k] = 0;
        return mstar(tok, nx + 1, s);
    }
    return ok && mhere(nx, s + 1);
}
static int match(const char *pat, const char *s) {
    if (fix) {
        usize n = strlen(pat);
        if (!n) return 1;
        for (; *s; s++) {
            usize i = 0;
            while (i < n && lo(s[i]) == lo(pat[i])) i++;
            if (i == n) return 1;
        }
        return 0;
    }
    if (*pat == '^') return mhere(pat + 1, s);
    do {
        if (mhere(pat, s)) return 1;
    } while (*s++);
    return 0;
}
static int fullmatch(const char *pat, const char *s) {
    if (fix) return strlen(pat) == strlen(s) && match(pat, s);
    char b[260];
    usize n = strlen(pat);
    if (n > 256) return 0;
    b[0] = '^';
    memcpy(b + 1, pat, n);
    b[n + 1] = '$';
    b[n + 2] = 0;
    return match(b, s);
}
int main(int argc, char **argv) {
    int inv = 0, cnt = 0, lno = 0, lfn = 0, qit = 0, label = 0, silent = 0, whole = 0, i = 1;
    const char *pat = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *f = argv[i] + 1; *f; f++)
            if (*f == 'v') inv = 1;
            else if (*f == 'c') cnt = 1;
            else if (*f == 'i') ic = 1;
            else if (*f == 'n') lno = 1;
            else if (*f == 'l') lfn = 1;
            else if (*f == 'q') qit = 1;
            else if (*f == 'F') fix = 1;
            else if (*f == 'h') label = -1;
            else if (*f == 'H') label = 1;
            else if (*f == 's') silent = 1;
            else if (*f == 'x') whole = 1;
            else if (*f == 'e') {
                pat = f[1] ? f + 1 : i + 1 < argc ? argv[++i] : 0;
                if (!pat) return die(2, "grep: option requires a pattern -- e\n");
                break;
            } else return die(2, "usage: grep [-ivcnlqFhHsx] [-e pattern] pattern [file ...]\n");
    }
    if (!pat && i < argc) pat = argv[i++];
    if (!pat) return die(2, "usage: grep [-ivcnlqFhHsx] [-e pattern] pattern [file ...]\n");
    int nf = argc - i, err = 0;
    long total = 0;
    for (int fi = 0; fi < (nf ? nf : 1); fi++) {
        const char *fn = nf ? argv[i + fi] : 0;
        int si = !fn || !strcmp(fn, "-"), fd = si ? 0 : open(fn, O_RDONLY);
        if (fd < 0) {
            if (!silent) errfile("grep", fn, fd);
            err = 1;
            continue;
        }
        usize n;
        char *b = readfd(fd, &n);
        if (!si) close(fd);
        if (!b) {
            if (!silent) errfile("grep", si ? "standard input" : fn, E_IO);
            err = 1;
            continue;
        }
        char *p = b, *line;
        long m = 0, ln = 0;
        while ((line = nextline(&p))) {
            ln++;
            int hit = whole ? fullmatch(pat, line) : match(pat, line);
            if (hit != inv) {
                m++;
                total++;
                if (qit) {
                    free(b);
                    return 0;
                }
                if (lfn) {
                    printf("%s\n", si ? "(standard input)" : fn);
                    break;
                }
                if (!cnt) {
                    if ((label == 1 || (label == 0 && nf > 1)) && label != -1)
                        printf("%s:", si ? "(standard input)" : fn);
                    if (lno) printf("%ld:", ln);
                    printf("%s\n", line);
                }
            }
        }
        if (cnt && !lfn) {
            if ((label == 1 || (label == 0 && nf > 1)) && label != -1) printf("%s:", si ? "(standard input)" : fn);
            printf("%ld\n", m);
        }
        free(b);
    }
    return err ? 2 : total ? 0 : 1;
}
