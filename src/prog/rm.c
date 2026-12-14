#include "ulib.h"

static int die(const char *s) { write(2, s, strlen(s)); return 2; }

static void emsg(const char *fn, const char *msg) {
    write(2, "rm: ", 4);
    write(2, fn, strlen(fn));
    write(2, ": ", 2);
    write(2, msg, strlen(msg));
    write(2, "\n", 1);
}

static int is_dot(const char *s) {
    usize n = strlen(s);
    while (n > 1 && s[n - 1] == '/') n--;
    const char *b = s;
    for (usize i = 0; i < n; i++) if (s[i] == '/') b = s + i + 1;
    usize len = (usize)(s + n - b);
    return (len == 1 && b[0] == '.') || (len == 2 && b[0] == '.' && b[1] == '.');
}

static int ask(const char *msg, const char *arg) {
    write(2, "rm: ", 4);
    write(2, msg, strlen(msg));
    if (arg) { write(2, " '", 2); write(2, arg, strlen(arg)); write(2, "'", 1); }
    write(2, "? ", 2);
    char c = 0, ch;
    int first = 1;
    while (read(0, &ch, 1) == 1) {
        if (first) { c = ch; first = 0; }
        if (ch == '\n') break;
    }
    return c == 'y' || c == 'Y';
}

int main(int argc, char **argv) {
    int force = 0, inter = 0, verb = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        for (char *p = argv[i] + 1; *p; p++) {
            if (*p == 'f') { force = 1; inter = 0; }
            else if (*p == 'i') { inter = 1; force = 0; }
            else if (*p == 'I') { inter = 2; force = 0; }
            else if (*p == 'v') verb = 1;
            else return die("usage: rm [-fiIv] [--] file...\n");
        }
    }

    int nf = argc - i;
    if (nf < 1) return force ? 0 : die("usage: rm [-fiIv] [--] file...\n");
    if (inter == 2 && nf > 3 && !ask("remove all arguments", 0)) return 0;

    for (; i < argc; i++) {
        const char *fn = argv[i];
        if (is_dot(fn)) { emsg(fn, "refusing to remove '.' or '..'"); rc = 1; continue; }
        if (inter == 1 && !ask("remove", fn)) continue;
        int r = unlink(fn);
        if (r) {
            const char *err = strerror(r);
            if (force && (r == -2 || strstr(err, "No such") || strstr(err, "not found"))) continue;
            emsg(fn, err);
            rc = 1;
        } else if (verb) {
            printf("removed '%s'\n", fn);
        }
    }
    return rc;
}