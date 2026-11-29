#include "ulib.h"
int main(int argc, char **argv){
    size_t n; char *b = argc > 1 ? u_slurp(argv[1], &n) : u_readfd(0, &n);
    if (!b) { printf("wc: cannot read %s\n", argc > 1 ? argv[1] : "stdin"); return 1; }
    long lines = 0, words = 0; int in = 0;
    for (size_t i = 0; i < n; i++) { if (b[i] == '\n') lines++; int sp = b[i] == ' ' || b[i] == '\n' || b[i] == '\t'; if (!sp && !in) words++; in = !sp; }
    printf("%ld %ld %lu%s%s\n", lines, words, (unsigned long)n, argc > 1 ? " " : "", argc > 1 ? argv[1] : "");
    k->free(b); return 0;
}
