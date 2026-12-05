#include "ulib.h"
int main(i32 argc, char **argv){
    i32 n = argc > 1 ? atoi(argv[1]) : 20;
    if (n > 93) { puts("fib: n <= 93\n"); return 1; }
    u64 a = 0, b = 1;
    for (i32 i = 0; i < n; i++) { printf("%lu ", a); u64 t = a + b; a = b; b = t; }
    puts("\n"); return 0;
}
