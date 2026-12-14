#include "ulib.h"
static int die(const char *s) { write(2, s, strlen(s)); return 2; }
static i64 pnum(const char *s, int *from) {
    if (*s == '-' || *s == '+') { if (from) *from = (*s == '+'); s++; }
    if ((unsigned)(*s - '0') >= 10) return -1;
    i64 v = 0;
    while ((unsigned)(*s - '0') < 10) v = v * 10 + (*s++ - '0');
    return *s ? -1 : v;
}
static int run(int fd, i64 n, int bytes, int from) {
    usize len = 0; char *b = readfd(fd, &len);
    if (!b) return 1;
    usize st = 0;
    if (from) {
        if (bytes) st = n > 1 ? ((usize)(n - 1) < len ? (usize)(n - 1) : len) : 0;
        else for (i64 ln = 1; st < len && ln < n; ) if (b[st++] == '\n') ln++;
    } else if (!n) st = len;
    else if (bytes) st = (usize)n < len ? len - (usize)n : 0;
    else {
        st = len; i64 nl = 0;
        if (st && b[st - 1] == '\n') st--;
        while (st > 0 && !(b[st - 1] == '\n' && ++nl == n)) st--;
    }
    if (st < len) write(1, b + st, len - st);
    free(b);
    return 0;
}
int main(int argc, char **argv) {
    i64 n = 10; int bytes = 0, from = 0, hdr = -1, i = 1, rc = 0;
    while (i < argc && (argv[i][0] == '-' || argv[i][0] == '+') && argv[i][1]) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        char *p = argv[i++];
        if (p[0] == '+' || (unsigned)(p[1] - '0') < 10) {
            from = 0;
            if ((n = pnum(p, &from)) < 0) return die("tail: invalid count\n");
            continue;
        }
        for (p++; *p; p++)
            if (*p == 'q') hdr = 0;
            else if (*p == 'v') hdr = 1;
            else if (*p == 'n' || *p == 'c') {
                bytes = (*p == 'c'); from = 0;
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                if (!arg || (n = pnum(arg, &from)) < 0) return die("tail: invalid count\n");
                break;
            } else return die("usage: tail [-qv] [-n count | -c count] [file ...]\n");
    }
    if (i == argc) { if (hdr == 1) printf("==> standard input <==\n"); return run(0, n, bytes, from); }
    for (int m = hdr >= 0 ? hdr : (argc - i > 1), f = 1; i < argc; i++, f = 0) {
        int is_in = !strcmp(argv[i], "-"), fd = is_in ? 0 : open(argv[i], O_RDONLY);
        if (fd < 0) { write(2, "tail: cannot open file\n", 23); rc = 1; continue; }
        if (m) printf("%s==> %s <==\n", f ? "" : "\n", is_in ? "standard input" : argv[i]);
        if (run(fd, n, bytes, from)) rc = 1;
        if (fd) close(fd);
    }
    return rc;
}