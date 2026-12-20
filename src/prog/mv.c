#include "ulib.h"
static int move(const char *src, const char *dst, int mode, int verb) {
    char a[256], b[256];
    if (!strcmp(src, dst) || (!abspath(src, a, sizeof a) && !abspath(dst, b, sizeof b) && !strcmp(a, b))) return 0;
    struct vnode v;
    if (!vfs_stat(dst, &v)) {
        if (mode == 'n') return 0;
        if (mode == 'i') {
            char q[320];
            strlcpy(q, "mv: overwrite '", sizeof q);
            append(q, sizeof q, dst);
            append(q, sizeof q, "'? ");
            if (!ask_yesno(q)) return 0;
        }
    }
    int in = open(src, O_RDONLY);
    if (in < 0) {
        errfile("mv", src, in);
        return 1;
    }
    if (mode == 'f') unlink(dst);
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC);
    if (out < 0) {
        errfile("mv", dst, out);
        close(in);
        return 1;
    }
    long r = copyfd(in, out);
    int ci = close(in), co = close(out);
    if (r < 0 || co < 0) {
        unlink(dst);
        die(1, "mv: copy failed\n");
        return 1;
    }
    if (ci < 0) {
        unlink(dst);
        errfile("mv", src, ci);
        return 1;
    }
    r = unlink(src);
    if (r) {
        errfile("mv", src, (int)r);
        return 1;
    }
    if (verb) printf("'%s' -> '%s'\n", src, dst);
    return 0;
}
int main(int argc, char **argv) {
    int mode = 0, verb = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'f' || *p == 'i' || *p == 'n') mode = *p;
            else if (*p == 'v') verb = 1;
            else return die(2, "usage: mv [-finv] [--] source... target\n");
    }
    int ns = argc - i - 1;
    if (ns < 1) return die(2, "usage: mv [-finv] [--] source... target\n");
    const char *dst = argv[argc - 1];
    usize dl = strlen(dst);
    struct vnode v;
    int dir = !vfs_stat(dst, &v) && v.type == KT_DIR;
    if ((ns > 1 || (dl && dst[dl - 1] == '/')) && !dir) return die(1, "mv: target is not a directory\n");
    for (int j = 0; j < ns; j++) {
        const char *src = argv[i + j];
        struct vnode sv;
        if (!vfs_stat(src, &sv) && sv.type == KT_DIR) {
            errfile("mv", src, E_ISDIR);
            rc = 1;
            continue;
        }
        if (!dir) {
            if (move(src, dst, mode, verb)) rc = 1;
            continue;
        }
        char name[128], path[256];
        base_name(src, name, sizeof name);
        if (!*name || path_join(path, sizeof path, dst, name)) {
            errfile("mv", src, E_INVAL);
            rc = 1;
            continue;
        }
        if (move(src, path, mode, verb)) rc = 1;
    }
    return rc;
}
