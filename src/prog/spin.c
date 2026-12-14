#include "ulib.h"
static int die(const char *s) { write(2, s, strlen(s)); return 2; }
int main(int argc, char **argv) {
    unsigned long secs = 5; int i = 1;
    if (i < argc && !strcmp(argv[i], "--")) i++;
    if (i < argc) {
        if (!strcmp(argv[i], "-h") || argc - i > 1) return die("usage: spin [seconds]\n");
        const char *p = argv[i];
        if ((unsigned)(*p - '0') >= 10) return die("spin: invalid duration\n");
        for (secs = 0; (unsigned)(*p - '0') < 10; ) secs = secs * 10 + (unsigned)(*p++ - '0');
        if (*p) return die("spin: invalid duration\n");
    }
    unsigned long end = clock_ms() + secs * 1000UL; volatile unsigned long x = 1;
    while (clock_ms() < end) for (int k = 0; k < 100000; k++) x = x * 6364136223846793005UL + 1;
    return 0;
}