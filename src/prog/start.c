/* crt0: _start(argc, argv, api) -> main(). Freestanding PIE; only memset/memcpy are provided. */
#include "ulib.h"
#undef printf
const struct kapi *k;
void *memset(void *d, int c, size_t n){ unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n){ unsigned char *a = d; const unsigned char *b = s; while (n--) *a++ = *b++; return d; }
__attribute__((section(".text._start")))
int _start(int argc, char **argv, const struct kapi *api){ k = api; return main(argc, argv); }
