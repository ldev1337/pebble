#include "ulib.h"
static int decode(const char *s, unsigned char *b, int max) {
    int n = 0;
    while (*s && n < max) {
        unsigned char c = *s++;
        if (c == '\\' && *s) {
            c = *s++;
            if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
            else if (c == 'r') c = '\r';
            else if (c == '0') c = 0;
        }
        if (*s == '-' && s[1] && n < max) {
            s++;
            unsigned char e = *s++;
            if (e == '\\' && *s) {
                e = *s++;
                if (e == 'n') e = '\n'; else if (e == 't') e = '\t';
                else if (e == 'r') e = '\r'; else if (e == '0') e = 0;
            }
            for (int k = c; k <= e && n < max; k++) b[n++] = (unsigned char)k;
        } else b[n++] = c;
    }
    return n;
}
int main(int argc, char **argv) {
    int d = 0, sq = 0, comp = 0, i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'd') d = 1;
            else if (*p == 's') sq = 1;
            else if (*p == 'c' || *p == 'C') comp = 1;
            else { puts("usage: tr [-cds] set1 [set2]\n"); return 2; }
    }
    int need2 = (!d || sq);
    if (argc - i < ((d || sq) ? 1 : 2) || argc - i > (need2 ? 2 : 1)) {
        puts("usage: tr [-cds] set1 [set2]\n"); return 2;
    }
    unsigned char a[512], b[512], in[512], out[512], in1[256] = {0}, in2[256] = {0}, map[256];
    int al = decode(argv[i++], a, 512), bl = i < argc ? decode(argv[i], b, 512) : 0;
    if (!d && !bl) return 2;
    for (int k = 0; k < 256; k++) map[k] = (unsigned char)k;
    if (comp) {
        unsigned char tmp[256] = {0};
        for (int k = 0; k < al; k++) tmp[a[k]] = 1;
        al = 0;
        for (int k = 0; k < 256; k++) if (!tmp[k]) a[al++] = (unsigned char)k;
    }
    for (int k = 0; k < al; k++) {
        in1[a[k]] = 1;
        if (!d) map[a[k]] = b[k < bl ? k : bl - 1];
    }
    for (int k = 0; k < bl; k++) in2[b[k]] = 1;
    const unsigned char *sqset = (d && sq) ? in2 : in1;
    int prev = -1; long n;
    while ((n = read(0, in, sizeof in)) > 0) {
        int m = 0;
        for (int j = 0; j < n; j++) {
            unsigned char c = in[j];
            if (d && in1[c]) continue;
            if (!d) c = map[c];
            if (sq && sqset[c] && c == prev) continue;
            out[m++] = c; prev = c;
        }
        if (m && write(1, out, m) < 0) return 1;
    }
    return n < 0 ? 1 : 0;
}
