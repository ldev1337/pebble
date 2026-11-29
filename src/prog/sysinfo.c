#include "ulib.h"
static void cpuid(unsigned leaf, unsigned *a, unsigned *b, unsigned *c, unsigned *d){
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0));
}
int main(int argc, char **argv){
    (void)argc; (void)argv;
    unsigned a, b, c, d; char v[13];
    cpuid(0, &a, &b, &c, &d);
    *(unsigned *)(v) = b; *(unsigned *)(v + 4) = d; *(unsigned *)(v + 8) = c; v[12] = 0;
    printf("cpu vendor : %s (max leaf %u)\n", v, a);
    cpuid(1, &a, &b, &c, &d);
    printf("family/mod : %u/%u  stepping %u\n", (a >> 8) & 15, (a >> 4) & 15, a & 15);
    printf("features   :%s%s%s%s\n", (d & 1) ? " fpu" : "", (d & (1 << 25)) ? " sse" : "", (d & (1 << 26)) ? " sse2" : "", (c & 1) ? " sse3" : "");
    unsigned long t0 = k->ticks();
    void *m = k->malloc(100000); if (m) { for (int i = 0; i < 100000; i++) ((char *)m)[i] = (char)i; k->free(m); }
    printf("malloc+fill 100 KB: %lu cycles\n", k->ticks() - t0);
    return 0;
}
