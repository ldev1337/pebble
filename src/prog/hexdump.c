#include "ulib.h"

static int die(const char *s) { write(2, s, strlen(s)); return 2; }

static void eopen(const char *fn, int err) {
    write(2, "hexdump: ", 9);
    write(2, fn, strlen(fn));
    write(2, ": ", 2);
    const char *m = strerror(err);
    write(2, m, strlen(m));
    write(2, "\n", 1);
}

static int pnum(const char *s, unsigned long *out) {
    if (!s || !*s) return 0;
    int base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    unsigned long v = 0;
    int ok = 0;
    while (*s) {
        unsigned d = (unsigned)(*s - '0');
        if (d >= 10 && base == 16) {
            if (*s >= 'a' && *s <= 'f') d = (unsigned)(*s - 'a' + 10);
            else if (*s >= 'A' && *s <= 'F') d = (unsigned)(*s - 'A' + 10);
        }
        if (d >= (unsigned)base) break;
        ok = 1;
        v = v * (unsigned long)base + d;
        s++;
    }
    if (!ok) return 0;
    if (*s) {
        if (s[1]) return 0;
        if (*s == 'b') v *= 512UL;
        else if (*s == 'k' || *s == 'K') v *= 1024UL;
        else if (*s == 'm' || *s == 'M') v *= 1048576UL;
        else return 0;
    }
    *out = v;
    return 1;
}

static void dump_line(unsigned long off, const unsigned char *b, int n) {
    printf("%08lx  ", off);
    for (int i = 0; i < 16; i++) {
        if (i < n) printf("%02x ", b[i]);
        else printf("   ");
        if (i == 7) putchar(' ');
    }
    putchar('|');
    for (int i = 0; i < n; i++)
        putchar(b[i] >= 32 && b[i] < 127 ? b[i] : '.');
    printf("|\n");
}

int main(int argc, char **argv) {
    unsigned long max = ~0UL, skip = 0;
    int has_max = 0, verbose = 0, i = 1, rc = 0;

    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i++] + 1; *p; p++) {
            if (*p == 'C') continue;
            else if (*p == 'v') verbose = 1;
            else if (*p == 'n' || *p == 's') {
                char opt = *p;
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                unsigned long val = 0;
                if (!arg || !pnum(arg, &val))
                    return die(opt == 'n' ? "hexdump: invalid length\n" : "hexdump: invalid offset\n");
                if (opt == 'n') { max = val; has_max = 1; }
                else skip = val;
                break;
            } else {
                return die("usage: hexdump [-Cv] [-n length] [-s offset] [file ...]\n");
            }
        }
    }

    unsigned char b[16], prev[16];
    int fill = 0, has_prev = 0, star = 0;
    unsigned long off = 0, rem = max;
    int nfiles = argc - i;

    for (int fi = 0; fi < (nfiles ? nfiles : 1); fi++) {
        if (has_max && !rem) break;
        const char *fn = nfiles ? argv[i + fi] : "-";
        int is_in = !strcmp(fn, "-");
        int fd = is_in ? 0 : open(fn, O_RDONLY);
        if (fd < 0) { eopen(fn, fd); rc = 1; continue; }

        while (!has_max || rem > 0) {
            if (skip > 0) {
                int want = skip < 16 ? (int)skip : 16;
                long r = read(fd, b, want);
                if (r <= 0) { if (r < 0) { eopen(fn, (int)r); rc = 1; } break; }
                skip -= (unsigned long)r;
                off += (unsigned long)r;
                continue;
            }
            int want = 16 - fill;
            if (has_max && rem < (unsigned long)want) want = (int)rem;
            long r = read(fd, b + fill, want);
            if (r <= 0) { if (r < 0) { eopen(fn, (int)r); rc = 1; } break; }
            fill += (int)r;
            if (has_max) rem -= (unsigned long)r;

            if (fill == 16) {
                if (!verbose && has_prev && !memcmp(b, prev, 16)) {
                    if (!star) { printf("*\n"); star = 1; }
                } else {
                    dump_line(off, b, 16);
                    memcpy(prev, b, 16);
                    has_prev = 1;
                    star = 0;
                }
                off += 16;
                fill = 0;
            }
        }
        if (!is_in) close(fd);
    }

    if (fill > 0) {
        dump_line(off, b, fill);
        off += (unsigned long)fill;
        has_prev = 1;
    }
    if (has_prev) printf("%08lx\n", off);
    return rc;
}