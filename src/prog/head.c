#include "ulib.h"
static int run(int fd, long n, int bytes, int from_end) {
    if (from_end) {
        usize len = 0;
        char *b = readfd(fd, &len);
        if (!b) return 1;
        usize end = len;
        if (bytes) end = (usize)n < len ? len - (usize)n : 0;
        else
            for (long k = 0; k < n && end; k++) {
                if (end && b[end - 1] == '\n') end--;
                while (end && b[end - 1] != '\n') end--;
            }
        int r = writeall(1, b, end) < 0;
        free(b);
        return r;
    }
    char *b = malloc(4096);
    if (!b) return 1;
    long r = 0;
    while (n > 0 && (r = read(fd, b, bytes ? (usize)n < 4096 ? (usize)n : 4096 : 4096)) > 0) {
        usize out = (usize)r;
        if (!bytes) {
            usize i = 0;
            while (i < out && n) {
                if (b[i++] == '\n') n--;
            }
            out = i;
        }
        if (writeall(1, b, out) < 0) {
            free(b);
            return 1;
        }
        if (bytes) n -= (long)out;
    }
    free(b);
    return r < 0;
    return r < 0;
}
int main(int argc, char **argv) {
    long n = 10;
    int bytes = 0, neg = 0, hdr = -1, i = 1, rc = 0;
    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        char *p = argv[i++];
        if ((unsigned)(p[1] - '0') < 10) {
            if (!parse_long(p + 1, &n) || n < 0) return die(2, "head: invalid count\n");
            continue;
        }
        for (p++; *p; p++)
            if (*p == 'q') hdr = 0;
            else if (*p == 'v') hdr = 1;
            else if (*p == 'n' || *p == 'c') {
                bytes = *p == 'c';
                const char *a = p[1] ? p + 1 : i < argc ? argv[i++] : 0;
                long v;
                if (!a || !parse_long(a, &v)) return die(2, "head: invalid count\n");
                if (v == (-((long)(~0UL >> 1)) - 1)) return die(2, "head: count out of range\n");
                neg = v < 0 || a[0] == '-';
                n = v < 0 ? -v : v;
                break;
            } else return die(2, "usage: head [-qv] [-n count | -c count] [file ...]\n");
    }
    if (i == argc) {
        if (hdr == 1) printf("==> standard input <==\n");
        return run(0, n, bytes, neg);
    }
    for (int f = 0; i < argc; i++, f++) {
        int si = !strcmp(argv[i], "-"), fd = si ? 0 : open(argv[i], O_RDONLY), many = hdr >= 0 ? hdr : argc - i > 1;
        if (fd < 0) {
            errfile("head", argv[i], fd);
            rc = 1;
            continue;
        }
        if (many) printf("%s==> %s <==\n", f ? "\n" : "", si ? "standard input" : argv[i]);
        if (run(fd, n, bytes, neg)) {
            die(1, "head: read/write error\n");
            rc = 1;
        }
        if (!si) close(fd);
    }
    return rc;
}
