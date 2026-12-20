#include "ulib.h"
static u8 buf[4096];
int main(int argc, char **argv) {
    int append_mode = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'a') append_mode = 1;
            else return die(2, "usage: tee [-a] [file...]\n");
    }
    int nf = argc - i, *fds = nf ? malloc((usize)nf * sizeof *fds) : 0;
    if (nf && !fds) return 1;
    for (int j = 0; j < nf; j++) {
        fds[j] = open(argv[i + j], O_WRONLY | O_CREAT | (append_mode ? O_APPEND : O_TRUNC));
        if (fds[j] < 0) {
            errfile("tee", argv[i + j], fds[j]);
            rc = 1;
        }
    }
    for (;;) {
        long n = read(0, buf, sizeof buf);
        if (n <= 0) {
            if (n < 0) {
                die(1, "tee: read error\n");
                rc = 1;
            }
            break;
        }
        if (writeall(1, buf, (usize)n) < 0) {
            die(1, "tee: write error\n");
            rc = 1;
            break;
        }
        for (int j = 0; j < nf; j++)
            if (fds[j] >= 0 && writeall(fds[j], buf, (usize)n) < 0) {
                errfile("tee", argv[i + j], E_IO);
                close(fds[j]);
                fds[j] = -1;
                rc = 1;
            }
    }
    for (int j = 0; j < nf; j++)
        if (fds[j] >= 0 && close(fds[j]) < 0) rc = 1;
    free(fds);
    return rc;
}
