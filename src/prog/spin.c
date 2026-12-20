#include "ulib.h"
int main(int argc, char **argv) {
    unsigned long sec = 5;
    int i = 1;
    if (i < argc && !strcmp(argv[i], "--")) i++;
    if (i < argc && (!parse_ulong(argv[i], 10, &sec) || i + 1 < argc)) return die(2, "usage: spin [seconds]\n");
    u64 now = clock_ms();
    if (sec > (~(u64)0 - now) / 1000) return die(2, "spin: interval out of range\n");
    u64 end = now + (u64)sec * 1000;
    volatile unsigned long x = 1;
    while (clock_ms() < end)
        for (int k = 0; k < 100000; k++) x = x * 6364136223846793005UL + 1;
    return 0;
}
