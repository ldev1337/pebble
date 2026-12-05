#include "ulib.h"
int main(i32 argc, char **argv){
    if (argc < 2) { puts("usage: sleep seconds[.frac]\n"); return 1; }
    u32 ms = 0, frac = 0, div = 1; const char *p = argv[1];
    while (*p >= '0' && *p <= '9') ms = ms * 10 + (*p++ - '0');
    ms *= 1000;
    if (*p == '.') { p++; u32 mul = 100; while (*p >= '0' && *p <= '9' && mul) { frac += (*p++ - '0') * mul; mul /= 10; } }
    (void)div; sleep_ms(ms + frac); return 0;
}
