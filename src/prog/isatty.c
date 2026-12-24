#include "ulib.h"
static int test(int fd) {
    int r = isatty(fd);
    printf("%d: %s\n", fd, r ? "terminal" : "not a terminal");
    return r;
}
int main(int argc, char **argv) {
    int failed = 0;
    if (argc == 1) return isatty(0) ? 0 : 1;
    for (int i = 1; i < argc; i++) {
        int fd = atoi(argv[i]);
        if (fd < 0) {
            printf("isatty: invalid file descriptor: %s\n", argv[i]);
            failed = 1;
            continue;
        }
        if (!test(fd)) failed = 1;
    }
    return failed;
}
