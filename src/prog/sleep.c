#include "ulib.h"
int main(int argc, char **argv){
    if (argc < 2) { puts("usage: sleep seconds[.frac]\n"); return 1; }
    unsigned ms = 0, frac = 0, div = 1; const char *p = argv[1];
    while (*p >= '0' && *p <= '9') ms = ms * 10 + (*p++ - '0');
    ms *= 1000;
    if (*p == '.') { p++; unsigned mul = 100; while (*p >= '0' && *p <= '9' && mul) { frac += (*p++ - '0') * mul; mul /= 10; } }
    (void)div; k->sleep_ms(ms + frac); return 0;
}
