#include "ulib.h"
static int die(const char *s) { write(2, s, strlen(s)); return 2; }
static i64 pnum(const char *s, int *rel) {
    if (*s == '-' || *s == '+') { if (rel) *rel = (*s == '-'); s++; }
    if ((unsigned)(*s - '0') >= 10) return -1;
    i64 v = 0;
    while ((unsigned)(*s - '0') < 10) v = v * 10 + (*s++ - '0');
    return *s ? -1 : v;
}
static int run(int fd, i64 n, int bytes, int neg) {
    if (neg) {
        usize len = 0; char *b = readfd(fd, &len);
        if (!b) return 1;
        usize end = len;
        if (bytes) end = (usize)n < len ? len - (usize)n : 0;
        else if (n) {
            i64 nl = (len && b[len - 1] == '\n') ? -1 : 0;
            while (end > 0 && !(b[end - 1] == '\n' && ++nl == n)) end--;
        }
        if (end) write(1, b, end);
        free(b);
        return 0;
    }
    char b[512]; i64 c = 0; int r = 0, o;
    while (c < n && (r = read(fd, b, bytes && n - c < 512 ? (int)(n - c) : 512)) > 0) {
        for (o = 0; o < r && c < n; o++) if (bytes || b[o] == '\n') c++;
        write(1, b, o);
    }
    return r < 0;
}
int main(int argc, char **argv) {
    i64 n = 10; int bytes = 0, neg = 0, hdr = -1, i = 1, rc = 0;
    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        char *p = argv[i++];
        if ((unsigned)(p[1] - '0') < 10) {
            neg = 0;
            if ((n = pnum(p + 1, 0)) < 0) return die("head: invalid count\n");
            continue;
        }
        for (p++; *p; p++)
            if (*p == 'q') hdr = 0;
            else if (*p == 'v') hdr = 1;
            else if (*p == 'n' || *p == 'c') {
                bytes = (*p == 'c'); neg = 0;
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                if (!arg || (n = pnum(arg, &neg)) < 0) return die("head: invalid count\n");
                break;
            } else return die("usage: head [-qv] [-n count | -c count] [file ...]\n");
    }
    if (i == argc) { if (hdr == 1) printf("==> standard input <==\n"); return run(0, n, bytes, neg); }
    for (int m = hdr >= 0 ? hdr : (argc - i > 1), f = 1; i < argc; i++, f = 0) {
        int is_in = !strcmp(argv[i], "-"), fd = is_in ? 0 : open(argv[i], O_RDONLY);
        if (fd < 0) { write(2, "head: cannot open file\n", 23); rc = 1; continue; }
        if (m) printf("%s==> %s <==\n", f ? "" : "\n", is_in ? "standard input" : argv[i]);
        if (run(fd, n, bytes, neg)) rc = 1;
        if (fd) close(fd);
    }
    return rc;
}