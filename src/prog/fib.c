#include "ulib.h"
int main(int argc, char **argv){
    int n = 20;
    if (argc > 1) { n = 0; for (const char *p = argv[1]; *p >= '0' && *p <= '9'; p++) n = n * 10 + (*p - '0'); }
    if (n > 93) { puts("fib: n <= 93 (u64)\n"); return 1; }
    unsigned long a = 0, b = 1;
    for (int i = 0; i < n; i++) { printf("%lu ", a); unsigned long t = a + b; a = b; b = t; }
    puts("\n");
    return 0;
}
