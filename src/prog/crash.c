#include "ulib.h"
/* crash MODE -- prove fault containment: the program dies with a register dump, the shell lives. */
int main(int argc, char **argv) {
    const char *m = argc > 1 ? argv[1] : "";
    if (!strcmp(m, "unmapped")) {
        *(volatile int *)0x80000000UL = 1;
    } /* page fault */
    else if (!strcmp(m, "div0")) {
        volatile int z = 0;
        return 1 / z;
    } else if (!strcmp(m, "ud2")) {
        __asm__ volatile("ud2");
    } else if (!strcmp(m, "gp")) {
        __asm__ volatile("movq $0x1234567890abcdef, %%rax; movq (%%rax), %%rbx" ::: "rax", "rbx");
    } else if (!strcmp(m, "hang")) {
        puts("spinning forever; press Ctrl-C (preemption keeps the system alive)\n");
        for (;;);
    } else {
        puts("usage: crash unmapped|div0|ud2|gp|hang\n");
        return 1;
    }
    puts("(survived?!)\n");
    return 0;
}
