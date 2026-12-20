#include "ulib.h"
static int run(int fd, long n, int bytes, int from) {
    if (!from && !n) return 0;
    usize len = 0, st = 0;
    char *b = readfd(fd, &len);
    if (!b) return 1;
    if (from) {
        if (bytes) st = n > 1 && ((usize)(n - 1) < len) ? (usize)(n - 1) : n > 1 ? len : 0;
        else
            for (long ln = 1; st < len && ln < n;)
                if (b[st++] == '\n') ln++;
    } else if (!n) st = len;
    else if (bytes) st = (usize)n < len ? len - (usize)n : 0;
    else {
        st = len;
        if (st && b[st - 1] == '\n') st--;
        long nl = 0;
        while (st > 0 && !(b[st - 1] == '\n' && ++nl == n)) st--;
    }
    int r = writeall(1, b + st, len - st) < 0;
    free(b);
    return r;
}
int main(int argc, char **argv) {
    long n = 10;
    int bytes = 0, from = 0, hdr = -1, i = 1, rc = 0;
    while (i < argc && ((argv[i][0] == '-' || argv[i][0] == '+') && argv[i][1])) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        char *p = argv[i++];
        if (p[0] == '+' || (unsigned)(p[1] - '0') < 10) {
            long v;
            if (!parse_long(p, &v)) return die(2, "tail: invalid count\n");
            from = p[0] == '+';
            if (v == (-((long)(~0UL >> 1)) - 1)) return die(2, "tail: count out of range\n");
            n = v < 0 ? -v : v;
            continue;
        }
        for (p++; *p; p++)
            if (*p == 'q') hdr = 0;
            else if (*p == 'v') hdr = 1;
            else if (*p == 'n' || *p == 'c') {
                bytes = *p == 'c';
                const char *a = p[1] ? p + 1 : i < argc ? argv[i++] : 0;
                long v;
                if (!a || !parse_long(a, &v)) return die(2, "tail: invalid count\n");
                from = a[0] == '+';
                if (v == (-((long)(~0UL >> 1)) - 1)) return die(2, "tail: count out of range\n");
                n = v < 0 ? -v : v;
                break;
            } else return die(2, "usage: tail [-qv] [-n count | -c count] [file ...]\n");
    }
    if (i == argc) {
        if (hdr == 1) printf("==> standard input <==\n");
        return run(0, n, bytes, from);
    }
    for (int f = 0; i < argc; i++, f++) {
        int si = !strcmp(argv[i], "-"), fd = si ? 0 : open(argv[i], O_RDONLY), many = hdr >= 0 ? hdr : argc - i > 1;
        if (fd < 0) {
            errfile("tail", argv[i], fd);
            rc = 1;
            continue;
        }
        if (many) printf("%s==> %s <==\n", f ? "\n" : "", si ? "standard input" : argv[i]);
        if (run(fd, n, bytes, from)) {
            die(1, "tail: read/write error\n");
            rc = 1;
        }
        if (!si) close(fd);
    }
    return rc;
}
