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
int main(int argc, char **argv) {
    int force = 0, inter = 0, verb = 0, i = 1, rc = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (char *p = argv[i] + 1; *p; p++)
            if (*p == 'f') {
                force = 1;
                inter = 0;
            } else if (*p == 'i') {
                inter = 1;
                force = 0;
            } else if (*p == 'I') {
                inter = 2;
                force = 0;
            } else if (*p == 'v') verb = 1;
            else return die(2, "usage: rm [-fiIv] [--] file...\n");
    }
    int nf = argc - i;
    if (!nf) return force ? 0 : die(2, "usage: rm [-fiIv] [--] file...\n");
    if (inter == 2 && nf > 3 && !ask_yesno("rm: remove all arguments? ")) return 0;
    for (; i < argc; i++) {
        const char *p = argv[i];
        if (isdot(p)) {
            static const char m[] = "rm: refusing to remove '.' or '..'\n";
            write(2, m, sizeof m - 1);
            rc = 1;
            continue;
        }
        char q[300];
        if (inter == 1) {
            strlcpy(q, "rm: remove '", sizeof q);
            append(q, sizeof q, p);
            append(q, sizeof q, "'? ");
            if (!ask_yesno(q)) continue;
        }
        int r = unlink(p);
        if (r) {
            if (force && r == E_NOENT) continue;
            errfile("rm", p, r);
            rc = 1;
        } else if (verb) printf("removed '%s'\n", p);
    }
    return rc;
}
