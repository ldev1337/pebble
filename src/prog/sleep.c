#include "ulib.h"
static int die(const char *s) { write(2, s, strlen(s)); return 2; }
static int pdur(const char *s, unsigned long *out) {
    if (*s == '+') s++;
    unsigned long sec = 0, f = 0, mul = 100, m = 1;
    int ok = 0;
    while ((unsigned)(*s - '0') < 10) { ok = 1; sec = sec * 10 + (unsigned)(*s++ - '0'); }
    if (*s == '.') for (s++; (unsigned)(*s - '0') < 10; s++) { ok = 1; if (mul) { f += (unsigned)(*s - '0') * mul; mul /= 10; } }
    if (!ok) return 0;
    if (*s) {
        if (s[1]) return 0;
        m = *s == 's' ? 1 : *s == 'm' ? 60 : *s == 'h' ? 3600 : *s == 'd' ? 86400 : 0;
        if (!m) return 0;
    }
    *out = (sec * 1000UL + f) * m;
    return 1;
}
int main(int argc, char **argv) {
    int i = 1;
    if (i < argc && !strcmp(argv[i], "--")) i++;
    if (i >= argc) return die("usage: sleep seconds[.frac][smhd] ...\n");
    unsigned long tot = 0, ms;
    for (; i < argc; i++) {
        if (!pdur(argv[i], &ms)) return die("sleep: invalid time interval\n");
        tot += ms;
    }
    if (tot) nanosleep(MSEC(tot), 0);
    return 0;
}