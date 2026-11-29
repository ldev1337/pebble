#include "ulib.h"
int main(int argc, char **argv){
    int n = 10, i = 1;
    if (argc > 2 && !u_strcmp(argv[1], "-n")) { n = u_atoi(argv[2]); i = 3; }
    int fd = i < argc ? k->open(argv[i], O_RDONLY) : 0;
    if (fd < 0) { printf("head: cannot open %s\n", argv[i]); return 1; }
    char c; int lines = 0;
    while (lines < n && k->read(fd, &c, 1) == 1) { putchar(c); if (c == '\n') lines++; }
    if (fd) k->close(fd);
    return 0;                                         /* exiting closes our pipe end: `yes | head` ends */
}
