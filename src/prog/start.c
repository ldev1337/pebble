/* crt0: _start(argc, argv, api) -> main(). */
#include "ulib.h"
#undef printf
const struct kapi *k;
__attribute__((section(".text._start")))
i32 _start(i32 argc, char **argv, const struct kapi *api){ k = api; return main(argc, argv); }
