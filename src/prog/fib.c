#include "ulib.h"
int main(int argc, char **argv) {
    unsigned long n = 20;
    if (argc > 2 || (argc == 2 && !parse_ulong(argv[1], 10, &n)) || n > 94) return die(2, "usage: fib [n (0..94)]\n");
    unsigned long a = 0, b = 1;
    for (unsigned long i = 0; i < n; i++) {
        printf("%lu ", a);
        unsigned long t = a + b;
        a = b;
        b = t;
    }
    puts("\n");
    return 0;
}
