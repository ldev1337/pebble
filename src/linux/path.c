#include "linux.h"
/* Path resolution with POSIX symlink semantics (the VFS only follows a final link). base must be an
 * already resolved absolute directory; follow also resolves a link in the last component. */
int lx_walk(const char *base, const char *p, int follow, char *out) {
    char rest[2 * KPATH_MAX], tgt[2 * KPATH_MAX];
    if (strlen(p) >= KPATH_MAX) return E_NAMETOOLONG;
    if (!*p) return E_NOENT;
    strlcpy(rest, p, sizeof rest);
    strlcpy(out, *p == '/' ? "/" : base, KPATH_MAX);
    char *s = rest;
    for (int depth = 0;;) {
        while (*s == '/') s++;
        if (!*s) return 0;
        char *e = s;
        while (*e && *e != '/') e++;
        usize l = (usize)(e - s), o = strlen(out);
        if (l == 2 && s[0] == '.' && s[1] == '.') {
            while (o > 1 && out[o - 1] != '/') o--;
            out[o > 1 ? o - 1 : 1] = 0;
        } else if (l != 1 || *s != '.') {
            if (o + l + 2 > KPATH_MAX) return E_NAMETOOLONG;
            if (o > 1) out[o++] = '/';
            memcpy(out + o, s, l);
            out[o + l] = 0;
            struct vnode vn;
            if (!vfs_lstat(out, &vn)) {
                if (vn.type == KT_LINK && (*e || follow)) {
                    long n = vfs_readlink(out, tgt, KPATH_MAX - 1);
                    if (n < 0) return (int)n;
                    if (++depth > 16) return E_LOOP;
                    ksnprintf(tgt + n, sizeof tgt - (usize)n, "%s", e);
                    if (*tgt == '/') out[1] = 0;
                    else out[o > 1 ? o - 1 : 1] = 0;
                    strlcpy(rest, tgt, sizeof rest);
                    s = rest;
                    continue;
                }
                if (*e && vn.type == KT_FILE) return E_NOTDIR;
            }
        }
        s = e;
    }
}
