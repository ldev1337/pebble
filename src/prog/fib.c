#include "ulib.h"
int main(int argc, char **argv){
    int n = argc > 1 ? u_atoi(argv[1]) : 20;
    if (n > 93) { puts("fib: n <= 93\n"); return 1; }
    unsigned long a = 0, b = 1;
    for (int i = 0; i < n; i++) { printf("%lu ", a); unsigned long t = a + b; a = b; b = t; }
    puts("\n"); return 0;
}
