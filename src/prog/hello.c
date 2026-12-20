#include "ulib.h"
int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    printf("Hello from a position-independent ELF64 program!\npid %d, main() at 0x%lx, api v%u\n", getpid(),
           (unsigned long)main, api_version());
    return 0;
}
