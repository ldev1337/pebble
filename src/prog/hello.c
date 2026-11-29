#include "ulib.h"
int main(int argc, char **argv){
    (void)argc; (void)argv;
    puts("Hello from a real ELF64 program loaded off SlabFS!\n");
    printf("running at %p, api v%u\n", (void *)main, k->version);
    return 0;
}
