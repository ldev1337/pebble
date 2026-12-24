#include "ulib.h"
static unsigned tmp_seq;
static int isdot(const char *s) {
    usize n = strlen(s);
    while (n > 1 && s[n - 1] == '/') n--;
    const char *b = s;
    for (usize i = 0; i < n; i++)
        if (s[i] == '/') b = s + i + 1;
    usize z = (usize)(s + n - b);
    return (z == 1 && b[0] == '.') || (z == 2 && b[0] == '.' && b[1] == '.');
}
static int below(const char *p, const char *d) {
    usize n = strlen(d);
    return !strcmp(d, "/") ? (p[0] == '/' && p[1]) : !strncmp(p, d, n) && p[n] == '/';
}
static int list_names(const char *path, char (**out)[128], usize *count) {
    char (*v)[128] = 0;
    usize n = 0, cap = 0;
    for (int i = 0;; i++) {
        struct kdirent d;
        int r = readdir(path, i, &d);
        if (r == E_NOENT) break;
        if (r) {
            free(v);
            return r;
        }
        if (!strcmp(d.name, ".") || !strcmp(d.name, "..")) continue;
        if (n == cap) {
            if (cap > (~(usize)0) / 2 / sizeof *v) {
                free(v);
                return E_NOMEM;
            }
            usize nc = cap ? cap * 2 : 8;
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
    *out = v;
    *count = n;
    return 0;
}
static void attr_warning(const char *path, int r) {
    if (r) errfile("mv", path, r);
}
static int remove_node(const char *path) {
    struct kstat st;
    int r = lstat(path, &st);
    if (r) return r;
    if (st.type == KT_DIR) {
        char (*names)[128];
        usize n;
        r = list_names(path, &names, &n);
        if (r) return r;
        for (usize i = 0; i < n; i++) {
            char child[KPATH_MAX];
            if (path_join(child, sizeof child, path, names[i])) {
                r = E_NAMETOOLONG;
                break;
            }
            r = remove_node(child);
            if (r) break;
        }
        free(names);
        if (r) return r;
    }
    return unlink(path);
}
static int copy_node(const char *src, const char *dst, int *created) {
    struct kstat st;
    int r = lstat(src, &st);
    if (r) return r;
    if (created) *created = 0;
    if (st.type == KT_LINK) {
        char target[KPATH_MAX];
        long n = readlink(src, target, sizeof target);
        if (n < 0) return (int)n;
        if ((usize)n >= sizeof target) return E_NAMETOOLONG;
        target[n] = 0;
        r = symlink(target, dst);
        if (!r && created) *created = 1;
        return r;
    }
    if (st.type == KT_DIR) {
        r = mkdir(dst);
        if (r) return r;
        if (created) *created = 1;
        char (*names)[128];
        usize n;
        r = list_names(src, &names, &n);
        if (r) return r;
        for (usize i = 0; i < n; i++) {
            char a[KPATH_MAX], b[KPATH_MAX];
            if (path_join(a, sizeof a, src, names[i]) || path_join(b, sizeof b, dst, names[i])) {
                r = E_NAMETOOLONG;
                break;
            }
            r = copy_node(a, b, 0);
            if (r) break;
        }
        free(names);
        if (r) return r;
        attr_warning(dst, chmod(dst, st.mode & 07777));
        return 0;
    }
    if (st.type != KT_FILE) return E_INVAL;
    int in = open(src, O_RDONLY);
    if (in < 0) return in;
    int out = open(dst, O_WRONLY | O_CREAT | O_EXCL);
    if (out < 0) {
        close(in);
        return out;
    }
    if (created) *created = 1;
    long cr = copyfd(in, out);
    int ci = close(in), co = close(out);
    if (cr < 0) return (int)cr;
    if (ci < 0) return ci;
    if (co < 0) return co;
    attr_warning(dst, chmod(dst, st.mode & 07777));
    return 0;
}
static int stage_path(const char *dst, char *out) {
    char parent[KPATH_MAX], name[40], pid[24], seq[24];
    usize n = strlen(dst), s;
    while (n > 1 && dst[n - 1] == '/') n--;
    s = n;
    while (s && dst[s - 1] != '/') s--;
    if (!s) strlcpy(parent, ".", sizeof parent);
    else if (s == 1) strlcpy(parent, "/", sizeof parent);
    else {
        memcpy(parent, dst, s - 1);
        parent[s - 1] = 0;
    }
    strlcpy(name, ".mv.", sizeof name);
    utoa((unsigned long)getpid(), 10, pid, sizeof pid);
    utoa(tmp_seq++, 10, seq, sizeof seq);
    append(name, sizeof name, pid);
    append(name, sizeof name, ".");
    append(name, sizeof name, seq);
    return path_join(out, KPATH_MAX, parent, name) ? E_NAMETOOLONG : 0;
}
static int cross_move(const char *src, const char *dst, const struct kstat *sv, const struct kstat *dv, int exists) {
    if (exists) {
        if (sv->type == KT_DIR && dv->type != KT_DIR) return E_NOTDIR;
        if (sv->type != KT_DIR && dv->type == KT_DIR) return E_ISDIR;
    }
    for (int i = 0; i < 32; i++) {
        char tmp[KPATH_MAX];
        int r = stage_path(dst, tmp);
        if (r) return r;
        int made = 0;
        r = copy_node(src, tmp, &made);
        if (r == E_EXIST && !made) continue;
        if (r) {
            if (made) {
                int cr = remove_node(tmp);
                if (cr) errfile("mv", tmp, cr);
            }
            return r;
        }
        r = rename(tmp, dst);
        if (r) {
            int cr = remove_node(tmp);
            if (cr) errfile("mv", tmp, cr);
            return r;
        }
        return remove_node(src);
    }
    return E_EXIST;
}
static int resolve_dir(const char *path, char *out) {
    char cur[KPATH_MAX], next[KPATH_MAX], par[KPATH_MAX];
    int r = abspath(path, cur, sizeof cur);
    if (r) return r;
    for (int i = 0; i < 8; i++) {
        struct kstat st;
        r = lstat(cur, &st);
        if (r) return r;
        if (st.type != KT_LINK) {
            if (st.type != KT_DIR) return E_NOTDIR;
            strlcpy(out, cur, KPATH_MAX);
            return 0;
        }
        char target[KPATH_MAX];
        long n = readlink(cur, target, sizeof target);
        if (n < 0) return (int)n;
        if ((usize)n >= sizeof target) return E_NAMETOOLONG;
        target[n] = 0;
        if (target[0] == '/') r = abspath(target, next, sizeof next);
        else {
            strlcpy(par, cur, sizeof par);
            char *p = par + strlen(par);
            while (p > par && *p != '/') p--;
            if (p == par) {
                par[0] = '/';
                par[1] = 0;
            } else *p = 0;
            if (path_join(next, sizeof next, par, target)) return E_NAMETOOLONG;
            r = abspath(next, par, sizeof par);
            if (!r) strlcpy(next, par, sizeof next);
        }
        if (r) return r;
        strlcpy(cur, next, sizeof cur);
    }
    return E_LOOP;
}
static int confirm(const char *path) {
    char q[KPATH_MAX + 32];
    strlcpy(q, "mv: overwrite '", sizeof q);
    append(q, sizeof q, path);
    append(q, sizeof q, "'? ");
    return ask_yesno(q);
}
static int move(const char *src, const char *dst, int mode, int verb) {
    char a[KPATH_MAX], b[KPATH_MAX];
    int r = abspath(src, a, sizeof a);
    if (r) {
        errfile("mv", src, r);
        return 1;
    }
    r = abspath(dst, b, sizeof b);
    if (r) {
        errfile("mv", dst, r);
        return 1;
    }
    if (isdot(src) || !strcmp(a, "/")) {
        errmsg("mv", src, "refusing to move '.' , '..' or root");
        return 1;
    }
    struct kstat sv, dv;
    r = lstat(a, &sv);
    if (r) {
        errfile("mv", src, r);
        return 1;
    }
    if (!strcmp(a, b)) return 0;
    if (sv.type == KT_DIR && sv.ino == 1) {
        errmsg("mv", src, "cannot move a filesystem root");
        return 1;
    }
    if (sv.type == KT_DIR && below(b, a)) {
        errmsg("mv", src, "cannot move a directory into itself");
        return 1;
    }
    int dr = lstat(b, &dv), exists = !dr;
    if (dr && dr != E_NOENT) {
        errfile("mv", dst, dr);
        return 1;
    }
    if (mode == 'n' && exists) return 0;
    if (mode == 'i' && exists && !confirm(dst)) return 0;
    r = rename(a, b);
    if (r == E_EXDEV) r = cross_move(a, b, &sv, &dv, exists);
    if (r) {
        errfile("mv", src, r);
        return 1;
    }
    if (verb) printf("'%s' -> '%s'\n", src, dst);
    return 0;
}
static int get_base(const char *s, char *out, usize cap) {
    usize n = strlen(s);
    while (n > 1 && s[n - 1] == '/') n--;
    usize i = n;
    while (i && s[i - 1] != '/') i--;
    usize z = n - i;
    if (!z) return E_INVAL;
    if (z >= cap) return E_NAMETOOLONG;
    memcpy(out, s + i, z);
    out[z] = 0;
    return 0;
}
int main(int argc, char **argv) {
    int mode = 0, verb = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++) {
            if (*p == 'f' || *p == 'i' || *p == 'n') mode = *p;
            else if (*p == 'v') verb = 1;
            else return die(2, "usage: mv [-finv] [--] source... target\n");
        }
    }
    int ns = argc - i - 1;
    if (ns < 1) return die(2, "usage: mv [-finv] [--] source... target\n");
    const char *dst = argv[argc - 1];
    usize dl = strlen(dst);
    struct kstat dv;
    int dir = !stat(dst, &dv) && dv.type == KT_DIR;
    if ((ns > 1 || (dl && dst[dl - 1] == '/')) && !dir) return die(1, "mv: target is not a directory\n");
    char dirpath[KPATH_MAX];
    if (dir) {
        int r = resolve_dir(dst, dirpath);
        if (r) {
            errfile("mv", dst, r);
            return 1;
        }
    }
    for (int j = 0; j < ns; j++) {
        const char *src = argv[i + j];
        if (!dir) {
            if (move(src, dst, mode, verb)) rc = 1;
            continue;
        }
        char name[128], path[KPATH_MAX];
        int r = get_base(src, name, sizeof name);
        if (!r && path_join(path, sizeof path, dirpath, name)) r = E_NAMETOOLONG;
        if (r) {
            errfile("mv", src, r);
            rc = 1;
            continue;
        }
        if (move(src, path, mode, verb)) rc = 1;
    }
    return rc;
}