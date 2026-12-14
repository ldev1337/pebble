#include "ulib.h"

static int die(const char *s) { write(2, s, strlen(s)); return 2; }

static void emsg(const char *a, const char *b) {
    write(2, "cp: ", 4);
    write(2, a, strlen(a));
    if (b) { write(2, ": ", 2); write(2, b, strlen(b)); }
    write(2, "\n", 1);
}

static int ask(const char *dst) {
    write(2, "cp: overwrite '", 15);
    write(2, dst, strlen(dst));
    write(2, "'? ", 3);
    char c = 0, ch;
    int first = 1;
    while (read(0, &ch, 1) == 1) {
        if (first) { c = ch; first = 0; }
        if (ch == '\n') break;
    }
    return c == 'y' || c == 'Y';
}

static int is_dir(const char *p) {
    struct vnode vn;
    if (vfs_stat(p, &vn) < 0) return 0;
    int fd = open(p, O_WRONLY);
    if (fd >= 0) { close(fd); return 0; }
    return 1;
}

static void base_name(const char *s, char *out, usize cap) {
    usize n = strlen(s);
    while (n > 1 && s[n - 1] == '/') n--;
    usize b = n;
    while (b > 0 && s[b - 1] != '/') b--;
    usize len = n - b;
    if (len >= cap) len = cap - 1;
    memcpy(out, s + b, len);
    out[len] = 0;
}

static int copy_file(const char *src, const char *dst, int mode, int verb) {
    char a1[256], a2[256];
    if (!abspath(src, a1, sizeof a1) && !abspath(dst, a2, sizeof a2) && !strcmp(a1, a2)) {
        emsg(src, "are the same file");
        return 1;
    }

    struct vnode vn;
    if (vfs_stat(dst, &vn) == 0) {
        if (mode == 'n') return 0;
        if (mode == 'i' && !ask(dst)) return 0;
    }

    int in = open(src, O_RDONLY);
    if (in < 0) { emsg(src, strerror(in)); return 1; }

    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC);
    if (out < 0 && mode == 'f') {
        unlink(dst);
        out = open(dst, O_WRONLY | O_CREAT | O_TRUNC);
    }
    if (out < 0) { emsg(dst, strerror(out)); close(in); return 1; }

    char buf[1024];
    long n;
    int rc = 0;
    while ((n = read(in, buf, sizeof buf)) > 0) {
        for (long off = 0; off < n; ) {
            long w = write(out, buf + off, (usize)(n - off));
            if (w <= 0) { emsg(dst, w < 0 ? strerror((int)w) : "short write"); rc = 1; goto out; }
            off += w;
        }
    }
    if (n < 0) { emsg(src, strerror((int)n)); rc = 1; }
    else if (verb) printf("'%s' -> '%s'\n", src, dst);

out:
    close(in);
    close(out);
    return rc;
}

int main(int argc, char **argv) {
    int mode = 0, verb = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i] + 1; *p; p++) {
            if (*p == 'f' || *p == 'i' || *p == 'n') mode = *p;
            else if (*p == 'v') verb = 1;
            else if (*p == 'p') continue;
            else return die("usage: cp [-finpv] [--] src... dst\n");
        }
    }

    int nsrc = argc - i - 1;
    if (nsrc < 1) return die("usage: cp [-finpv] [--] src... dst\n");

    const char *dst = argv[argc - 1];
    usize dlen = strlen(dst);
    int dir = is_dir(dst);
    if ((nsrc > 1 || (dlen > 1 && dst[dlen - 1] == '/')) && !dir) {
        emsg(dst, "not a directory");
        return 1;
    }

    for (int j = 0; j < nsrc; j++) {
        const char *src = argv[i + j];
        if (!dir) {
            if (copy_file(src, dst, mode, verb)) rc = 1;
            continue;
        }
        char base[128], path[256];
        base_name(src, base, sizeof base);
        if (dlen + strlen(base) + 2 > sizeof path) {
            emsg(src, "name too long");
            rc = 1;
            continue;
        }
        strlcpy(path, dst, sizeof path);
        if (dlen && path[dlen - 1] != '/') append(path, sizeof path, "/");
        append(path, sizeof path, base);
        if (copy_file(src, path, mode, verb)) rc = 1;
    }
    return rc;
}