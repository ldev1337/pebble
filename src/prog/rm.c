#include "ulib.h"
int main(int argc, char **argv){
    int rc = 0;
    for (int i = 1; i < argc; i++) { int r = k->unlink(argv[i]); if (r) { printf("rm: %s: %s\n", argv[i], k->strerror(r)); rc = 1; } }
    if (argc < 2) { puts("usage: rm file...\n"); return 1; }
    return rc;
}
