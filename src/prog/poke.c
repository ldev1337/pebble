#include "ulib.h"
/* poke ADDR VALUE [1|2|4|8]  -- write memory. Careful: this is ring 0. */
int main(int argc, char **argv){
    if (argc < 3) { puts("usage: poke addr value [size 1|2|4|8]\n"); return 1; }
    unsigned long a = u_atoul(argv[1], 16), v = u_atoul(argv[2], 16); int sz = argc > 3 ? u_atoi(argv[3]) : 1;
    if (a + 8 > 0x40000000UL) { puts("poke: address outside the identity-mapped 1 GiB\n"); return 1; }
    switch (sz) { case 1: *(volatile unsigned char *)a = (unsigned char)v; break; case 2: *(volatile unsigned short *)a = (unsigned short)v; break;
                  case 4: *(volatile unsigned int *)a = (unsigned int)v; break; case 8: *(volatile unsigned long *)a = v; break; default: puts("poke: size must be 1,2,4,8\n"); return 1; }
    printf("[%lx] <- %lx (%d bytes)\n", a, v, sz); return 0;
}
