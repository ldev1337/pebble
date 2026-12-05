#include "ulib.h"
int main(i32 argc, char **argv){
    i32 n = 10, i = 1;
    if (argc > 2 && !strcmp(argv[1], "-n")) { n = atoi(argv[2]); i = 3; }
    i32 fd = i < argc ? open(argv[i], O_RDONLY) : 0;
    if (fd < 0) { printf("head: cannot open %s\n", argv[i]); return 1; }
    char c; i32 lines = 0;
    while (lines < n && read(fd, &c, 1) == 1) { putchar(c); if (c == '\n') lines++; }
    if (fd) close(fd);
    return 0;                                         /* exiting closes our pipe end: `yes | head` ends */
}
