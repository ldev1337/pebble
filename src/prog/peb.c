#include "ulib.h"
/* peb: Pebble ELF Bundler. Package = one PIE ELF -> /bin/NAME.
 * db line: "name hash size source"; pool (/var/peb/pool) = local repo. */
#define BIN "/bin"
#define POOL "/var/peb/pool"
#define DB "/var/peb/db"
#define USAGE "usage: peb add [-f] SRC|POOL_NAME [NAME] | rm NAME... | ls [PAT] | info NAME | check [PAT] | up [NAME...] | find [PAT]\n"
static int force;
static char buf[512];

/* network hook: download package n into dst (a pool file); 0 = success */
static int fetch(const char *n, const char *dst) {
    (void)n;
    (void)dst;
    return E_NOENT;
}
static int rep(int r, const char *w) {
    if (r) errfile("peb", w, r);
    return r != 0;
}
static int mk(const char *p) { return is_dir(p) ? 0 : mkdir(p); }
static int is(const char *s, const char *n) {
    usize l = strlen(n);
    return !strncmp(s, n, l) && s[l] == ' ';
}
static const char *dbl(const char *d, const char *n) {
    while (d && *d) {
        if (is(d, n)) return d;
        if ((d = strchr(d, '\n'))) d++;
    }
    return 0;
}
/* drop line for n, then append line (if any) */
static int dbset(const char *n, const char *line) {
    char *d = slurp(DB, 0), *o, *p;
    usize cap = (d ? strlen(d) : 0) + (line ? strlen(line) : 0) + 2;
    if (!(o = p = malloc(cap))) {
        free(d);
        return E_NOMEM;
    }
    for (const char *s = d; s && *s;) {
        const char *e = strchr(s, '\n');
        usize k = e ? (usize)(e - s) + 1 : strlen(s);
        if (!is(s, n)) {
            memcpy(p, s, k);
            p += k;
        }
        s += k;
    }
    if (line) {
        usize k = strlen(line);
        memcpy(p, line, k);
        p += k;
        *p++ = '\n';
    }
    int fd = open(DB, O_WRONLY | O_CREAT | O_TRUNC), r = fd;
    if (fd >= 0) {
        r = writeall(fd, o, (usize)(p - o)) < 0 ? E_IO : 0;
        if (close(fd) < 0) r = E_IO;
    }
    free(o);
    free(d);
    return r;
}
static int iself(const char *p) {
    u8 h[20];
    int fd = open(p, O_RDONLY);
    if (fd < 0) return fd;
    long r = read(fd, h, 20);
    close(fd);
    return r == 20 &&
                   !memcmp(h,
                           "\x7f"
                           "ELF",
                           4) &&
                   h[4] == 2 && h[16] == 3
               ? 0
               : E_NOEXEC;
}
/* copy src->dst (dst may be 0 = hash only), FNV-1a hash + size */
static int put(const char *src, const char *dst, u32 *h, u64 *n) {
    int in = open(src, O_RDONLY), out = -1, e = 0;
    long r;
    if (in < 0) return in;
    if (dst && (out = open(dst, O_WRONLY | O_CREAT | O_TRUNC)) < 0) {
        close(in);
        return out;
    }
    *h = 2166136261u;
    *n = 0;
    while ((r = read(in, buf, sizeof buf)) > 0) {
        for (long i = 0; i < r; i++) *h = (*h ^ (u8)buf[i]) * 16777619u;
        *n += (u64)r;
        if (out >= 0 && writeall(out, buf, (usize)r) < 0) {
            e = E_IO;
            break;
        }
    }
    if (r < 0) e = (int)r;
    close(in);
    if (out >= 0 && close(out) < 0) e = E_IO;
    if (e && dst) unlink(dst);
    return e;
}
static int add(const char *a, const char *nm) {
    char s[64], name[40], dst[48], line[160], hx[12], sz[24];
    struct vnode v;
    u32 h;
    u64 n;
    int r;
    if (strchr(a, '/')) strlcpy(s, a, sizeof s);
    else {
        join3(s, sizeof s, POOL "/", a, "");
        if (vfs_stat(s, &v) && fetch(a, s)) return E_NOENT;
    }
    if ((r = iself(s))) return r;
    base_name(nm ? nm : a, name, sizeof name);
    if (!*name || strlen(name) > 34 || strchr(name, ' ')) return E_INVAL;
    join3(dst, sizeof dst, BIN "/", name, "");
    char *d = slurp(DB, 0);
    int own = dbl(d, name) != 0;
    free(d);
    if (!own && !force && !vfs_stat(dst, &v)) return E_EXIST; /* never clobber unmanaged files */
    if ((r = put(s, dst, &h, &n))) return r;
    utoa(h, 16, hx, sizeof hx);
    utoa(n, 10, sz, sizeof sz);
    join3(line, sizeof line, name, " ", hx);
    append(line, sizeof line, " ");
    append(line, sizeof line, sz);
    append(line, sizeof line, " ");
    append(line, sizeof line, s);
    if ((r = dbset(name, line))) return r;
    printf("%s %s (%s bytes)\n", own ? "updated" : "installed", name, sz);
    return 0;
}
static int rm(const char *n) {
    char *d = slurp(DB, 0), p[48];
    int r = dbl(d, n) ? 0 : E_NOENT; /* only managed packages can be removed */
    free(d);
    if (r) return r;
    join3(p, sizeof p, BIN "/", n, "");
    unlink(p);
    return dbset(n, 0);
}
/* m: 0 ls (substring) 1 info (exact) 2 check (substring) 3 up (exact) */
static int walk(int m, const char *q) {
    char *d = slurp(DB, 0), *p = d, *l;
    int rc = 0, cnt = 0;
    while (p && (l = nextline(&p))) {
        char *a = tok(&l), *h = tok(&l), *z = tok(&l), *s = tok(&l), path[48];
        if (!s || (q && (m & 1 ? strcmp(a, q) : !strstr(a, q)))) continue;
        cnt++;
        join3(path, sizeof path, BIN "/", a, "");
        if (m == 0) printf("%-20s %8s  %s\n", a, z, s);
        else if (m == 1) printf("name   %s\npath   %s\nsize   %s bytes\nhash   %s\nsource %s\n", a, path, z, h, s);
        else if (m == 2) {
            u32 x;
            u64 n;
            char hx[12];
            int r = put(path, 0, &x, &n);
            if (!r) utoa(x, 16, hx, sizeof hx);
            const char *st = r ? "MISSING" : strcmp(hx, h) ? "MODIFIED" : "ok";
            printf("%-20s %s\n", a, st);
            rc |= st[0] != 'o';
        } else rc |= rep(add(s, a), a);
    }
    free(d);
    if (!cnt && q) {
        errmsg("peb", q, "not installed");
        return 1;
    }
    if (m == 0) printf("%d package(s)\n", cnt);
    return rc;
}
static int find(const char *q) {
    struct kdirent e;
    char *d = slurp(DB, 0);
    for (int i = 0; !readdir(POOL, i, &e); i++)
        if (!q || strstr(e.name, q)) printf("%c %-20s %8u\n", dbl(d, e.name) ? '*' : ' ', e.name, e.size);
    free(d);
    return 0;
}
int main(int argc, char **argv) {
    const char *c = argc > 1 ? argv[1] : "";
    char **a = argv + 2;
    int n = 0, rc = 0;
    for (int i = 2; i < argc; i++)
        if (!strcmp(argv[i], "-f")) force = 1;
        else a[n++] = argv[i];
    if (mk("/var") || mk("/var/peb") || mk(POOL) || mk(BIN)) return die(1, "peb: cannot create /var/peb\n");
    if (!strcmp(c, "add") || !strcmp(c, "install")) {
        if (n < 1 || n > 2) return die(2, USAGE);
        return rep(add(a[0], n > 1 ? a[1] : 0), a[0]);
    }
    if (!strcmp(c, "rm") || !strcmp(c, "remove")) {
        if (!n) return die(2, USAGE);
        for (int i = 0; i < n; i++) rc |= rep(rm(a[i]), a[i]);
        return rc;
    }
    if (n > 1) return die(2, USAGE);
    const char *q = n ? a[0] : 0;
    if (!strcmp(c, "ls") || !strcmp(c, "list")) return walk(0, q);
    if (!strcmp(c, "info") && q) return walk(1, q);
    if (!strcmp(c, "check")) return walk(2, q);
    if (!strcmp(c, "up") || !strcmp(c, "update")) {
        if (q) return walk(3, q);
        return walk(3, 0);
    }
    if (!strcmp(c, "find")) return find(q);
    return die(2, USAGE);
}