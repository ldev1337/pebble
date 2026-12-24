#include "ulib.h"
static int isdot(const char *s) {
    usize n = strlen(s);
    while (n > 1 && s[n - 1] == '/') n--;
    const char *b = s;
    for (usize i = 0; i < n; i++)
        if (s[i] == '/') b = s + i + 1;
    usize z = (usize)(s + n - b);
    return (z == 1 && b[0] == '.') || (z == 2 && b[0] == '.' && b[1] == '.');
}
static int isroot(const char *s) {
    char p[KPATH_MAX];
    return !abspath(s, p, sizeof p) && !strcmp(p, "/");
}
static int confirm(const char *what, const char *path) {
    char q[KPATH_MAX + 64];
    strlcpy(q, "rm: ", sizeof q);
    append(q, sizeof q, what);
    append(q, sizeof q, " '");
    append(q, sizeof q, path);
    append(q, sizeof q, "'? ");
    return ask_yesno(q);
}
static int dir_names(const char *path, char (**names)[128], usize *count) {
    struct kdirent d;
    char (*v)[128] = 0;
    usize n = 0, cap = 0;
    for (int i = 0;; i++) {
        int r = readdir(path, i, &d);
        if (r == E_NOENT) break;
        if (r) {
            free(v);
            return r;
        }
        if (!strcmp(d.name, ".") || !strcmp(d.name, "..")) continue;
        if (n == cap) {
            usize nc = cap ? cap * 2 : 8;
            if (nc < cap || nc > (~(usize)0) / sizeof *v) {
                free(v);
                return E_NOMEM;
            }
            void *p = realloc(v, nc * sizeof *v);
            if (!p) {
                free(v);
                return E_NOMEM;
            }
            v = p;
            cap = nc;
        }
        strlcpy(v[n++], d.name, sizeof *v);
    }
    *names = v;
    *count = n;
    return 0;
}
static int rm_inner(const char *path, int recursive, int force, int inter, int verb) {
    if (isdot(path) || isroot(path)) {
        errmsg("rm", path, "refusing to remove '.' , '..' or root");
        return 1;
    }
    struct kstat st;
    int r = lstat(path, &st);
    if (r) {
        if (force && r == E_NOENT) return 0;
        errfile("rm", path, r);
        return 1;
    }
    int rc = 0;
    if (st.type == KT_DIR) {
        if (!recursive) {
            errfile("rm", path, E_ISDIR);
            return 1;
        }
        char (*names)[128] = 0;
        usize n = 0;
        r = dir_names(path, &names, &n);
        if (r) {
            errfile("rm", path, r);
            return 1;
        }
        /* POSIX permits skipping the first prompt for empty directories. */
        if (inter && n && !confirm("descend into directory", path)) {
            free(names);
            return 0;
        }
        for (usize i = 0; i < n; i++) {
            char *child = malloc(KPATH_MAX);
            if (!child) {
                errfile("rm", path, E_NOMEM);
                rc = 1;
                continue;
            }
            if (path_join(child, KPATH_MAX, path, names[i])) {
                errfile("rm", path, E_NAMETOOLONG);
                rc = 1;
            } else if (rm_inner(child, recursive, force, inter, verb)) rc = 1;
            free(child);
        }
        free(names);
        if (inter && !confirm("remove directory", path)) return rc;
    } else if (inter && !confirm("remove", path)) return 0;
    r = unlink(path);
    if (r) {
        if (force && r == E_NOENT) return rc;
        errfile("rm", path, r);
        return 1;
    }
    if (verb) {
        if (st.type == KT_DIR) printf("removed directory '%s'\n", path);
        else printf("removed '%s'\n", path);
    }
    return rc;
}
static int rm_path(const char *path, int recursive, int force, int inter, int verb) {
    usize n = strlen(path), len = n;
    while (len > 1 && path[len - 1] == '/') len--;
    if (len == n) return rm_inner(path, recursive, force, inter, verb);
    char *p = malloc(len + 1);
    if (!p) {
        errfile("rm", path, E_NOMEM);
        return 1;
    }
    memcpy(p, path, len);
    p[len] = 0;
    int r = rm_inner(p, recursive, force, inter, verb);
    free(p);
    return r;
}
int main(int argc, char **argv) {
    int force = 0, inter = 0, recursive = 0, verb = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++) {
            if (*p == 'f') {
                force = 1;
                inter = 0;
            } else if (*p == 'i') {
                force = 0;
                inter = 1;
            } else if (*p == 'I') {
                force = 0;
                inter = 2;
            } else if (*p == 'r' || *p == 'R') recursive = 1;
            else if (*p == 'v') verb = 1;
            else return die(2, "usage: rm [-fiRrvIv] [--] file...\n");
        }
    }
    int nf = argc - i;
    if (!nf) return force ? 0 : die(2, "usage: rm [-fiRrvIv] [--] file...\n");
    if (inter == 2) {
        int ask = nf > 3;
        if (recursive && !ask) {
            for (int j = i; j < argc; j++) {
                struct kstat st;
                if (!lstat(argv[j], &st) && st.type == KT_DIR) {
                    ask = 1;
                    break;
                }
            }
        }
        if (ask && !ask_yesno("rm: remove all arguments? ")) return 0;
        inter = 0;
    }
    for (; i < argc; i++)
        if (rm_path(argv[i], recursive, force, inter, verb)) rc = 1;
    return rc;
}