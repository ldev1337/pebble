#include "ulib.h"
static u8 buf[4096];
static void err(const char *a, const char *b, const char *c){
    write(2, a, strlen(a)); write(2, b, strlen(b)); write(2, c, strlen(c));
}
static int wrall(int fd, const u8 *b, usize n){
    for (usize o = 0; o < n; ) { long w = write(fd, b + o, n - o); if (w <= 0) return -1; o += (usize)w; }
    return 0;
}
int main(int argc, char **argv){
    int app = 0, i = 1, ret = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (const char *p = argv[i] + 1; *p; p++) {
            if (*p == 'a') app = 1;
            else if (*p != 'i') { char o[2] = {*p, 0}; err("tee: bad opt: ", o, "\n"); return 1; }
        }
    }

    int nf = argc - i, *fds = nf > 0 ? malloc((usize)nf * sizeof(int)) : 0;
    if (nf > 0 && !fds) return 1;
    for (int j = 0; j < nf; j++) {
        fds[j] = open(argv[i + j], O_WRONLY | O_CREAT | (app ? O_APPEND : O_TRUNC));
        if (fds[j] < 0) { err("tee: ", argv[i + j], ": "); err(strerror(fds[j]), "\n", ""); ret = 1; }
    }
    for (;;) {
        long r = read(0, buf, sizeof buf);
        if (r <= 0) { if (r < 0) { err("tee: read: ", strerror((int)r), "\n"); ret = 1; } break; }
        if (wrall(1, buf, (usize)r) < 0) { ret = 1; break; }
        for (int j = 0; j < nf; j++)
            if (fds[j] >= 0 && wrall(fds[j], buf, (usize)r) < 0) { close(fds[j]); fds[j] = -1; ret = 1; }
    }

    for (int j = 0; j < nf; j++) if (fds[j] >= 0) close(fds[j]);
    free(fds);
    return ret;
}
