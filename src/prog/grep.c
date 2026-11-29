#include "ulib.h"
int main(int argc, char **argv){
    int inv = 0, cnt = 0, i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) { if (argv[i][1] == 'v') inv = 1; else if (argv[i][1] == 'c') cnt = 1; }
    if (i >= argc) { puts("usage: grep [-v] [-c] pattern [file]\n"); return 2; }
    const char *pat = argv[i++]; size_t n; char *b = i < argc ? u_slurp(argv[i], &n) : u_readfd(0, &n);
    if (!b) { puts("grep: cannot read input\n"); return 2; }
    char *p = b, *l; long matches = 0;
    while ((l = u_nextline(&p))) { int m = u_strstr(l, pat) != 0; if (m != inv) { matches++; if (!cnt) printf("%s\n", l); } }
    if (cnt) printf("%ld\n", matches);
    k->free(b); return matches ? 0 : 1;
}
