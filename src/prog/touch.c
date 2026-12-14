#include "ulib.h"

static int die(const char *s) { write(2, s, strlen(s)); return 2; }

static void emsg(const char *fn, int err) {
    const char *m = strerror(err);
    write(2, "touch: ", 7);
    write(2, fn, strlen(fn));
    write(2, ": ", 2);
    write(2, m, strlen(m));
    write(2, "\n", 1);
}

int main(int argc, char **argv) {
    int nocreate = 0, i = 1, rc = 0;
    const char *ref = 0;

    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i] + 1; *p; p++) {
            if (*p == 'c') nocreate = 1;
            else if (*p == 'a' || *p == 'm' || *p == 'f') continue;
            else if (*p == 'r' || *p == 't' || *p == 'd') {
                char opt = *p;
                const char *arg = p[1] ? p + 1 : (i + 1 < argc ? argv[++i] : 0);
                if (!arg) return die("usage: touch [-acfm] [-r file] [-t stamp] file...\n");
                if (opt == 'r') ref = arg;
                break;
            } else return die("usage: touch [-acfm] [-r file] [-t stamp] file...\n");
        }
    }

    if (i >= argc) return die("usage: touch [-acfm] [-r file] [-t stamp] file...\n");

    struct vnode vn;
    if (ref) {
        int r = vfs_stat(ref, &vn);
        if (r < 0) { emsg(ref, r); return 1; }
    }

    for (; i < argc; i++) {
        const char *fn = argv[i];
        if (nocreate && vfs_stat(fn, &vn) < 0) continue;
        int fd = open(fn, O_WRONLY | O_CREAT);
        if (fd < 0) {
            if (vfs_stat(fn, &vn) < 0) { emsg(fn, fd); rc = 1; }
            continue;
        }
        close(fd);
    }
    return rc;
}