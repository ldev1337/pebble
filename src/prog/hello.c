#include "ulib.h"
int main(int argc, char **argv){
    (void)argc; (void)argv;
    printf("Hello from a position-independent ELF64 program!\npid %d, main() at %p, api v%u\n", getpid(), (void *)main, api_version());
    return 0;
}
