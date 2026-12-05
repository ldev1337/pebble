#include "ulib.h"
int main(i32 argc, char **argv){
    i32 rc = 0;
    for (i32 i = 1; i < argc; i++) { i32 r = unlink(argv[i]); if (r) { printf("rm: %s: %s\n", argv[i], strerror(r)); rc = 1; } }
    if (argc < 2) { puts("usage: rm file...\n"); return 1; }
    return rc;
}
