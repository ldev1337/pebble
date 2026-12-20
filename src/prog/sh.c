#include "parser.h"
#include "ulib.h"

static struct fobj stdio_fds[3] = {{0, 1, 0}, {1, 1, 0}, {2, 1, 0}};
struct job {
    int id, pgid, pids[8], npids;
    char *text;
    struct prog *pg;
};
struct prog {
    struct arena ar;
    int refs;
};
struct kv {
    char *k, *v;
    u8 alias;
};
struct shell {
    int term, status, depth, next_job, argc, cap_id, hist_n, kv_n, kv_cap;
    char cwd[128], curtext[48];
    char **argv;
    struct kv *kv;
    char *hist[16];
    struct job jobs[8];
};
static struct shell *active_shell;

#define shell_current() (active_shell)
#define MAX_DEPTH 32
#define NOINL __attribute__((noinline))

static void out(struct shell *sh, const char *s) { term_write(sh->term, s, strlen(s)); }
static int is_id(char c, int first) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (!first && c >= '0' && c <= '9');
}
static char *dupn(const char *s, usize n) {
    char *d = malloc(n + 1);
    if (d) {
        memcpy(d, s, n);
        d[n] = 0;
    }
    return d;
}
static char *dups(const char *s) { return dupn(s, strlen(s)); }

/* ---------------- environment / aliases ---------------- */
static struct kv *kv_find(struct shell *sh, const char *k, int alias) {
    for (int i = 0; i < sh->kv_n; i++)
        if (sh->kv[i].alias == alias && !strcmp(sh->kv[i].k, k)) return &sh->kv[i];
    return 0;
}
const char *env_get(const char *k) {
    struct shell *sh = shell_current();
    if (!sh) return 0;
    if (!strcmp(k, "PWD")) return sh->cwd;
    struct kv *e = kv_find(sh, k, 0);
    return e ? e->v : 0;
}
static int kv_set(struct shell *sh, const char *k, const char *v, int alias) {
    if (!*k) return E_INVAL;
    struct kv *e = kv_find(sh, k, alias);
    if (e) {
        char *nv = dups(v);
        if (!nv) return E_NOMEM;
        free(e->v);
        e->v = nv;
        return 0;
    }
    if (sh->kv_n == sh->kv_cap) {
        int cap = sh->kv_cap ? sh->kv_cap * 2 : 8;
        struct kv *nk = realloc(sh->kv, cap * sizeof *nk);
        if (!nk) return E_NOMEM;
        sh->kv = nk;
        sh->kv_cap = cap;
    }
    char *nk = dups(k), *nv = dups(v);
    if (!nk || !nv) {
        free(nk);
        free(nv);
        return E_NOMEM;
    }
    sh->kv[sh->kv_n++] = (struct kv){nk, nv, (u8)alias};
    return 0;
}
static void kv_unset(struct shell *sh, const char *k, int alias) {
    struct kv *e = kv_find(sh, k, alias);
    if (!e) return;
    free(e->k);
    free(e->v);
    *e = sh->kv[--sh->kv_n];
}
static int env_set(struct shell *sh, const char *k, const char *v) { return kv_set(sh, k, v, 0); }
static const char *alias_get(struct shell *sh, const char *k) {
    struct kv *e = kv_find(sh, k, 1);
    return e ? e->v : 0;
}

/* ---------------- dynamic vectors / buffers ---------------- */
struct vec {
    char **v;
    int n, cap;
};
static void vpush(struct vec *v, char *s) {
    if (v->n + 2 > v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->v = realloc(v->v, v->cap * sizeof(char *));
    }
    v->v[v->n++] = s;
    v->v[v->n] = 0;
}
static void vfree(struct vec *v) {
    for (int i = 0; i < v->n; i++) free(v->v[i]);
    free(v->v);
    *v = (struct vec){0};
}
static void sort_strs(char **v, int n) {
    for (int i = n / 2, r = n; r > 1;) {
        char *k = i ? v[--i] : v[--r];
        if (!i) v[r] = v[0];
        int p = i, c;
        while ((c = 2 * p + 1) < r) {
            if (c + 1 < r && strcmp(v[c + 1], v[c]) > 0) c++;
            if (strcmp(k, v[c]) >= 0) break;
            v[p] = v[c];
            p = c;
        }
        v[p] = k;
    }
}
struct eb {
    char *s;
    u8 *f;
    int n, cap;
};
static void eb_put(struct eb *e, char c, u8 f) {
    if (e->n + 1 >= e->cap) {
        e->cap = e->cap ? e->cap * 2 : 64;
        e->s = realloc(e->s, e->cap);
        e->f = realloc(e->f, e->cap);
    }
    e->s[e->n] = c;
    e->f[e->n++] = f;
}
static void eb_str(struct eb *e, const char *s, usize n, u8 f) {
    for (usize i = 0; i < n; i++) eb_put(e, s[i], f);
}

static int run_text(struct shell *sh, const char *text, int *incomplete);

/* ---------------- arithmetic: $(( ... )) ---------------- */
static const char *ap_;
static int abad_;
static long a_expr(void);
static void a_ws(void) {
    while (*ap_ == ' ') ap_++;
}
static long a_atom(void) {
    a_ws();
    if (*ap_ == '(') {
        ap_++;
        long v = a_expr();
        a_ws();
        if (*ap_ == ')') ap_++;
        else abad_ = 1;
        return v;
    }
    if (*ap_ == '-') {
        ap_++;
        return -a_atom();
    }
    if (*ap_ == '+') {
        ap_++;
        return a_atom();
    }
    if (*ap_ == '!') {
        ap_++;
        return !a_atom();
    }
    if (is_id(*ap_, 1)) {
        char nm[16];
        int l = 0;
        while (is_id(*ap_, 0) && l < 15) nm[l++] = *ap_++;
        nm[l] = 0;
        const char *v = env_get(nm);
        return v ? atoi(v) : 0;
    }
    long v = 0;
    int any = 0;
    if (ap_[0] == '0' && (ap_[1] == 'x' || ap_[1] == 'X')) {
        for (ap_ += 2;; ap_++, any = 1) {
            int d = *ap_ >= '0' && *ap_ <= '9'   ? *ap_ - '0'
                    : *ap_ >= 'a' && *ap_ <= 'f' ? *ap_ - 'a' + 10
                    : *ap_ >= 'A' && *ap_ <= 'F' ? *ap_ - 'A' + 10
                                                 : -1;
            if (d < 0) break;
            v = v * 16 + d;
        }
    } else
        for (; *ap_ >= '0' && *ap_ <= '9'; ap_++, any = 1) v = v * 10 + (*ap_ - '0');
    if (!any) abad_ = 1;
    return v;
}
static long a_mul(void) {
    long v = a_atom();
    for (;;) {
        a_ws();
        char o = *ap_;
        if (o != '*' && o != '/' && o != '%') return v;
        ap_++;
        long r = a_atom();
        if (o == '*') v *= r;
        else if (!r) {
            abad_ = 2;
            return 0;
        } else v = (o == '/') ? v / r : v % r;
    }
}
static long a_add(void) {
    long v = a_mul();
    for (;;) {
        a_ws();
        char o = *ap_;
        if (o != '+' && o != '-') return v;
        ap_++;
        long r = a_mul();
        v = (o == '+') ? v + r : v - r;
    }
}
static long a_expr(void) {
    long v = a_add();
    for (;;) {
        a_ws();
        char c = ap_[0], d = ap_[1];
        if (c == '<' && d == '=') {
            ap_ += 2;
            v = v <= a_add();
        } else if (c == '>' && d == '=') {
            ap_ += 2;
            v = v >= a_add();
        } else if (c == '=' && d == '=') {
            ap_ += 2;
            v = v == a_add();
        } else if (c == '!' && d == '=') {
            ap_ += 2;
            v = v != a_add();
        } else if (c == '<') {
            ap_++;
            v = v < a_add();
        } else if (c == '>') {
            ap_++;
            v = v > a_add();
        } else return v;
    }
}
static long arith(const char *e, int *bad) {
    ap_ = e;
    abad_ = 0;
    long v = a_expr();
    a_ws();
    if (*ap_) abad_ = 1;
    *bad = abad_;
    return v;
}

/* ---------------- $(command) & word expansion ---------------- */
static char *capture(struct shell *sh, const char *text, usize len) {
    char *t = malloc(len + 97), *path, *pid, *cid;
    if (!t) return 0;
    memcpy(t, text, len);
    t[len] = 0;
    path = t + len + 1;
    pid = path + 64;
    cid = pid + 16;
    itoa(getpid(), pid, 16);
    itoa(++sh->cap_id, cid, 16);
    join3(path, 64, "/tmp/.shcap-", pid, "-");
    append(path, 64, cid);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        free(t);
        return 0;
    }
    int save = fd_save(1);
    if (save < 0 || dup2(fd, 1) < 0) {
        if (save >= 0) fd_restore(save, 1);
        close(fd);
        unlink(path);
        free(t);
        return 0;
    }
    close(fd);
    int inc = 0;
    sh->status = run_text(sh, t, &inc);
    fd_restore(save, 1);
    fd = open(path, O_RDONLY);
    if (fd < 0) {
        unlink(path);
        free(t);
        return dupn("", 0);
    }
    char *r = readfd(fd, 0);
    close(fd);
    unlink(path);
    free(t);
    if (!r) return 0;
    usize n = strlen(r);
    while (n && r[n - 1] == '\n') n--;
    r[n] = 0;
    return r;
}
static const char *special_var(struct shell *sh, char c, char *buf) {
    if (c == '?') {
        itoa(sh->status, buf, 16);
        return buf;
    }
    if (c == '$') {
        itoa(getpid(), buf, 16);
        return buf;
    }
    if (c == '#') {
        itoa(sh->argc > 0 ? sh->argc - 1 : 0, buf, 16);
        return buf;
    }
    if (c >= '0' && c <= '9') {
        int i = c - '0';
        return (i < sh->argc && sh->argv) ? sh->argv[i] : (i == 0 ? "pebble" : "");
    }
    return 0;
}
static void dollar(struct shell *sh, const char **pp, struct eb *e, int quoted);
static NOINL void dollar_arith(struct shell *sh, const char *s, usize n, struct eb *e, u8 f) {
    char *ex = dupn(s, n);
    if (!ex) return;
    struct eb sub = {0};
    for (const char *q = ex; *q; q++)
        if (*q == '$') dollar(sh, &q, &sub, 1);
        else eb_put(&sub, *q, 1);
    eb_put(&sub, 0, 0);
    int bad;
    long v = arith(sub.s, &bad);
    if (bad == 2) out(sh, "sh: division by zero\n");
    else if (bad) out(sh, "sh: bad arithmetic expression\n");
    char r[24];
    itoa(v, r, sizeof r);
    eb_str(e, r, strlen(r), f);
    free(sub.s);
    free(sub.f);
    free(ex);
}
static NOINL void dollar_var(struct shell *sh, const char **pp, struct eb *e, u8 f) {
    const char *p = *pp + 1;
    char nb[16];
    if (*p == '{') {
        const char *q = p + 1, *def = 0;
        char name[16];
        int l = 0, usedef = 0;
        usize dl = 0;
        while (*q && *q != '}' && *q != ':' && l < 15) name[l++] = *q++;
        name[l] = 0;
        if (*q == ':' && q[1] == '-') {
            def = q + 2;
            const char *r = def;
            while (*r && *r != '}') r++;
            dl = r - def;
            q = r;
            usedef = 1;
        }
        while (*q && *q != '}') q++;
        const char *v = special_var(sh, name[0], nb);
        if (!v || name[1]) v = env_get(name);
        if ((!v || !*v) && usedef) eb_str(e, def, dl, f);
        else if (v) eb_str(e, v, strlen(v), f);
        *pp = *q ? q : q - 1;
        return;
    }
    const char *v = special_var(sh, *p, nb);
    if (v && *p < 'A') {
        eb_str(e, v, strlen(v), f);
        *pp = p;
        return;
    }
    if (is_id(*p, 1)) {
        char name[16];
        int l = 0;
        while (is_id(*p, 0) && l < 15) name[l++] = *p++;
        name[l] = 0;
        v = env_get(name);
        if (v) eb_str(e, v, strlen(v), f);
        *pp = p - 1;
        return;
    }
    eb_put(e, '$', 1);
}
static void dollar(struct shell *sh, const char **pp, struct eb *e, int quoted) {
    const char *p = *pp + 1;
    u8 f = quoted ? 1 : 2;
    if (*p != '(') {
        dollar_var(sh, pp, e, f);
        return;
    }
    const char *end = parse_skip_paren(p);
    if (!end) {
        eb_put(e, '$', 1);
        return;
    }
    if (p[1] == '(' && end - p >= 4 && end[-2] == ')') dollar_arith(sh, p + 2, (end - 2) - (p + 2), e, f);
    else {
        char *o = capture(sh, p + 1, (end - 1) - (p + 1));
        if (o) {
            eb_str(e, o, strlen(o), f);
            free(o);
        }
    }
    *pp = end - 1;
}
static int exp_word(struct shell *sh, const char *w, struct eb *e) {
    int qs = 0;
    for (; *w; w++) {
        char c = *w;
        if (c == '\\') {
            if (w[1]) eb_put(e, *++w, 1);
        } else if (c == '\'') {
            qs = 1;
            while (*++w && *w != '\'') eb_put(e, *w, 1);
            if (!*w) break;
        } else if (c == '"') {
            qs = 1;
            while (*++w && *w != '"') {
                if (*w == '\\' && strchr("\"\\$`", w[1])) eb_put(e, *++w, 1);
                else if (*w == '$') dollar(sh, &w, e, 1);
                else eb_put(e, *w, 1);
            }
            if (!*w) break;
        } else if (c == '$') dollar(sh, &w, e, 0);
        else if (c == '`') {
            const char *end = strchr(w + 1, '`');
            if (!end) break;
            char *o = capture(sh, w + 1, end - (w + 1));
            if (o) {
                eb_str(e, o, strlen(o), 2);
                free(o);
            }
            w = end;
        } else if (c == '~' && !e->n && !qs && (!w[1] || w[1] == '/')) {
            const char *h = env_get("HOME");
            if (h) eb_str(e, h, strlen(h), 1);
        } else eb_put(e, c, 0);
    }
    return qs;
}
static char *expand_one(struct shell *sh, const char *raw) {
    struct eb e = {0};
    exp_word(sh, raw, &e);
    eb_put(&e, 0, 0);
    free(e.f);
    return e.s;
}

/* ---------------- globbing ---------------- */
static int fnm(const char *p, const char *s) {
    for (; *p; p++, s++) {
        if (*p == '*') {
            while (p[1] == '*') p++;
            if (!p[1]) return 1;
            for (; *s; s++)
                if (fnm(p + 1, s)) return 1;
            return fnm(p + 1, s);
        }
        if (!*s) return 0;
        if (*p == '?') continue;
        if (*p == '[') {
            int neg = (p[1] == '!'), ok = 0;
            const char *q = p + 1 + neg;
            for (; *q && (q == p + 1 + neg || *q != ']'); q++) {
                if (q[1] == '-' && q[2] && q[2] != ']') {
                    if (*s >= *q && *s <= q[2]) ok = 1;
                    q += 2;
                } else if (*q == *s) ok = 1;
            }
            if (ok == neg) return 0;
            p = q;
            continue;
        }
        if (*p == '\\' && p[1]) p++;
        if (*p != *s) return 0;
    }
    return !*s;
}
struct gs {
    char comp[64], np[200], ab[128], lit[64];
};
static void glob_rec(const char *prefix, const char *pat, struct vec *found) {
    if (!*pat) {
        if (prefix[0]) vpush(found, dups(prefix));
        return;
    }
    struct gs *g = malloc(sizeof *g);
    if (!g) return;
    const char *e = pat;
    while (*e && *e != '/') {
        if (*e == '\\' && e[1]) e++;
        e++;
    }
    int last = (*e == 0), meta = 0;
    usize cl = (usize)(e - pat);
    if (cl > 63) cl = 63;
    memcpy(g->comp, pat, cl);
    g->comp[cl] = 0;
    for (usize i = 0; i < cl; i++) {
        if (g->comp[i] == '\\') {
            i++;
            continue;
        }
        if (strchr("*?[", g->comp[i])) meta = 1;
    }
    if (!meta) {
        usize k = 0;
        for (usize i = 0; i < cl; i++) {
            if (g->comp[i] == '\\' && g->comp[i + 1]) i++;
            g->lit[k++] = g->comp[i];
        }
        g->lit[k] = 0;
        join3(g->np, sizeof g->np, prefix, g->lit, last ? "" : "/");
        if (last) {
            struct vnode vn;
            vfs_abspath(shell_current()->cwd, g->np, g->ab, sizeof g->ab);
            if (!vfs_stat(g->ab, &vn)) vpush(found, dups(g->np));
        } else glob_rec(g->np, e + 1, found);
        free(g);
        return;
    }
    vfs_abspath(shell_current()->cwd, prefix[0] ? prefix : ".", g->ab, sizeof g->ab);
    struct kdirent d;
    for (int i = 0; vfs_readdir(g->ab, i, &d) == 0; i++) {
        if ((d.name[0] == '.' && g->comp[0] != '.') || !fnm(g->comp, d.name)) continue;
        if (last) {
            join3(g->np, sizeof g->np, prefix, d.name, "");
            vpush(found, dups(g->np));
        } else if (d.type == KT_DIR) {
            join3(g->np, sizeof g->np, prefix, d.name, "/");
            glob_rec(g->np, e + 1, found);
        }
    }
    free(g);
}
static void glob_into(const char *pat, struct vec *out) {
    struct vec found = {0};
    glob_rec(pat[0] == '/' ? "/" : "", pat + (pat[0] == '/'), &found);
    sort_strs(found.v, found.n);
    if (!found.n) {
        char *lit = malloc(strlen(pat) + 1), *w = lit;
        if (!lit) return;
        for (const char *q = pat; *q; q++) {
            if (*q == '\\' && q[1]) q++;
            *w++ = *q;
        }
        *w = 0;
        vpush(out, lit);
    } else {
        for (int i = 0; i < found.n; i++) vpush(out, found.v[i]);
        free(found.v);
    }
}
static NOINL void emit_field(struct eb *fb, struct vec *out) {
    int meta = 0;
    for (int k = 0; k < fb->n; k++)
        if (!fb->f[k] && strchr("*?[", fb->s[k])) meta = 1;
    eb_put(fb, 0, 0);
    if (meta) {
        struct eb pe = {0};
        for (int k = 0; k < fb->n - 1; k++) {
            if (fb->f[k] && strchr("*?[\\", fb->s[k])) eb_put(&pe, '\\', 0);
            eb_put(&pe, fb->s[k], 0);
        }
        eb_put(&pe, 0, 0);
        glob_into(pe.s, out);
        free(pe.s);
        free(pe.f);
    } else vpush(out, dups(fb->s));
}
static void expand_fields(struct shell *sh, const char *raw, struct vec *out) {
    struct eb e = {0}, fb = {0};
    int qs = exp_word(sh, raw, &e), emitted = 0, in = 0;
    for (int i = 0; i <= e.n; i++) {
        int end = (i == e.n);
        char c = end ? 0 : e.s[i];
        u8 f = end ? 0 : e.f[i];
        if (end || (f == 2 && (c == ' ' || c == '\t' || c == '\n'))) {
            if (in) {
                emit_field(&fb, out);
                emitted++;
                fb.n = 0;
                in = 0;
            }
            continue;
        }
        eb_put(&fb, c, f);
        in = 1;
    }
    if (!emitted && qs) vpush(out, dupn("", 0));
    free(fb.s);
    free(fb.f);
    free(e.s);
    free(e.f);
}
static void expand_words(struct shell *sh, struct word *w, struct vec *out) {
    for (; w; w = w->next) expand_fields(sh, w->s, out);
}

/* ---------------- builtins ---------------- */
typedef int (*bfn)(int, char **);
struct builtin {
    const char *name;
    bfn fn;
    int inl;
    const char *help;
};
static const struct builtin *find_builtin(const char *n);
static int call_builtin(const struct builtin *b, int argc, char **argv);
static int run_argv(struct shell *sh, int argc, char **argv);
static int run_script(struct shell *sh, const char *abs, int argc, char **argv);
static void job_free(struct job *j);
static void reap_jobs(struct shell *sh) {
    for (int i = 0; i < 8; i++) {
        struct job *j = &sh->jobs[i];
        if (!j->id) continue;
        int alive = 0;
        for (int k = 0; k < j->npids; k++) {
            if (!j->pids[k]) continue;
            int st = 0, r = waitpid(j->pids[k], &st, 1);
            if (r == j->pids[k] || r < 0) j->pids[k] = 0;
            else alive = 1;
        }
        if (!alive) {
            printf("\x1b[90m[%d]  Done    %s\x1b[0m\n", j->id, j->text);
            job_free(j);
        }
    }
}
static void print_err(const char *who, const char *what, int e) { errfile(who, what, e); }
static int apath(const char *p, char *o) { return vfs_abspath(shell_current()->cwd, p, o, 128); }
static int path_find(const char *name, char *out) {
    struct vnode vn;
    if (strchr(name, '/')) return (!apath(name, out) && !vfs_stat(out, &vn)) ? 0 : E_NOENT;
    const char *pp = env_get("PATH");
    if (!pp) pp = "/os/prog";
    while (*pp) {
        int l = 0;
        while (pp[l] && pp[l] != ':' && l < 63) l++;
        strlcpy(out, pp, l + 1);
        pp += l;
        if (*pp == ':') pp++;
        append(out, 128, "/");
        append(out, 128, name);
        if (!vfs_stat(out, &vn) && vn.type == KT_FILE) return 0;
    }
    return E_NOENT;
}
static int b_echo(int argc, char **argv) {
    int i = 1, nl = (argc > 1 && !strcmp(argv[1], "-n")) ? (i++, 0) : 1;
    for (; i < argc; i++) {
        printf("%s", argv[i]);
        if (i + 1 < argc) putchar(' ');
    }
    if (nl) putchar('\n');
    return 0;
}
static int b_pwd(int c, char **v) {
    (void)c;
    (void)v;
    printf("%s\n", shell_current()->cwd);
    return 0;
}
static int b_cd(int argc, char **argv) {
    if (argc > 2) { return die(1, "cd: too many arguments\n"); }
    char *a = malloc(128);
    const char *t = argc > 1 ? argv[1] : (env_get("HOME") ? env_get("HOME") : "/");
    struct vnode vn;
    int ok = a && !apath(t, a), e = ok ? vfs_stat(a, &vn) : 0;
    if (ok && !e && (vn.type != KT_DIR || chdir(a))) e = E_NOTDIR;
    if (ok && !e) strlcpy(shell_current()->cwd, a, sizeof shell_current()->cwd);
    free(a);
    if (e) print_err("cd", t, e);
    return !ok || e;
}
static int ls_in(const char *path, int lflag, int header, char *a, struct kdirent *ents) {
    if (apath(path, a)) return 1;
    struct vnode vn;
    int r = vfs_stat(a, &vn);
    if (r) {
        print_err("ls", path, r);
        return 1;
    }
    if (vn.type == KT_FILE) {
        if (lflag) printf("- %8u  %s\n", vn.size, path);
        else printf("%s\n", path);
        return 0;
    }
    if (header) printf("%s:\n", path);
    int n = 0;
    while (n < 128 && (r = vfs_readdir(a, n, &ents[n])) == 0) n++;
    for (int i = 1; i < n; i++) {
        struct kdirent k = ents[i];
        int j = i - 1;
        while (j >= 0 && strcmp(ents[j].name, k.name) > 0) {
            ents[j + 1] = ents[j];
            j--;
        }
        ents[j + 1] = k;
    }
    for (int i = 0; i < n; i++) {
        const char *col = ents[i].type == KT_DIR ? "\x1b[96m" : "";
        if (lflag) printf("%c %8u  %s%s\x1b[0m\n", ents[i].type == KT_DIR ? 'd' : '-', ents[i].size, col, ents[i].name);
        else printf("%s%s\x1b[0m%s", col, ents[i].name, ents[i].type == KT_DIR ? "/  " : "  ");
    }
    if (!lflag && n) putchar('\n');
    if (r != E_NOENT) {
        print_err("ls", path, r);
        return 1;
    }
    return 0;
}
static int ls_one(const char *path, int lflag, int header) {
    char *a = malloc(128 + sizeof(struct kdirent) * 128);
    if (!a) return 1;
    int r = ls_in(path, lflag, header, a, (struct kdirent *)(a + 128));
    free(a);
    return r;
}
static int b_ls(int argc, char **argv) {
    int lflag = 0, np = 0, rc = 0;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-l")) lflag = 1;
        else np++;
    if (!np) return ls_one(".", lflag, 0);
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "-l")) rc |= ls_one(argv[i], lflag, np > 1);
    return rc;
}
static int b_cat(int argc, char **argv) {
    int rc = 0;
    if (argc == 1) return copyfd(0, 1) < 0;
    for (int i = 1; i < argc; i++) {
        int si = !strcmp(argv[i], "-"), fd = si ? 0 : open(argv[i], O_RDONLY);
        if (fd < 0) {
            print_err("cat", argv[i], fd);
            rc = 1;
            continue;
        }
        long r = copyfd(fd, 1);
        if (!si) close(fd);
        if (r < 0) {
            print_err("cat", argv[i], (int)r);
            rc = 1;
        }
    }
    return rc;
}
static int b_kv(int argc, char **argv, int alias) {
    struct shell *sh = shell_current();
    if (argc == 1) {
        for (int i = 0; i < sh->kv_n; i++)
            if (sh->kv[i].alias == alias) printf(alias ? "alias %s='%s'\n" : "%s=%s\n", sh->kv[i].k, sh->kv[i].v);
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (!eq) {
            if (!alias) { return die(1, "set: expected NAME=value\n"); }
            const char *v = alias_get(sh, argv[i]);
            if (v) printf("alias %s='%s'\n", argv[i], v);
            continue;
        }
        *eq = 0;
        int r = kv_set(sh, argv[i], eq + 1, alias);
        if (r) {
            print_err(alias ? "alias" : "set", argv[i], r);
            return 1;
        }
    }
    return 0;
}
static int b_set(int c, char **v) { return b_kv(c, v, 0); }
static int b_alias(int c, char **v) { return b_kv(c, v, 1); }
static int b_unset(int c, char **v) {
    for (int i = 1; i < c; i++) kv_unset(shell_current(), v[i], 0);
    return 0;
}
static int b_unalias(int c, char **v) {
    for (int i = 1; i < c; i++) kv_unset(shell_current(), v[i], 1);
    return 0;
}
static int b_disk(int c, char **v) {
    (void)c;
    (void)v;
    char *b = slurp("/proc/mounts", 0);
    if (!b) { return die(1, "disk information unavailable\n"); }
    puts(b);
    free(b);
    return 0;
}
static int b_history(int c, char **v) {
    (void)c;
    (void)v;
    struct shell *sh = shell_current();
    for (int i = sh->hist_n > 16 ? sh->hist_n - 16 : 0; i < sh->hist_n; i++)
        printf("%3d  %s\n", i + 1, sh->hist[i % 16]);
    return 0;
}
static int b_jobs(int c, char **v) {
    (void)c;
    (void)v;
    struct shell *sh = shell_current();
    reap_jobs(sh);
    for (int i = 0; i < 8; i++)
        if (sh->jobs[i].id) printf("[%d]  Running  pgid %d  %s\n", sh->jobs[i].id, sh->jobs[i].pgid, sh->jobs[i].text);
    return 0;
}
static int b_wait(int argc, char **argv) {
    struct shell *sh = shell_current();
    int st = 0, target = argc > 1 ? atoi(argv[1]) : 0;
    for (int i = 0; i < 8; i++) {
        struct job *j = &sh->jobs[i];
        if (!j->id) continue;
        if (target) {
            int ok = 0;
            for (int k = 0; k < j->npids; k++)
                if (j->pids[k] == target) ok = 1;
            if (!ok) continue;
        }
        for (int k = 0; k < j->npids; k++)
            if (j->pids[k]) {
                waitpid(j->pids[k], &st, 0);
                j->pids[k] = 0;
            }
        job_free(j);
    }
    return st;
}
static int b_kill(int argc, char **argv) {
    if (argc < 2) { return die(2, "usage: kill [-9] pid...\n"); }
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        int r = kill_status(atoi(argv[i]), 137);
        if (r) {
            print_err("kill", argv[i], r);
            rc = 1;
        }
    }
    return rc;
}
static int b_test(int argc, char **argv) {
    if (!strcmp(argv[0], "[") && (argc < 2 || strcmp(argv[--argc], "]"))) { return die(2, "[: missing ]\n"); }
    char **a = argv + 1;
    int n = argc - 1, neg = (n > 0 && !strcmp(a[0], "!"));
    if (neg) {
        a++;
        n--;
    }
    int r = 0;
    if (n == 1) r = a[0][0] != 0;
    else if (n == 2) {
        struct vnode vn;
        const char *op = a[0];
        if (!strcmp(op, "-z")) r = a[1][0] == 0;
        else if (!strcmp(op, "-n")) r = a[1][0] != 0;
        else if (!strcmp(op, "-e") || !strcmp(op, "-f") || !strcmp(op, "-d")) {
            char *ab = malloc(128);
            r = ab && !apath(a[1], ab) && !vfs_stat(ab, &vn);
            free(ab);
            if (r && op[1] != 'e') r = vn.type == (op[1] == 'f' ? KT_FILE : KT_DIR);
        } else {
            return die(2, "test: unknown operator\n");
        }
    } else if (n == 3) {
        const char *x = a[0], *op = a[1], *y = a[2];
        if (!strcmp(op, "=") || !strcmp(op, "==")) r = !strcmp(x, y);
        else if (!strcmp(op, "!=")) r = strcmp(x, y) != 0;
        else if (!strcmp(op, "-eq")) r = atoi(x) == atoi(y);
        else if (!strcmp(op, "-ne")) r = atoi(x) != atoi(y);
        else if (!strcmp(op, "-lt")) r = atoi(x) < atoi(y);
        else if (!strcmp(op, "-le")) r = atoi(x) <= atoi(y);
        else if (!strcmp(op, "-gt")) r = atoi(x) > atoi(y);
        else if (!strcmp(op, "-ge")) r = atoi(x) >= atoi(y);
        else { return die(2, "test: unknown operator\n"); }
    } else if (n > 3) {
        return die(2, "test: too many arguments\n");
    }
    return (r ^ neg) ? 0 : 1;
}
static int b_read(int argc, char **argv) {
    char *line = malloc(200), c = 0;
    int n = 0;
    if (!line) return 1;
    while (n < 199 && read(0, &c, 1) == 1 && c != '\n') line[n++] = c;
    line[n] = 0;
    env_set(shell_current(), argc > 1 ? argv[1] : "REPLY", line);
    free(line);
    return (n == 0 && c != '\n') ? 1 : 0;
}
static int b_source(int argc, char **argv) {
    if (argc < 2) { return die(2, "usage: source file [args]\n"); }
    char *a = malloc(128);
    int r = (a && !apath(argv[1], a)) ? run_script(shell_current(), a, argc - 1, argv + 1) : 1;
    free(a);
    return r;
}
static int b_time(int argc, char **argv) {
    if (argc < 2) { return die(2, "usage: time command...\n"); }
    u64 t0 = clock_counter();
    int r = run_argv(shell_current(), argc - 1, argv + 1);
    u64 dt = clock_counter() - t0;
    unsigned long us = (unsigned long)(dt * 1000 / clock_khz());
    printf("\x1b[90mreal %lu.%03lu ms  (%lu Mcycles)\x1b[0m\n", us / 1000, us % 1000, (unsigned long)(dt >> 20));
    return r;
}
static int b_type(int argc, char **argv) {
    struct shell *sh = shell_current();
    int rc = 0;
    char *p = malloc(128);
    if (!p) return 1;
    for (int i = 1; i < argc; i++) {
        const char *al = alias_get(sh, argv[i]);
        if (al) printf("%s is an alias for '%s'\n", argv[i], al);
        else if (find_builtin(argv[i])) printf("%s is a shell builtin\n", argv[i]);
        else if (!path_find(argv[i], p)) printf("%s is %s\n", argv[i], p);
        else {
            errmsg("type", argv[i], "not found");
            rc = 1;
        }
    }
    free(p);
    return rc;
}
static int b_help(int c, char **v);
static const struct builtin builtins[] = {
    {"help", b_help, 0, "this list"},
    {"cd", b_cd, 1, "cd [dir]"},
    {"pwd", b_pwd, 0, "print working directory"},
    {"echo", b_echo, 0, "echo [-n] args"},
    {"ls", b_ls, 0, "ls [-l] [dir]"},
    {"cat", b_cat, 0, "cat [file...]"},
    {"set", b_set, 1, "set [NAME=value...]"},
    {"export", b_set, 1, "same as set"},
    {"env", b_set, 0, "list variables"},
    {"unset", b_unset, 1, "unset NAME"},
    {"alias", b_alias, 1, "alias [name=value]"},
    {"unalias", b_unalias, 1, "unalias name"},
    {"history", b_history, 1, "command history"},
    {"jobs", b_jobs, 1, "background jobs"},
    {"wait", b_wait, 1, "wait [pid]"},
    {"kill", b_kill, 0, "kill pid..."},
    {"clear", 0, 0, "clear the pane"},
    {"split", 0, 1, "split 1|2|3"},
    {"source", b_source, 1, "source file [args]"},
    {".", b_source, 1, "same as source"},
    {"test", b_test, 0, "test expr"},
    {"[", b_test, 0, "[ expr ]"},
    {"read", b_read, 1, "read VAR"},
    {"time", b_time, 1, "time command..."},
    {"type", b_type, 0, "how a name resolves"},
    {"true", 0, 0, "exit 0"},
    {"false", 0, 1, "exit 1"},
    {":", 0, 0, "no-op"},
    {"disk", b_disk, 0, "block device + SlabFS info"},
    {"ver", 0, 2, "version"},
    {"reboot", 0, 3, "reset"},
    {"halt", 0, 4, "stop CPU"},
};
#define NB ((int)(sizeof builtins / sizeof builtins[0]))
static const struct builtin *find_builtin(const char *n) {
    for (int i = 0; i < NB; i++)
        if (!strcmp(builtins[i].name, n)) return &builtins[i];
    return 0;
}
static int call_builtin(const struct builtin *b, int argc, char **argv) {
    if (b->fn) return b->fn(argc, argv);
    static const char *const msg[] = {"\x1b[2J\x1b[H", "split is managed by the terminal driver\n",
                                      "Pebble 0.2  preemptive single core\n", "reboot is a kernel operation\n",
                                      "halt is a kernel operation\n"};
    if (!strcmp(b->name, "true") || !strcmp(b->name, ":")) return 0;
    if (!strcmp(b->name, "false")) return 1;
    puts(msg[b->inl]);
    return b->inl != 0 && b->inl != 2;
}
static int b_help(int c, char **v) {
    (void)c;
    (void)v;
    puts("\x1b[93mbuiltins\x1b[0m\n");
    for (int i = 0; i < NB; i++) printf("  %-8s %s\n", builtins[i].name, builtins[i].help);
    puts("\x1b[93mprograms\x1b[0m  ELF64 files in /os/prog, or any path\n"
         "\x1b[93msyntax\x1b[0m    a | b   a && b   a || b   a ; b   a &   ! a   ( a )   { a; }\n"
         "          if/elif/else/fi  while/until/do/done  for x in ..; do ..; done\n"
         "          > >> < 2> 2>&1   $VAR ${V:-d} $? $$ $(cmd) $((1+2))  * ? [a-z]  ~  'q' \"q\"  "
         "# comment\n"
         "\x1b[93mkeys\x1b[0m      Up/Down history, Tab complete, Ctrl-A/E/U/L/C   |  Ctrl-B 1/2/3 "
         "split, o next, F1-F3 focus\n");
    return 0;
}

/* ---------------- execution ---------------- */
static void prog_unref(struct prog *pg) {
    if (pg && --pg->refs == 0) {
        free(pg->ar.p);
        free(pg);
    }
}
static void job_free(struct job *j) {
    prog_unref(j->pg);
    free(j->text);
    *j = (struct job){0};
}
static int loop_tick(struct shell *sh) {
    yield();
    return term_intr_take(sh->term);
}

struct iov {
    struct fobj *f[3];
};
static void iov_release(struct iov *io) {
    for (int i = 0; i < 3; i++)
        if (io->f[i]) {
            fclose(io->f[i]);
            io->f[i] = 0;
        }
}
static void fds_pop(struct iov *io, int *save) {
    for (int i = 0; i < 3; i++) {
        if (save[i] >= 0) fd_restore(save[i], i);
        if (io->f[i]) {
            fclose(io->f[i]);
            io->f[i] = 0;
        }
    }
}
static int fds_push(struct iov *io, int *save) {
    for (int i = 0; i < 3; i++) save[i] = -1;
    for (int i = 0; i < 3; i++)
        if (io->f[i]) {
            save[i] = fd_save(i);
            if (save[i] < 0 || dup2(io->f[i]->fd, i) < 0) {
                fds_pop(io, save);
                return 1;
            }
        }
    return 0;
}
static int apply_redirs(struct shell *sh, struct redir *r, struct iov *io) {
    for (; r; r = r->next) {
        if (r->fd < 0 || r->fd > 2) { return die(1, "sh: only fds 0-2 can be redirected\n"); }
        if (r->kind == R_DUP) {
            if (r->dupfd < 0 || r->dupfd > 2) { return die(1, "sh: bad fd duplication\n"); }
            struct fobj *src = io->f[r->dupfd] ? io->f[r->dupfd] : &stdio_fds[r->dupfd];
            if (io->f[r->fd]) fclose(io->f[r->fd]);
            io->f[r->fd] = fref(src);
            continue;
        }
        char *t = expand_one(sh, r->target), *ab = malloc(128);
        struct fobj *f;
        int fl = r->kind == R_IN ? O_RDONLY : (O_WRONLY | O_CREAT | (r->kind == R_APP ? O_APPEND : O_TRUNC));
        int e = ab ? apath(t, ab) : E_NOMEM;
        if (!e) e = fopen(ab, fl, &f);
        free(ab);
        if (e) {
            print_err("sh", t, e);
            free(t);
            return 1;
        }
        free(t);
        if (io->f[r->fd]) fclose(io->f[r->fd]);
        io->f[r->fd] = f;
    }
    return 0;
}
static void ptr_text(char *b, usize n, const void *p) { utoa((unsigned long)(uptr)p, 16, b, n); }
static uptr ptr_value(const char *s) {
    uptr v = 0;
    for (; *s; s++) {
        int d = *s >= '0' && *s <= '9'   ? *s - '0'
                : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10
                : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10
                                         : 99;
        if (d >= 16) break;
        v = v * 16 + d;
    }
    return v;
}
static struct shell *shell_copy(const char *ptr) {
    const struct shell *src = (const struct shell *)ptr_value(ptr);
    struct shell *s = malloc(sizeof *s);
    if (!s) return 0;
    *s = *src;
    s->depth = s->hist_n = s->kv_n = s->kv_cap = 0;
    s->kv = 0;
    memset(s->hist, 0, sizeof s->hist);
    memset(s->jobs, 0, sizeof s->jobs);
    for (int i = 0; i < src->kv_n; i++) kv_set(s, src->kv[i].k, src->kv[i].v, src->kv[i].alias);
    return s;
}
static void shell_free(struct shell *s) {
    if (!s) return;
    for (int i = 0; i < s->kv_n; i++) {
        free(s->kv[i].k);
        free(s->kv[i].v);
    }
    free(s->kv);
    for (int i = 0; i < 16; i++) free(s->hist[i]);
    free(s);
}
static int spawn_sh(const char *path, char **argv, struct iov *io, int pgid, const char *who) {
    int fds[3];
    for (int i = 0; i < 3; i++) fds[i] = (io && io->f[i]) ? io->f[i]->fd : -1;
    int pid = spawn(path, argv, fds[0], fds[1], fds[2]);
    if (pid > 0 && pgid > 0) set_foreground(pgid);
    if (pid < 0) {
        print_err("sh", who, pid);
        return 0;
    }
    return pid;
}
struct sa {
    char path[128], shp[20], *av[20];
};
static int spawn_argv_(struct shell *sh, int argc, char **argv, struct iov *io, int pgid, struct sa *s) {
    char *path = s->path, *shp = s->shp, **av = s->av;
    int n = 0;
    ptr_text(shp, 20, sh);
    if (find_builtin(argv[0])) {
        av[n++] = "sh";
        av[n++] = "--builtin";
        av[n++] = shp;
        for (int i = 0; i < argc && n < 19; i++) av[n++] = argv[i];
        av[n] = 0;
        return spawn_sh("/os/prog/sh", av, io, pgid, argv[0]);
    }
    if (path_find(argv[0], path)) {
        print_err("sh", argv[0], E_NOENT);
        sh->status = 127;
        return 0;
    }
    usize l = strlen(path);
    if (l > 3 && !strcmp(path + l - 3, ".sh")) {
        av[n++] = "sh";
        av[n++] = "--script";
        av[n++] = shp;
        av[n++] = path;
        for (int i = 1; i < argc && n < 19; i++) av[n++] = argv[i];
        av[n] = 0;
        return spawn_sh("/os/prog/sh", av, io, pgid, argv[0]);
    }
    int pid = spawn_sh(path, argv, io, pgid, argv[0]);
    if (!pid) sh->status = 126;
    return pid;
}
static int spawn_argv(struct shell *sh, int argc, char **argv, struct iov *io, int pgid) {
    struct sa *s = malloc(sizeof *s);
    if (!s) return 0;
    int r = spawn_argv_(sh, argc, argv, io, pgid, s);
    free(s);
    return r;
}
static int spawn_node(struct node *n, struct iov *io, int pgid) {
    char shptr[20], nodeptr[20];
    ptr_text(shptr, sizeof shptr, shell_current());
    ptr_text(nodeptr, sizeof nodeptr, n);
    char *av[] = {"sh", "--node", shptr, nodeptr, 0};
    return spawn_sh("/os/prog/sh", av, io, pgid, "subshell");
}
static int wait_fg(int *pids, int n, int pgid) {
    int st = 0;
    term_set_fg(0, pgid);
    for (int i = 0; i < n; i++)
        if (pids[i]) waitpid(pids[i], &st, 0);
    term_set_fg(0, 0);
    if (st == 130) puts("^C\n");
    return st;
}
static NOINL void job_add(struct shell *sh, int *pids, int n, int pgid, const char *text, struct prog *pg) {
    for (int i = 0; i < 8; i++)
        if (!sh->jobs[i].id) {
            struct job *j = &sh->jobs[i];
            *j = (struct job){.id = ++sh->next_job, .pgid = pgid, .text = dups(text), .pg = pg};
            for (int k = 0; k < n && k < 8; k++) j->pids[j->npids++] = pids[k];
            if (pg) pg->refs++;
            printf("\x1b[90m[%d] %d\x1b[0m\n", j->id, pids[n - 1]);
            return;
        }
    die(1, "sh: too many background jobs\n");
}
static int run_node(struct shell *sh, struct node *n, struct prog *pg);
static void expand_cmd(struct shell *sh, struct node *c, struct vec *av) {
    expand_words(sh, c->words, av);
    const char *al = av->n ? alias_get(sh, av->v[0]) : 0;
    if (!al) return;
    struct vec nv = {0};
    char *copy = dups(al), *s = copy;
    while (s && *s) {
        while (*s == ' ') s++;
        if (!*s) break;
        char *e = s;
        while (*e && *e != ' ') e++;
        vpush(&nv, dupn(s, e - s));
        s = e;
    }
    free(copy);
    for (int i = 1; i < av->n; i++) {
        vpush(&nv, av->v[i]);
        av->v[i] = 0;
    }
    free(av->v[0]);
    free(av->v);
    *av = nv;
}
struct saved {
    char *k, *v;
};
static struct saved *assign_temp(struct shell *sh, struct word *a, int *np) {
    int cnt = 0, n = 0;
    *np = 0;
    for (struct word *w = a; w && cnt < 8; w = w->next) cnt++;
    if (!cnt) return 0;
    struct saved *sv = malloc(cnt * sizeof *sv);
    if (!sv) {
        die(1, "sh: out of memory\n");
        return 0;
    }
    for (; a && n < cnt; a = a->next, n++) {
        const char *eq = strchr(a->s, '=');
        sv[n].k = dupn(a->s, eq - a->s);
        const char *old = env_get(sv[n].k);
        sv[n].v = old ? dups(old) : 0;
        char *v = expand_one(sh, eq + 1);
        env_set(sh, sv[n].k, v);
        free(v);
    }
    *np = n;
    return sv;
}
static void assign_restore(struct shell *sh, struct saved *sv, int n, int keep) {
    for (int i = 0; i < n; i++) {
        if (!keep) {
            if (sv[i].v) env_set(sh, sv[i].k, sv[i].v);
            else kv_unset(sh, sv[i].k, 0);
        }
        free(sv[i].k);
        free(sv[i].v);
    }
    free(sv);
}
static int run_compound_inline(struct shell *sh, struct node *c, struct prog *pg) {
    struct iov io = {{0}};
    int save[3], st = 0;
    if (apply_redirs(sh, c->redirs, &io) || fds_push(&io, save)) {
        iov_release(&io);
        return 1;
    }
    if (c->type == N_IF)
        st = run_node(sh, c->a, pg) == 0 ? run_node(sh, c->b, pg) : (c->c ? run_node(sh, c->c, pg) : 0);
    else if (c->type == N_WHILE) {
        while ((run_node(sh, c->a, pg) == 0) != (c->op != 0)) {
            st = run_node(sh, c->b, pg);
            if (loop_tick(sh)) {
                st = 130;
                break;
            }
        }
    } else if (c->type == N_FOR) {
        struct vec items = {0};
        expand_words(sh, c->words, &items);
        for (int i = 0; i < items.n; i++) {
            env_set(sh, c->name, items.v[i]);
            st = run_node(sh, c->a, pg);
            if (loop_tick(sh)) {
                st = 130;
                break;
            }
        }
        vfree(&items);
    } else if (c->type == N_GROUP) st = run_node(sh, c->a, pg);
    fds_pop(&io, save);
    return st;
}
static int run_simple_inline(struct shell *sh, struct node *c, struct prog *pg, int bg, const char *text) {
    struct vec av = {0};
    int ns = 0, st = 0, pure = c->assign && !c->words && !c->redirs, cap = pure ? sh->cap_id : 0;
    struct saved *sv = assign_temp(sh, c->assign, &ns);
    if (pure) {
        st = sh->cap_id != cap ? sh->status : 0;
        assign_restore(sh, sv, ns, 1);
        return st;
    }
    expand_cmd(sh, c, &av);
    struct iov io = {{0}};
    if (apply_redirs(sh, c->redirs, &io)) {
        st = 1;
        goto done;
    }
    if (!av.n) goto done;
    const struct builtin *b = find_builtin(av.v[0]);
    if (b && (b->inl || !b->fn) && !bg) {
        int save[3];
        if (fds_push(&io, save)) {
            st = 1;
            goto done;
        }
        st = call_builtin(b, av.n, av.v);
        fds_pop(&io, save);
        goto done;
    }
    int pid = spawn_argv(sh, av.n, av.v, &io, 0);
    iov_release(&io);
    if (pid <= 0) st = sh->status ? sh->status : 1;
    else if (bg) job_add(sh, &pid, 1, pid, text, pg);
    else st = wait_fg(&pid, 1, pid);
done:
    iov_release(&io);
    vfree(&av);
    assign_restore(sh, sv, ns, 0);
    return st;
}
static int run_multi(struct shell *sh, struct node *p, int bg, struct prog *pg, const char *text);
static int run_pipeline(struct shell *sh, struct node *p, int bg, struct prog *pg, const char *text) {
    if (!p->a->next) {
        struct node *c = p->a;
        int st = 0;
        if (c->type == N_CMD) st = run_simple_inline(sh, c, pg, bg, text);
        else if (bg || (c->type == N_GROUP && c->sub)) {
            struct iov io = {{0}};
            int pid = apply_redirs(sh, c->redirs, &io) ? 0 : spawn_node(c, &io, 0);
            iov_release(&io);
            if (bg && pid) job_add(sh, &pid, 1, pid, text, pg);
            else if (!bg) st = pid ? wait_fg(&pid, 1, pid) : 1;
        } else st = run_compound_inline(sh, c, pg);
        return p->neg ? !st : st;
    }
    return run_multi(sh, p, bg, pg, text);
}
static NOINL int run_multi(struct shell *sh, struct node *p, int bg, struct prog *pg, const char *text) {
    int pids[8], np = 0, pgid = 0;
    struct fobj *prev_r = 0;
    for (struct node *c = p->a; c && np < 8; c = c->next) {
        struct fobj *r = 0, *w = 0;
        if (c->next && pipe_files(&r, &w)) {
            die(1, "sh: cannot create pipe\n");
            break;
        }
        struct iov io = {{prev_r, w, 0}};
        prev_r = r;
        int pid = 0;
        if (c->type == N_CMD) {
            struct vec av = {0};
            int ns = 0;
            struct saved *sv = assign_temp(sh, c->assign, &ns);
            expand_cmd(sh, c, &av);
            if (av.n && !apply_redirs(sh, c->redirs, &io)) pid = spawn_argv(sh, av.n, av.v, &io, pgid);
            vfree(&av);
            assign_restore(sh, sv, ns, 0);
        } else if (!apply_redirs(sh, c->redirs, &io)) pid = spawn_node(c, &io, pgid);
        iov_release(&io);
        if (pid > 0) {
            if (!pgid) {
                pgid = pid;
                if (!bg) set_foreground(pgid);
            }
            pids[np++] = pid;
        }
    }
    if (prev_r) fclose(prev_r);
    if (!np) return 1;
    int st = bg ? (job_add(sh, pids, np, pgid, text, pg), 0) : wait_fg(pids, np, pgid);
    return p->neg ? !st : st;
}
static int run_andor(struct shell *sh, struct node *ao, struct prog *pg, int force_fg) {
    if (ao->bg && !force_fg) {
        if (!ao->a->next) return run_pipeline(sh, ao->a, 1, pg, sh->curtext);
        int pid = spawn_node(ao, 0, 0);
        if (pid) job_add(sh, &pid, 1, pid, sh->curtext, pg);
        return 0;
    }
    int st = 0;
    for (struct node *p = ao->a; p; p = p->next) {
        if ((p->op == OP_AND && st != 0) || (p->op == OP_OR && st == 0)) continue;
        st = sh->status = run_pipeline(sh, p, 0, pg, sh->curtext);
    }
    return st;
}
static int run_list(struct shell *sh, struct node *l, struct prog *pg) {
    int st = 0;
    for (struct node *ao = l->a; ao; ao = ao->next) st = sh->status = run_andor(sh, ao, pg, 0);
    return st;
}
static int run_node(struct shell *sh, struct node *n, struct prog *pg) {
    if (n->type == N_LIST) return run_list(sh, n, pg);
    if (n->type == N_ANDOR) return run_andor(sh, n, pg, 1);
    return n->type == N_CMD ? run_simple_inline(sh, n, pg, 0, sh->curtext) : run_compound_inline(sh, n, pg);
}
static int run_text_body(struct shell *sh, const char *text, int *incomplete) {
    usize len = strlen(text), cap = 8 * len + 4096;
    struct prog *pg = malloc(sizeof *pg);
    if (!pg) return 1;
    pg->ar = (struct arena){malloc(cap), 0, cap};
    pg->refs = 1;
    if (!pg->ar.p) {
        free(pg);
        return 1;
    }
    struct node *root;
    const char *err = 0;
    int r = parse_program(text, &pg->ar, &root, &err), st = 0;
    if (incomplete) *incomplete = (r == 1);
    if (r == 1 && !incomplete) {
        die(2, "sh: syntax error: unexpected end of input\n");
        st = 2;
    } else if (r < 0) {
        writeall(2, "sh: ", 4);
        writeall(2, err, strlen(err));
        writeall(2, "\n", 1);
        st = 2;
    } else if (r == 0) {
        char *save = dups(sh->curtext);
        const char *nl = strchr(text, '\n');
        usize l = nl ? (usize)(nl - text) : len;
        if (l > 47) l = 47;
        memcpy(sh->curtext, text, l);
        sh->curtext[l] = 0;
        st = run_list(sh, root, pg);
        if (save) strlcpy(sh->curtext, save, sizeof sh->curtext);
        free(save);
    }
    prog_unref(pg);
    return st;
}
struct rtx {
    struct shell *sh;
    const char *text;
    int *inc;
    int st;
};
static void rtx_main(void *a) {
    struct rtx *x = a;
    x->st = run_text_body(x->sh, x->text, x->inc);
}
static int run_text(struct shell *sh, const char *text, int *incomplete) {
    if (sh->depth >= MAX_DEPTH) {
        puts("\x1b[91msh: nesting too deep\x1b[0m\n");
        return 2;
    }
    int st;
    sh->depth++;
    if (sh->depth % 2 == 0) {
        struct rtx x = {sh, text, incomplete, 1};
        int t = thread_create(rtx_main, &x);
        if (t < 0) {
            die(1, "sh: out of memory\n");
            if (incomplete) *incomplete = 0;
            st = 1;
        } else {
            thread_join(t);
            st = x.st;
        }
    } else st = run_text_body(sh, text, incomplete);
    sh->depth--;
    return st;
}
static int run_script(struct shell *sh, const char *abs, int argc, char **argv) {
    struct fobj *f;
    struct vnode vn;
    int e = fopen(abs, O_RDONLY, &f);
    if (e) {
        print_err("source", abs, e);
        return 1;
    }
    if (vfs_stat(abs, &vn)) {
        fclose(f);
        return 1;
    }
    char *buf = malloc(vn.size + 1);
    if (!buf) {
        fclose(f);
        return 1;
    }
    long n = fread(f, buf, vn.size);
    fclose(f);
    buf[n > 0 ? n : 0] = 0;
    int sargc = sh->argc;
    char **sargv = sh->argv;
    sh->argc = argc;
    sh->argv = argv;
    int st = run_text(sh, buf, 0);
    sh->argc = sargc;
    sh->argv = sargv;
    free(buf);
    return st;
}
static int run_argv(struct shell *sh, int argc, char **argv) {
    const struct builtin *b = find_builtin(argv[0]);
    if (b) return call_builtin(b, argc, argv);
    struct iov io = {{0}};
    int pid = spawn_argv(sh, argc, argv, &io, 0);
    return pid <= 0 ? (sh->status ? sh->status : 127) : wait_fg(&pid, 1, pid);
}

/* ---------------- line editor & entry ---------------- */
static void tw(struct shell *sh, const char *s, usize n) { term_write(sh->term, s, n); }
static void trep(struct shell *sh, char c, int n) {
    char b[16];
    while (n > 0) {
        int k = n > 16 ? 16 : n;
        memset(b, c, k);
        tw(sh, b, k);
        n -= k;
    }
}
static void refresh(struct shell *sh, const char *buf, int len, int oldcur, int cur, int erase) {
    trep(sh, '\b', oldcur);
    tw(sh, buf, len);
    trep(sh, ' ', erase);
    trep(sh, '\b', len + erase - cur);
}
static void show_prompt(struct shell *sh) {
    out(sh, "\x1b[96m");
    out(sh, sh->cwd);
    out(sh, sh->status ? " \x1b[91m$ \x1b[0m" : " \x1b[92m$ \x1b[0m");
}
static void hist_add(struct shell *sh, const char *l) {
    if (!*l || (sh->hist_n && !strcmp(sh->hist[(sh->hist_n - 1) % 16], l))) return;
    int idx = sh->hist_n % 16;
    free(sh->hist[idx]);
    if ((sh->hist[idx] = dups(l))) sh->hist_n++;
}
struct cs {
    char cand[64][44], dirpart[128], prefix[44], nw[200], ab[128];
};
static NOINL int complete(struct shell *sh, char *buf, int *len, int *curp, int max) {
    if (*curp != *len) return 0;
    int ws = *len, first = 1, n = 0, res = 0;
    while (ws > 0 && buf[ws - 1] != ' ') ws--;
    for (int i = 0; i < ws; i++)
        if (buf[i] != ' ') first = 0;
    char *word = buf + ws;
    int wl = *len - ws;
    struct cs *c = malloc(sizeof *c);
    if (!c) return 0;
    c->dirpart[0] = 0;
    const char *slash = 0;
    for (int i = 0; i < wl; i++)
        if (word[i] == '/') slash = word + i;
    if (first && !slash) {
        strlcpy(c->prefix, word, 44);
        for (int i = 0; i < NB && n < 64; i++)
            if (!strncmp(builtins[i].name, c->prefix, wl)) strlcpy(c->cand[n++], builtins[i].name, 44);
        for (int i = 0; i < sh->kv_n && n < 64; i++)
            if (sh->kv[i].alias && !strncmp(sh->kv[i].k, c->prefix, wl)) strlcpy(c->cand[n++], sh->kv[i].k, 44);
        struct kdirent d;
        const char *pp = env_get("PATH");
        if (!pp) pp = "/os/prog";
        while (*pp) {
            char *dir = c->ab;
            int l = 0;
            while (*pp && *pp != ':' && l < 63) dir[l++] = *pp++;
            dir[l] = 0;
            if (*pp == ':') pp++;
            for (int i = 0; vfs_readdir(dir, i, &d) == 0 && n < 64; i++)
                if (d.type == KT_FILE && !strncmp(d.name, c->prefix, wl)) strlcpy(c->cand[n++], d.name, 44);
        }
    } else {
        usize dl = slash ? (usize)(slash - word) + 1 : 0;
        if (dl > 127) dl = 127;
        memcpy(c->dirpart, word, dl);
        c->dirpart[dl] = 0;
        strlcpy(c->prefix, word + dl, 44);
        vfs_abspath(sh->cwd, dl ? c->dirpart : ".", c->ab, sizeof c->ab);
        struct kdirent d;
        int pl = (int)strlen(c->prefix);
        for (int i = 0; vfs_readdir(c->ab, i, &d) == 0 && n < 64; i++)
            if (!strncmp(d.name, c->prefix, pl)) candidate(c->cand[n++], 44, d.name, d.type == KT_DIR);
    }
    if (n) {
        int common = (int)strlen(c->cand[0]);
        for (int i = 1; i < n; i++) {
            int k = 0;
            while (k < common && c->cand[i][k] == c->cand[0][k]) k++;
            common = k;
        }
        int pl = (int)strlen(c->prefix), oldlen = *len;
        if (n == 1 || common > pl) {
            strlcpy(c->nw, c->dirpart, sizeof c->nw);
            appendn(c->nw, sizeof c->nw, c->cand[0], common);
            if (n == 1 && common && c->cand[0][common - 1] != '/') append(c->nw, sizeof c->nw, " ");
            if (ws + (int)strlen(c->nw) < max) {
                strlcpy(word, c->nw, max - ws);
                *len = *curp = ws + (int)strlen(c->nw);
                res = 1;
            }
            refresh(sh, buf, *len, oldlen, *curp, 0);
        } else {
            out(sh, "\n");
            for (int i = 0; i < n; i++) {
                out(sh, c->cand[i]);
                out(sh, "  ");
            }
            out(sh, "\n");
            show_prompt(sh);
            tw(sh, buf, *len);
            res = 2;
        }
    }
    free(c);
    return res;
}
static int readline(struct shell *sh, char *buf, int max) {
    int len = 0, cur = 0, hi = sh->hist_n;
    buf[0] = 0;
    for (;;) {
        int k = term_pop(sh->term, 1);
        if (k == '\n') {
            out(sh, "\n");
            return len;
        }
        if (k == 3) {
            out(sh, "^C\n");
            buf[0] = 0;
            return -1;
        }
        if (k == 12) {
            out(sh, "\x1b[2J\x1b[H");
            show_prompt(sh);
            tw(sh, buf, len);
            trep(sh, '\b', len - cur);
        } else if (k == '\b' && cur > 0) {
            memmove(buf + cur - 1, buf + cur, len - cur + 1);
            cur--;
            len--;
            if (cur == len) tw(sh, "\b \b", 3);
            else refresh(sh, buf, len, cur + 1, cur, 1);
        } else if (k == KEY_DEL && cur < len) {
            memmove(buf + cur, buf + cur + 1, len - cur);
            refresh(sh, buf, --len, cur, cur, 1);
        } else if (k == KEY_LEFT && cur > 0) {
            cur--;
            trep(sh, '\b', 1);
        } else if (k == KEY_RIGHT && cur < len) {
            tw(sh, buf + cur, 1);
            cur++;
        } else if (k == KEY_HOME || k == 1) {
            trep(sh, '\b', cur);
            cur = 0;
        } else if (k == KEY_END || k == 5) {
            tw(sh, buf + cur, len - cur);
            cur = len;
        } else if (k == 21) {
            int old = len, oc = cur;
            len = cur = 0;
            buf[0] = 0;
            refresh(sh, buf, 0, oc, 0, old);
        } else if (k == KEY_UP || k == KEY_DOWN) {
            int old = len, oc = cur, lo = sh->hist_n > 16 ? sh->hist_n - 16 : 0;
            if (k == KEY_UP && hi > lo) hi--;
            else if (k == KEY_DOWN && hi < sh->hist_n) hi++;
            else continue;
            strlcpy(buf, hi == sh->hist_n ? "" : sh->hist[hi % 16], max);
            len = cur = (int)strlen(buf);
            refresh(sh, buf, len, oc, cur, old > len ? old - len : 0);
        } else if (k == '\t') complete(sh, buf, &len, &cur, max);
        else if (k >= 32 && k < 127 && len < max - 1) {
            memmove(buf + cur + 1, buf + cur, len - cur + 1);
            buf[cur++] = (char)k;
            len++;
            if (cur == len) {
                char c = (char)k;
                tw(sh, &c, 1);
            } else refresh(sh, buf, len, cur - 1, cur, 0);
        }
    }
}
static struct shell *shell_new(int term) {
    struct shell *sh = calloc(1, sizeof *sh);
    if (!sh) return 0;
    sh->term = term;
    strlcpy(sh->cwd, getenv("PWD") ? getenv("PWD") : "/", sizeof sh->cwd);
    env_set(sh, "PATH", "/os/prog");
    env_set(sh, "HOME", "/home");
    env_set(sh, "USER", "root");
    return sh;
}
int main(int argc, char **argv) {
    if (argc > 1 && (!strcmp(argv[1], "--builtin") || !strcmp(argv[1], "--node") || !strcmp(argv[1], "--script"))) {
        if (argc < 4) return 2;
        struct shell *sh = shell_copy(argv[2]);
        if (!sh) return 1;
        active_shell = sh;
        int r = !strcmp(argv[1], "--builtin") ? run_argv(sh, argc - 3, argv + 3)
                : !strcmp(argv[1], "--node")  ? run_node(sh, (struct node *)ptr_value(argv[3]), 0)
                                              : (argc < 5 ? 2 : run_script(sh, argv[3], argc - 3, argv + 3));
        shell_free(sh);
        return r;
    }
    int term = argc > 1 ? atoi(argv[1]) : 0;
    struct shell *sh = shell_new(term);
    if (!sh) return 1;
    active_shell = sh;
    struct vnode vn;
    if (!vfs_stat("/etc/profile", &vn)) run_script(sh, "/etc/profile", 1, (char *[]){"profile", 0});
    if (!vfs_stat("/etc/motd", &vn) && term == 0) b_cat(2, (char *[]){"cat", "/etc/motd", 0});
    char *line = malloc(200);
    if (!line) return 1;
    for (;;) {
        reap_jobs(sh);
        show_prompt(sh);
        int n = readline(sh, line, 200);
        if (n < 0) {
            sh->status = 130;
            continue;
        }
        if (!n) continue;
        hist_add(sh, line);
        int inc = 0;
        sh->status = run_text(sh, line, &inc);
        if (!inc) continue;
        char *acc = malloc(2048);
        if (!acc) {
            out(sh, "sh: out of memory\n");
            continue;
        }
        strlcpy(acc, line, 2048);
        while (inc) {
            out(sh, "\x1b[93m> \x1b[0m");
            int m = readline(sh, line, 200);
            if (m < 0) {
                sh->status = 130;
                break;
            }
            if (strlen(acc) + m + 2 >= 2048) {
                out(sh, "sh: input too long\n");
                break;
            }
            append(acc, 2048, "\n");
            append(acc, 2048, line);
            sh->status = run_text(sh, acc, &inc);
        }
        free(acc);
    }
}
