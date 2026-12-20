#include "ulib.h"
static int copy(const char *src, const char *dst, int mode, int verb) {
    char a[256], b[256];
    if (!strcmp(src, dst) || (!abspath(src, a, sizeof a) && !abspath(dst, b, sizeof b) && !strcmp(a, b))) {
        errmsg("cp", src, "are the same file");
        return 1;
    }
    struct vnode v;
    if (!vfs_stat(dst, &v)) {
        if (mode == 'n') return 0;
        if (mode == 'i') {
            char q[320];
            strlcpy(q, "cp: overwrite '", sizeof q);
            append(q, sizeof q, dst);
            append(q, sizeof q, "'? ");
            if (!ask_yesno(q)) return 0;
        }
    }
    int in = open(src, O_RDONLY);
    if (in < 0) {
        errfile("cp", src, in);
        return 1;
    }
    if (mode == 'f') unlink(dst);
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC);
    if (out < 0) {
        errfile("cp", dst, out);
        close(in);
        return 1;
    }
    long r = copyfd(in, out);
    int ci = close(in), co = close(out);
    if (r < 0 || co < 0) {
        unlink(dst);
        errmsg("cp", dst, "copy failed");
        return 1;
    }
    if (ci < 0) {
        errfile("cp", src, ci);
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
            else return die(2, "usage: cp [-finv] [--] source... target\n");
    }
    int ns = argc - i - 1;
    if (ns < 1) return die(2, "usage: cp [-finv] [--] source... target\n");
    const char *dst = argv[argc - 1];
    usize dl = strlen(dst);
    int dir = is_dir(dst);
    if ((ns > 1 || (dl && dst[dl - 1] == '/')) && !dir) {
        errmsg("cp", dst, "not a directory");
        return 1;
    }
    for (int j = 0; j < ns; j++) {
        const char *src = argv[i + j];
        struct vnode v;
        if (!vfs_stat(src, &v) && v.type == KT_DIR) {
            errmsg("cp", src, "omitting directory");
            rc = 1;
            continue;
        }
        if (!dir) {
            if (copy(src, dst, mode, verb)) rc = 1;
            continue;
        }
        char base[128], path[256];
        base_name(src, base, sizeof base);
        if (!*base || path_join(path, sizeof path, dst, base)) {
            errmsg("cp", src, "name too long");
            rc = 1;
            continue;
        }
        if (copy(src, path, mode, verb)) rc = 1;
    }
    return rc;
}
