#include "ulib.h"
/* spin [seconds] -- burns CPU in user mode; watch it in `top` from another pane. */
int main(i32 argc, char **argv){
    u64 end = ms() + (argc > 1 ? atoi(argv[1]) : 5) * 1000UL; volatile u64 x = 1;
    while (ms() < end) for (i32 i = 0; i < 100000; i++) x = x * 6364136223846793005UL + 1;
    return 0;
}
