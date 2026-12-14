#include "ulib.h"
static void run(int fd, int n, int bytes) {
    char b[512]; int c = 0, r, o;
    while (c < n && (r = read(fd, b, bytes ? (n - c < 512 ? n - c : 512) : 1)) > 0) {
        for (o = 0; o < r && c < n; o++) if (bytes || b[o] == '\n') c++;
        write(1, b, o);
    }
}
int main(int argc, char **argv) {
    int n = 10, bytes = 0, i = 1, rc = 0;
    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        char *p = argv[i++] + 1;
        if (*p == '-' && !p[1]) break;
        if (*p >= '0' && *p <= '9') { n = atoi(p); continue; }
        if (*p != 'n' && *p != 'c') return printf("head: invalid -%c\n", *p), 1;
        bytes = *p == 'c';
        if ((n = p[1] ? atoi(p + 1) : i < argc ? atoi(argv[i++]) : -1) < 0) return printf("head: missing count\n"), 1;
    }
    if (i == argc) return run(0, n, bytes), 0;
    for (int m = argc - i > 1, f = 1; i < argc; i++, f = 0) {
        int fd = !strcmp(argv[i], "-") ? 0 : open(argv[i], O_RDONLY);
        if (fd < 0) { printf("head: cannot open %s\n", argv[i]); rc = 1; continue; }
        if (m) printf("%s==> %s <==\n", f ? "" : "\n", argv[i]);
        run(fd, n, bytes);
        if (fd) close(fd);
    }
    return rc;
}