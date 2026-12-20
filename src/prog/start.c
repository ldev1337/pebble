/* crt0: _start(argc, argv, api) -> main(). */
#include "ulib.h"
#undef printf
const struct kapi *k;
__attribute__((section(".text._start"))) int _start(int argc, char **argv, const struct kapi *api) {
    k = api;
    return main(argc, argv);
}
