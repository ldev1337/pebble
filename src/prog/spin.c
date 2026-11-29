#include "ulib.h"
/* spin [seconds] -- burns CPU in user mode; watch it in `top` from another pane. */
int main(int argc, char **argv){
    unsigned long end = k->ms() + (argc > 1 ? u_atoi(argv[1]) : 5) * 1000UL; volatile unsigned long x = 1;
    while (k->ms() < end) for (int i = 0; i < 100000; i++) x = x * 6364136223846793005UL + 1;
    return 0;
}
