#include "ulib.h"
static void report(usize l, usize w, usize b, usize c, usize m, int fl, int fw, int fb, int fc, int fm,
                   const char *name) {
    if (fl) printf("%7lu", l);
    if (fw) printf("%s%7lu", fl ? " " : "", w);
    if (fb) printf("%s%7lu", (fl || fw) ? " " : "", b);
    if (fc) printf("%s%7lu", (fl || fw || fb) ? " " : "", c);
    if (fm) printf("%s%7lu", (fl || fw || fb || fc) ? " " : "", m);
    if (name) printf(" %s", name);
    putchar('\n');
}
int main(int argc, char **argv) {
    int l = 0, w = 0, b = 0, c = 0, m = 0, i = 1, rc = 0;
    usize tl = 0, tw = 0, tb = 0, tc = 0, tm = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'l') l = 1;
            else if (*p == 'w') w = 1;
            else if (*p == 'c') b = 1;
            else if (*p == 'm') c = 1;
            else if (*p == 'L') m = 1;
            else return die(2, "usage: wc [-lwmcL] [file...]\n");
    }
    if (!l && !w && !b && !c && !m) l = w = b = 1;
    int nf = argc - i;
    for (int f = 0; f < (nf ? nf : 1); f++) {
        const char *fn = nf ? argv[i + f] : 0;
        int si = !fn || !strcmp(fn, "-"), fd = si ? 0 : open(fn, O_RDONLY);
        if (fd < 0) {
            errfile("wc", fn, fd);
            rc = 1;
            continue;
        }
        usize nl = 0, nw = 0, nb = 0, nc = 0, mx = 0, cur = 0;
        int in = 0;
        unsigned char *buf = malloc(512);
        long r;
        if (!buf) {
            if (!si) close(fd);
            return die(1, "wc: out of memory\n");
        }
        while ((r = read(fd, buf, 512)) > 0)
            for (long j = 0; j < r; j++) {
                unsigned char x = buf[j];
                nb++;
                if ((x & 0xc0) != 0x80) nc++;
                int ws = x == ' ' || (x >= '\t' && x <= '\r');
                if (!ws && !in) nw++;
                in = !ws;
                if (x == '\n') {
                    nl++;
                    if (cur > mx) mx = cur;
                    cur = 0;
                } else cur++;
            }
        free(buf);
        if (r < 0) {
            if (!si) close(fd);
            errfile("wc", si ? "standard input" : fn, E_IO);
            rc = 1;
            continue;
        }
        if (!si) close(fd);
        if (cur > mx) mx = cur;
        report(nl, nw, nb, nc, mx, l, w, b, c, m, fn);
        tl += nl;
        tw += nw;
        tb += nb;
        tc += nc;
        if (mx > tm) tm = mx;
    }
    if (nf > 1) { report(tl, tw, tb, tc, tm, l, w, b, c, m, "total"); }
    return rc;
}
