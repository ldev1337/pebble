#include "ulib.h"

static void dump_line(unsigned long off, const unsigned char *b, int n) {
    printf("%08lx  ", off);
    for (int i = 0; i < 16; i++) {
        if (i < n) printf("%02x ", b[i]);
        else printf("   ");
        if (i == 7) putchar(' ');
    }
    putchar('|');
    for (int i = 0; i < n; i++) putchar(b[i] >= 32 && b[i] < 127 ? b[i] : '.');
    printf("|\n");
}

int main(int argc, char **argv) {
    unsigned long max = ~0UL, skip = 0;
    int has_max = 0, verbose = 0, i = 1, rc = 0;

    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i++] + 1; *p; p++) {
            if (*p == 'C') continue;
            else if (*p == 'v') verbose = 1;
            else if (*p == 'n' || *p == 's') {
                char opt = *p;
                const char *arg = p[1] ? p + 1 : (i < argc ? argv[i++] : 0);
                unsigned long val = 0;
                if (!arg || !parse_size_auto(arg, &val))
                    return die(2, opt == 'n' ? "hexdump: invalid length\n" : "hexdump: invalid offset\n");
                if (opt == 'n') {
                    max = val;
                    has_max = 1;
                } else skip = val;
                break;
            } else {
                return die(2, "usage: hexdump [-Cv] [-n length] [-s offset] [file ...]\n");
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
        if (fd < 0) {
            errfile("hexdump", fn, fd);
            rc = 1;
            continue;
        }

        while (!has_max || rem > 0) {
            if (skip > 0) {
                int want = skip < 16 ? (int)skip : 16;
                long r = read(fd, b, want);
                if (r <= 0) {
                    if (r < 0) {
                        errfile("hexdump", fn, (int)r);
                        rc = 1;
                    }
                    break;
                }
                skip -= (unsigned long)r;
                off += (unsigned long)r;
                continue;
            }
            int want = 16 - fill;
            if (has_max && rem < (unsigned long)want) want = (int)rem;
            long r = read(fd, b + fill, want);
            if (r <= 0) {
                if (r < 0) {
                    errfile("hexdump", fn, (int)r);
                    rc = 1;
                }
                break;
            }
            fill += (int)r;
            if (has_max) rem -= (unsigned long)r;

            if (fill == 16) {
                if (!verbose && has_prev && !memcmp(b, prev, 16)) {
                    if (!star) {
                        printf("*\n");
                        star = 1;
                    }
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