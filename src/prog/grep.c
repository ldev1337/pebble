#include "ulib.h"
static int ic, fix;
static char lo(char c) { return ic && (unsigned)(c - 'A') < 26 ? c + 32 : c; }
static int mhere(const char *p, const char *s);
static int mstar(const char *p, const char *p2, const char *s) {
    const char *e = s;
    while (*e && mhere(p, e)) e++;
    while (e >= s) if (mhere(p2, e--)) return 1;
    return 0;
}
static int mhere(const char *p, const char *s) {
    if (!*p) return 1;
    if (*p == '$' && !p[1]) return !*s;
    const char *nx = p + 1;
    int ok = 0;
    if (*p == '\\' && p[1]) { nx = p + 2; ok = *s && lo(p[1]) == lo(*s); }
    else if (*p == '[') {
        const char *q = p + 1; int neg = (*q == '^'); if (neg) q++;
        while (*q && (*q != ']' || q == p + 1 + neg)) {
            if (q[1] == '-' && q[2] && q[2] != ']') {
                if (lo(*s) >= lo(*q) && lo(*s) <= lo(q[2])) ok = 1;
                q += 3;
            } else { if (lo(*s) == lo(*q)) ok = 1; q++; }
        }
        if (*q == ']') nx = q + 1;
        ok = *s && (ok != neg);
    } else { ok = *s && (*p == '.' || lo(*p) == lo(*s)); }
    if (*nx == '*') {
        char tok[258]; usize k = (usize)(nx - p); if (k > 256) k = 256;
        memcpy(tok, p, k); tok[k] = 0;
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
    do { if (mhere(pat, s)) return 1; } while (*s++);
    return 0;
}
int main(int argc, char **argv) {
    int inv = 0, cnt = 0, lno = 0, lfn = 0, qit = 0, i = 1;
    const char *pat = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *f = argv[i] + 1; *f; f++)
            if (*f == 'v') inv = 1;
            else if (*f == 'c') cnt = 1;
            else if (*f == 'i') ic = 1;
            else if (*f == 'n') lno = 1;
            else if (*f == 'l') lfn = 1;
            else if (*f == 'q') qit = 1;
            else if (*f == 'F') fix = 1;
            else if (*f == 'e') { pat = f[1] ? f + 1 : (++i < argc ? argv[i] : 0); break; }
            else { puts("usage: grep [-ivcnlqF] [-e pat] pattern [file...]\n"); return 2; }
    }
    if (!pat && i < argc) pat = argv[i++];
    if (!pat) { puts("usage: grep [-ivcnlqF] [-e pat] pattern [file...]\n"); return 2; }
    int nfiles = argc - i, err = 0;
    long tot = 0;
    for (int fi = 0; fi < (nfiles ? nfiles : 1); fi++) {
        const char *fn = nfiles ? argv[i + fi] : 0;
        usize n; char *b = fn ? slurp(fn, &n) : readfd(0, &n);
        if (!b) { printf("grep: %s: cannot read\n", fn ? fn : "stdin"); err = 2; continue; }
        char *p = b, *l; long m = 0, ln = 0;
        while ((l = nextline(&p))) {
            ln++;
            if (match(pat, l) != inv) {
                m++; tot++;
                if (qit) { free(b); return 0; }
                if (lfn) { printf("%s\n", fn ? fn : "(standard input)"); break; }
                if (!cnt) {
                    if (nfiles > 1) printf("%s:", fn);
                    if (lno) printf("%ld:", ln);
                    printf("%s\n", l);
                }
            }
        }
        if (cnt && !lfn) {
            if (nfiles > 1) printf("%s:", fn);
            printf("%ld\n", m);
        }
        free(b);
    }
    return err ? 2 : (tot ? 0 : 1);
}
