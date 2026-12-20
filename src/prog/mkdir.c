#include "ulib.h"
static int makepath(const char *s, int parents, int *created) {
    *created = 0;
    char p[256];
    if (!*s || strlen(s) >= sizeof p) return E_INVAL;
    strlcpy(p, s, sizeof p);
    if (!parents) {
        struct vnode v;
        if (!vfs_stat(p, &v)) return E_EXIST;
        int r = mkdir(p);
        if (!r) *created = 1;
        return r;
    }
    usize n = strlen(p);
    while (n > 1 && p[n - 1] == '/') p[--n] = 0;
    for (char *q = p + 1; *q; q++)
        if (*q == '/') {
            *q = 0;
            struct vnode v;
            int r = vfs_stat(p, &v);
            if (r) {
                r = mkdir(p);
                if (r) {
                    *q = '/';
                    return r;
                }
            } else if (v.type != KT_DIR) {
                *q = '/';
                return E_NOTDIR;
            }
            *q = '/';
        }
    struct vnode v;
    int r = vfs_stat(p, &v);
    if (!r) return v.type == KT_DIR ? 0 : E_NOTDIR;
    r = mkdir(p);
    if (!r) *created = 1;
    return r;
}
int main(int argc, char **argv) {
    int parents = 0, verb = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'p') parents = 1;
            else if (*p == 'v') verb = 1;
            else return die(2, "usage: mkdir [-pv] [--] directory...\n");
    }
    if (i == argc) return die(2, "usage: mkdir [-pv] [--] directory...\n");
    for (; i < argc; i++) {
        int made, r = makepath(argv[i], parents, &made);
        if (r) {
            errfile("mkdir", argv[i], r);
            rc = 1;
        } else if (verb && made) printf("mkdir: created directory '%s'\n", argv[i]);
    }
    return rc;
}
