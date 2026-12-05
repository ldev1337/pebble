#include "ulib.h"
int main(i32 argc, char **argv){
    usize n; char *b = argc > 1 ? slurp(argv[1], &n) : readfd(0, &n);
    if (!b) { printf("wc: cannot read %s\n", argc > 1 ? argv[1] : "stdin"); return 1; }
    i64 lines = 0, words = 0; i32 in = 0;
    for (usize i = 0; i < n; i++) { if (b[i] == '\n') lines++; i32 sp = b[i] == ' ' || b[i] == '\n' || b[i] == '\t'; if (!sp && !in) words++; in = !sp; }
    printf("%ld %ld %lu%s%s\n", lines, words, (u64)n, argc > 1 ? " " : "", argc > 1 ? argv[1] : "");
    free(b); return 0;
}
