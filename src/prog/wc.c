#include "ulib.h"
int main(int argc, char **argv) {
    int l = 0, w = 0, c = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'l') l = 1;
            else if (*p == 'w') w = 1;
            else if (*p == 'c') c = 1;
            else { puts("usage: wc [-lwc] [file...]\n"); return 2; }
    }
    if (!l && !w && !c) l = w = c = 1;
    int nf = argc - i;
    usize tl = 0, tw = 0, tc = 0;
    for (int fi = 0; fi < (nf ? nf : 1); fi++) {
        const char *fn = nf ? argv[i + fi] : 0;
        usize n; char *b = fn && strcmp(fn, "-") ? slurp(fn, &n) : readfd(0, &n);
        if (!b) { printf("wc: %s: cannot read\n", fn ? fn : "stdin"); rc = 1; continue; }
        usize ln = 0, wd = 0; int in = 0;
        for (usize j = 0; j < n; j++) {
            int s = b[j] == ' ' || (unsigned)(b[j] - '\t') < 5;
            if (b[j] == '\n') ln++;
            if (!s && !in) wd++;
            in = !s;
        }
        tl += ln; tw += wd; tc += n;
        int f = 1;
        if (l) { printf("%lu", ln); f = 0; }
        if (w) { printf("%s%lu", f ? "" : " ", wd); f = 0; }
        if (c) printf("%s%lu", f ? "" : " ", n);
        if (fn) printf(" %s", fn);
        putchar('\n');
        free(b);
    }
    if (nf > 1) {
        int f = 1;
        if (l) { printf("%lu", tl); f = 0; }
        if (w) { printf("%s%lu", f ? "" : " ", tw); f = 0; }
        if (c) printf("%s%lu", f ? "" : " ", tc);
        puts(" total\n");
    }
    return rc;
}
