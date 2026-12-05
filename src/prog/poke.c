#include "ulib.h"
/* poke ADDR VALUE [1|2|4|8]  -- write memory. Careful: this is ring 0. */
int main(i32 argc, char **argv){
    if (argc < 3) { puts("usage: poke addr value [size 1|2|4|8]\n"); return 1; }
    u64 a = atoul(argv[1], 16), v = atoul(argv[2], 16); i32 sz = argc > 3 ? atoi(argv[3]) : 1;
    if (a + 8 > 0x40000000UL) { puts("poke: address outside the identity-mapped 1 GiB\n"); return 1; }
    switch (sz) { case 1: *(volatile u8 *)a = (u8)v; break; case 2: *(volatile u16 *)a = (u16)v; break;
                  case 4: *(volatile u32 *)a = (u32)v; break; case 8: *(volatile u64 *)a = v; break; default: puts("poke: size must be 1,2,4,8\n"); return 1; }
    printf("[%lx] <- %lx (%d bytes)\n", a, v, sz); return 0;
}
