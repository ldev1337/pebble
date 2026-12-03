#include "ulib.h"
#include "parser.h"
static struct fobj stdio_fds[3] = {{0,1,0},{1,1,0},{2,1,0}};
struct job { int used, id, pgid, pids[8], npids; char text[48]; struct prog *pg; };
struct prog { struct arena ar; int refs; };
struct shell {
    int term, status, depth, next_job, argc, cap_id;
    char cwd[128];
    char curtext[48];
    char **argv;
    struct { char k[16], v[96]; int used; } env[32], alias[16];
    char hist[16][200]; int hist_n;
    struct job jobs[8];
};
static struct shell *active_shell;

/* Pebble shell: one instance per virtual terminal, runs as a (cooperative) kernel process.
 * Pipes, &, jobs, if/while/until/for, { }, ( ), redirections (< > >> n> n>&m), $VAR ${VAR:-d} $? $$ $# $1..,
 * $(cmd), $((expr)), globs (* ? [..]), aliases, scripts (source / *.sh), line editor with history + completion. */
#define shell_current() (active_shell)

static void out(struct shell *sh, const char *s){ term_write(sh->term, s, strlen(s)); }

/* ---------------- environment / aliases ---------------- */
const char *env_get(const char *k){
    struct shell *sh = shell_current(); if (!sh) return 0;
    if (!strcmp(k, "PWD")) return shell_current()->cwd;
    for (int i = 0; i < 32; i++) if (sh->env[i].used && !strcmp(sh->env[i].k, k)) return sh->env[i].v;
    return 0;
}
static int env_set(struct shell *sh, const char *k, const char *v){
    if (!*k || strlen(k) >= 16) return E_INVAL;
    int fi = -1;
    for (int i = 0; i < 32; i++) {
        if (sh->env[i].used && !strcmp(sh->env[i].k, k)) { strlcpy(sh->env[i].v, v, 96); return 0; }
        if (!sh->env[i].used && fi < 0) fi = i;
    }
    if (fi < 0) return E_NOSPC;
    sh->env[fi].used = 1; strlcpy(sh->env[fi].k, k, 16); strlcpy(sh->env[fi].v, v, 96); return 0;
}
static void env_unset(struct shell *sh, const char *k){ for (int i = 0; i < 32; i++) if (sh->env[i].used && !strcmp(sh->env[i].k, k)) sh->env[i].used = 0; }
static const char *alias_get(struct shell *sh, const char *k){
    for (int i = 0; i < 16; i++) if (sh->alias[i].used && !strcmp(sh->alias[i].k, k)) return sh->alias[i].v;
    return 0;
}

/* ---------------- dynamic vectors / buffers ---------------- */
struct vec { char **v; int n, cap; };
static void vpush(struct vec *v, char *s){
    if (v->n + 2 > v->cap) { v->cap = v->cap ? v->cap * 2 : 8; v->v = realloc(v->v, v->cap * sizeof(char *)); }
    v->v[v->n++] = s; v->v[v->n] = 0;
}
static void vfree(struct vec *v){ for (int i = 0; i < v->n; i++) free(v->v[i]); free(v->v); v->v = 0; v->n = v->cap = 0; }
static char *dupn(const char *s, size_t n){ char *d = malloc(n + 1); if (d) { memcpy(d, s, n); d[n] = 0; } return d; }

struct eb { char *s; u8 *f; int n, cap; };           /* expansion buffer: char + flag (0 plain, 1 quoted, 2 unquoted-expansion) */
static void eb_put(struct eb *e, char c, u8 f){
    if (e->n + 1 >= e->cap) { e->cap = e->cap ? e->cap * 2 : 64; e->s = realloc(e->s, e->cap); e->f = realloc(e->f, e->cap); }
    e->s[e->n] = c; e->f[e->n] = f; e->n++;
}
static void eb_str(struct eb *e, const char *s, size_t n, u8 f){ for (size_t i = 0; i < n; i++) eb_put(e, s[i], f); }

static int atoi_(const char *s){ int n = 0, neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0'); return neg ? -n : n; }
static int run_text(struct shell *sh, const char *text, int *incomplete);

/* ---------------- arithmetic: $(( ... )) ---------------- */
static const char *ap_; static int abad_;
static long a_expr(void);
static void a_ws(void){ while (*ap_ == ' ') ap_++; }
static long a_atom(void){
    a_ws();
    if (*ap_ == '(') { ap_++; long v = a_expr(); a_ws(); if (*ap_ == ')') ap_++; else abad_ = 1; return v; }
    if (*ap_ == '-') { ap_++; return -a_atom(); }
    if (*ap_ == '+') { ap_++; return a_atom(); }
    if (*ap_ == '!') { ap_++; return !a_atom(); }
    if ((*ap_ >= 'a' && *ap_ <= 'z') || (*ap_ >= 'A' && *ap_ <= 'Z') || *ap_ == '_') {
        char nm[16]; int l = 0;
        while (((*ap_ >= 'a' && *ap_ <= 'z') || (*ap_ >= 'A' && *ap_ <= 'Z') || *ap_ == '_' || (*ap_ >= '0' && *ap_ <= '9')) && l < 15) nm[l++] = *ap_++;
        nm[l] = 0; const char *v = env_get(nm); long r = 0; int neg = 0;
        if (v) { if (*v == '-') { neg = 1; v++; } while (*v >= '0' && *v <= '9') r = r * 10 + (*v++ - '0'); }
        return neg ? -r : r;
    }
    long v = 0; int any = 0;
    if (ap_[0] == '0' && (ap_[1] == 'x' || ap_[1] == 'X')) {
        ap_ += 2;
        for (;; ap_++, any = 1) { int d = *ap_ >= '0' && *ap_ <= '9' ? *ap_ - '0' : *ap_ >= 'a' && *ap_ <= 'f' ? *ap_ - 'a' + 10 : *ap_ >= 'A' && *ap_ <= 'F' ? *ap_ - 'A' + 10 : -1; if (d < 0) break; v = v * 16 + d; }
    } else for (; *ap_ >= '0' && *ap_ <= '9'; ap_++, any = 1) v = v * 10 + (*ap_ - '0');
    if (!any) abad_ = 1;
    return v;
}
static long a_mul(void){
    long v = a_atom();
    for (;;) { a_ws(); char o = *ap_; if (o != '*' && o != '/' && o != '%') return v; ap_++; long r = a_atom();
        if (o == '*') v *= r; else if (!r) { abad_ = 2; return 0; } else v = o == '/' ? v / r : v % r; }
}
static long a_add(void){
    long v = a_mul();
    for (;;) { a_ws(); char o = *ap_; if (o != '+' && o != '-') return v; ap_++; long r = a_mul(); v = o == '+' ? v + r : v - r; }
}
static long a_expr(void){
    long v = a_add(); a_ws();
    for (;;) {
        a_ws(); char c = ap_[0], d = ap_[1]; long r;
        if (c == '<' && d == '=') { ap_ += 2; r = a_add(); v = v <= r; }
        else if (c == '>' && d == '=') { ap_ += 2; r = a_add(); v = v >= r; }
        else if (c == '=' && d == '=') { ap_ += 2; r = a_add(); v = v == r; }
        else if (c == '!' && d == '=') { ap_ += 2; r = a_add(); v = v != r; }
        else if (c == '<') { ap_++; r = a_add(); v = v < r; }
        else if (c == '>') { ap_++; r = a_add(); v = v > r; }
        else return v;
    }
}
static long arith(const char *e, int *bad){ ap_ = e; abad_ = 0; long v = a_expr(); a_ws(); if (*ap_) abad_ = 1; *bad = abad_; return v; }

/* ---------------- $(command) capture ---------------- */
static char *capture(struct shell *sh, const char *text, size_t len){
    char *t = dupn(text, len); if (!t) return 0;
    char path[64], pid[16], cap_id[16]; itoa(getpid(), pid, sizeof pid); itoa(++sh->cap_id, cap_id, sizeof cap_id);
    join3(path, sizeof path, "/tmp/.shcap-", pid, "-"); append(path, sizeof path, cap_id);
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC); if(fd<0){free(t);return 0;}
    int save=fd_save(1); if(save<0){close(fd);unlink(path);free(t);return 0;}
    if(dup2(fd,1)<0){fd_restore(save,1);close(fd);unlink(path);free(t);return 0;}
    close(fd); int inc=0; sh->status=run_text(sh,t,&inc); fd_restore(save,1); free(t);
    fd=open(path,O_RDONLY); unlink(path); if(fd<0)return dupn("",0);
    char *r=readfd(fd,0); close(fd); if(!r)return 0;
    size_t n=strlen(r);while(n&&r[n-1]=='\n')n--;r[n]=0;return r;
}

/* ---------------- word expansion ---------------- */
static const char *special_var(struct shell *sh, char c, char *buf){
    if (c == '?') { itoa(sh->status, buf, 16); return buf; }
    if (c == '$') { itoa(getpid(), buf, 16); return buf; }
    if (c == '#') { itoa(sh->argc > 0 ? sh->argc - 1 : 0, buf, 16); return buf; }
    if (c >= '0' && c <= '9') { int i = c - '0'; return (i < sh->argc && sh->argv) ? sh->argv[i] : (i == 0 ? "pebble" : ""); }
    return 0;
}
static void dollar(struct shell *sh, const char **pp, struct eb *e, int quoted){
    const char *p = *pp + 1; u8 f = quoted ? 1 : 2; char nb[16];
    if (*p == '(' ) {
        const char *end = parse_skip_paren(p);
        if (!end) { eb_put(e, '$', 1); *pp = *pp; return; }
        if (p[1] == '(' && end - p >= 4 && end[-2] == ')') {                       /* $(( ... )) */
            char *ex = dupn(p + 2, (end - 2) - (p + 2) - 0 - 0);
            if (ex) {
                struct eb sub = {0}; const char *q = ex; while (*q) { if (*q == '$') dollar(sh, &q, &sub, 1); else eb_put(&sub, *q, 1); q++; }
                eb_put(&sub, 0, 0); int bad; long v = arith(sub.s, &bad);
                if (bad == 2) out(sh, "sh: division by zero\n"); else if (bad) out(sh, "sh: bad arithmetic expression\n");
                char r[24]; itoa(v, r, sizeof r); eb_str(e, r, strlen(r), f);
                free(sub.s); free(sub.f); free(ex); }
        } else {
            char *o = capture(sh, p + 1, (end - 1) - (p + 1));
            if (o) { eb_str(e, o, strlen(o), f); free(o); }
        }
        *pp = end - 1; return;
    }
    if (*p == '{') {
        const char *q = p + 1; char name[16]; int l = 0;
        while (*q && *q != '}' && *q != ':' && l < 15) name[l++] = *q++;
        name[l] = 0; const char *def = 0; size_t dl = 0; int usedef = 0;
        if (*q == ':' && q[1] == '-') { def = q + 2; const char *r = def; while (*r && *r != '}') r++; dl = r - def; q = r; usedef = 1; }
        while (*q && *q != '}') q++;
        const char *v = special_var(sh, name[0], nb); if (!v || name[1]) v = env_get(name);
        if ((!v || !*v) && usedef) eb_str(e, def, dl, f); else if (v) eb_str(e, v, strlen(v), f);
        *pp = *q ? q : q - 1; return;
    }
    const char *v = special_var(sh, *p, nb);
    if (v && (*p < 'A')) { eb_str(e, v, strlen(v), f); *pp = p; return; }
    if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '_') {
        char name[16]; int l = 0;
        while (((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '_' || (*p >= '0' && *p <= '9')) && l < 15) name[l++] = *p++;
        name[l] = 0; v = env_get(name); if (v) eb_str(e, v, strlen(v), f);
        *pp = p - 1; return;
    }
    eb_put(e, '$', 1);
}
/* returns 1 if the word contained quotes */
static int exp_word(struct shell *sh, const char *w, struct eb *e){
    int qs = 0;
    for (; *w; w++) {
        char c = *w;
        if (c == '\\') { if (w[1]) { w++; eb_put(e, *w, 1); } }
        else if (c == '\'') { qs = 1; w++; while (*w && *w != '\'') eb_put(e, *w++, 1); if (!*w) break; }
        else if (c == '"') {
            qs = 1; w++;
            while (*w && *w != '"') {
                if (*w == '\\' && (w[1] == '"' || w[1] == '\\' || w[1] == '$' || w[1] == '`')) { w++; eb_put(e, *w, 1); }
                else if (*w == '$') dollar(sh, &w, e, 1);
                else eb_put(e, *w, 1);
                w++;
            }
            if (!*w) break;
        }
        else if (c == '$') dollar(sh, &w, e, 0);
        else if (c == '`') { const char *end = strchr(w + 1, '`'); if (!end) break;
            char *o = capture(sh, w + 1, end - (w + 1)); if (o) { eb_str(e, o, strlen(o), 2); free(o); } w = end; }
        else if (c == '~' && e->n == 0 && !qs && (w[1] == 0 || w[1] == '/')) { const char *h = env_get("HOME"); if (h) eb_str(e, h, strlen(h), 1); }
        else eb_put(e, c, 0);
    }
    return qs;
}
static char *expand_one(struct shell *sh, const char *raw){
    struct eb e = {0}; exp_word(sh, raw, &e); eb_put(&e, 0, 0); free(e.f); return e.s;
}

/* glob: * ? [set] with \x escapes */
static int fnm(const char *p, const char *s){
    for (; *p; p++, s++) {
        if (*p == '*') { while (p[1] == '*') p++; if (!p[1]) return 1; for (; *s; s++) if (fnm(p + 1, s)) return 1; return fnm(p + 1, s); }
        if (!*s) return 0;
        if (*p == '?') continue;
        if (*p == '[') {
            int neg = p[1] == '!', ok = 0; const char *q = p + 1 + neg;
            for (; *q && (q == p + 1 + neg || *q != ']'); q++) {
                if (q[1] == '-' && q[2] && q[2] != ']') { if (*s >= *q && *s <= q[2]) ok = 1; q += 2; }
                else if (*q == *s) ok = 1;
            }
            if (ok == neg) return 0;
            p = q; continue;
        }
        if (*p == '\\' && p[1]) p++;
        if (*p != *s) return 0;
    }
    return !*s;
}
static void glob_rec(const char *prefix, const char *pat, struct vec *found){
    if (!*pat) { if (prefix[0]) vpush(found, dupn(prefix, strlen(prefix))); return; }
    const char *e = pat; while (*e && *e != '/') { if (*e == '\\' && e[1]) e++; e++; }
    int last = *e == 0; char comp[64]; size_t cl = (size_t)(e - pat); if (cl > 63) cl = 63; memcpy(comp, pat, cl); comp[cl] = 0;
    int meta = 0; for (size_t i = 0; i < cl; i++) { if (comp[i] == '\\') { i++; continue; } if (comp[i] == '*' || comp[i] == '?' || comp[i] == '[') meta = 1; }
    char np[200], ab[128];
    if (!meta) {
        char lit[64]; size_t k = 0; for (size_t i = 0; i < cl; i++) { if (comp[i] == '\\' && comp[i + 1]) i++; lit[k++] = comp[i]; } lit[k] = 0;
        join3(np, sizeof np, prefix, lit, last ? "" : "/");
        if (last) { struct vnode vn; vfs_abspath(shell_current()->cwd, np, ab, sizeof ab); if (!vfs_stat(ab, &vn)) vpush(found, dupn(np, strlen(np))); }
        else glob_rec(np, e + 1, found);
        return;
    }
    vfs_abspath(shell_current()->cwd, prefix[0] ? prefix : ".", ab, sizeof ab);
    struct kdirent d;
    for (int i = 0; vfs_readdir(ab, i, &d) == 0; i++) {
        if (d.name[0] == '.' && comp[0] != '.') continue;
        if (!fnm(comp, d.name)) continue;
        if (last) { join3(np, sizeof np, prefix, d.name, ""); vpush(found, dupn(np, strlen(np))); }
        else if (d.type == KT_DIR) { join3(np, sizeof np, prefix, d.name, "/"); glob_rec(np, e + 1, found); }
    }
}
static void glob_into(const char *pat, struct vec *out){
    struct vec found = {0};
    if (pat[0] == '/') glob_rec("/", pat + 1, &found); else glob_rec("", pat, &found);
    for (int i = 1; i < found.n; i++) { char *k = found.v[i]; int j = i - 1; while (j >= 0 && strcmp(found.v[j], k) > 0) { found.v[j + 1] = found.v[j]; j--; } found.v[j + 1] = k; }
    if (!found.n) { char *lit = malloc(strlen(pat) + 1), *w = lit; for (const char *q = pat; *q; q++) { if (*q == '\\' && q[1]) q++; *w++ = *q; } *w = 0; vpush(out, lit); }
    else { for (int i = 0; i < found.n; i++) vpush(out, found.v[i]); free(found.v); }
}
/* full expansion of one word into 0..n fields (split + glob) */
static void expand_fields(struct shell *sh, const char *raw, struct vec *out){
    struct eb e = {0}; int qs = exp_word(sh, raw, &e);
    struct eb fb = {0}; int emitted = 0, in = 0;
    for (int i = 0; i <= e.n; i++) {
        int end = i == e.n; char c = end ? 0 : e.s[i]; u8 f = end ? 0 : e.f[i];
        if (end || (f == 2 && (c == ' ' || c == '\t' || c == '\n'))) {
            if (in) {
                int meta = 0; for (int k = 0; k < fb.n; k++) if (fb.f[k] == 0 && (fb.s[k] == '*' || fb.s[k] == '?' || fb.s[k] == '[')) meta = 1;
                eb_put(&fb, 0, 0);
                if (meta) {
                    struct eb pe = {0};
                    for (int k = 0; k < fb.n - 1; k++) { if (fb.f[k] != 0 && (fb.s[k] == '*' || fb.s[k] == '?' || fb.s[k] == '[' || fb.s[k] == '\\')) eb_put(&pe, '\\', 0); eb_put(&pe, fb.s[k], 0); }
                    eb_put(&pe, 0, 0); glob_into(pe.s, out); free(pe.s); free(pe.f);
                } else vpush(out, dupn(fb.s, strlen(fb.s)));
                emitted++; fb.n = 0; in = 0;
            }
            continue;
        }
        eb_put(&fb, c, f); in = 1;
    }
    if (!emitted && qs) vpush(out, dupn("", 0));
    free(fb.s); free(fb.f); free(e.s); free(e.f);
}
static void expand_words(struct shell *sh, struct word *w, struct vec *out){ for (; w; w = w->next) expand_fields(sh, w->s, out); }

/* ---------------- builtins ---------------- */
typedef int (*bfn)(int, char **);
struct builtin { const char *name; bfn fn; int inl; const char *help; };
static const struct builtin *find_builtin(const char *n);
static int run_argv(struct shell *sh, int argc, char **argv);

static void print_err(const char *who, const char *what, int e){ printf("\x1b[91m%s: %s: %s\x1b[0m\n", who, what, strerror(e)); }
static int apath(const char *p, char *o){ return vfs_abspath(shell_current()->cwd, p, o, 128); }

static int b_echo(int argc, char **argv){
    int i = 1, nl = 1;
    if (argc > 1 && !strcmp(argv[1], "-n")) { nl = 0; i++; }
    for (; i < argc; i++) { puts(argv[i]); if (i + 1 < argc) putchar(' '); }
    if (nl) putchar('\n');
    return 0;
}
static int b_pwd(int c, char **v){ (void)c; (void)v; printf("%s\n", shell_current()->cwd); return 0; }
static int b_cd(int argc, char **argv){
    char a[128]; const char *t = argc > 1 ? argv[1] : (env_get("HOME") ? env_get("HOME") : "/");
    if (apath(t, a)) return 1;
    struct vnode vn; int r = vfs_stat(a, &vn);
    if (r) { print_err("cd", t, r); return 1; }
    if (vn.type != KT_DIR) { print_err("cd", t, E_NOTDIR); return 1; }
    if (chdir(a)) { print_err("cd", t, E_NOTDIR); return 1; } strlcpy(shell_current()->cwd, a, sizeof shell_current()->cwd); return 0;
}
static int ls_one(const char *path, int lflag, int header){
    char a[128]; if (apath(path, a)) return 1;
    struct vnode vn; int r = vfs_stat(a, &vn);
    if (r) { print_err("ls", path, r); return 1; }
    if (vn.type == KT_FILE) { if (lflag) printf("- %8u  %s\n", vn.size, path); else printf("%s\n", path); return 0; }
    if (header) printf("%s:\n", path);
    struct kdirent *ents = malloc(sizeof *ents * 128); int n = 0;
    if (!ents) return 1;
    while (n < 128 && (r = vfs_readdir(a, n, &ents[n])) == 0) n++;
    for (int i = 1; i < n; i++) { struct kdirent k = ents[i]; int j = i - 1; while (j >= 0 && strcmp(ents[j].name, k.name) > 0) { ents[j + 1] = ents[j]; j--; } ents[j + 1] = k; }
    for (int i = 0; i < n; i++) {
        const char *col = ents[i].type == KT_DIR ? "\x1b[96m" : "";
        if (lflag) printf("%c %8u  %s%s%s\n", ents[i].type == KT_DIR ? 'd' : '-', ents[i].size, col, ents[i].name, "\x1b[0m");
        else printf("%s%s\x1b[0m%s", col, ents[i].name, ents[i].type == KT_DIR ? "/  " : "  ");
    }
    if (!lflag && n) putchar('\n');
    free(ents);
    if (r != E_NOENT) { print_err("ls", path, r); return 1; }
    return 0;
}
static int b_ls(int argc, char **argv){
    int lflag = 0, np = 0, rc = 0; const char *paths[16];
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "-l")) lflag = 1; else if (np < 16) paths[np++] = argv[i]; }
    if (!np) paths[np++] = ".";
    for (int i = 0; i < np; i++) rc |= ls_one(paths[i], lflag, np > 1);
    return rc;
}
static int b_cat(int argc, char **argv){
    char buf[512]; long n; int rc = 0;
    if (argc == 1) { while ((n = read(0, buf, sizeof buf)) > 0) write(1, buf, n); return 0; }
    for (int i = 1; i < argc; i++) {
        char a[128]; if (apath(argv[i], a)) { rc = 1; continue; }
        struct fobj *f; int r = fopen(a, O_RDONLY, &f);
        if (r) { print_err("cat", argv[i], r); rc = 1; continue; }
        while ((n = fread(f, buf, sizeof buf)) > 0) if (write(1, buf, n) < 0) break;
        if (n < 0) { print_err("cat", argv[i], (int)n); rc = 1; }
        fclose(f);
    }
    return rc;
}
static int b_set(int argc, char **argv){
    struct shell *sh = shell_current();
    if (argc == 1) { for (int i = 0; i < 32; i++) if (sh->env[i].used) printf("%s=%s\n", sh->env[i].k, sh->env[i].v); return 0; }
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (!eq) { printf("set: expected NAME=value, got '%s'\n", argv[i]); return 1; }
        *eq = 0; int r = env_set(sh, argv[i], eq + 1); if (r) { print_err("set", argv[i], r); return 1; }
    }
    return 0;
}
static int b_unset(int argc, char **argv){ for (int i = 1; i < argc; i++) env_unset(shell_current(), argv[i]); return 0; }
static int b_alias(int argc, char **argv){
    struct shell *sh = shell_current();
    if (argc == 1) { for (int i = 0; i < 16; i++) if (sh->alias[i].used) printf("alias %s='%s'\n", sh->alias[i].k, sh->alias[i].v); return 0; }
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '='); if (!eq) { const char *v = alias_get(sh, argv[i]); if (v) printf("alias %s='%s'\n", argv[i], v); continue; }
        *eq = 0; int slot = -1;
        for (int k = 0; k < 16; k++) { if (sh->alias[k].used && !strcmp(sh->alias[k].k, argv[i])) { slot = k; break; } if (!sh->alias[k].used && slot < 0) slot = k; }
        if (slot < 0 || strlen(argv[i]) >= 16) { puts("alias: table full\n"); return 1; }
        sh->alias[slot].used = 1; strlcpy(sh->alias[slot].k, argv[i], 16); strlcpy(sh->alias[slot].v, eq + 1, 96);
    }
    return 0;
}
static int b_unalias(int argc, char **argv){ struct shell *sh = shell_current(); for (int i = 1; i < argc; i++) for (int k = 0; k < 16; k++) if (sh->alias[k].used && !strcmp(sh->alias[k].k, argv[i])) sh->alias[k].used = 0; return 0; }
static int b_clear(int c, char **v){ (void)c; (void)v; puts("\x1b[2J\x1b[H"); return 0; }
static int b_split(int argc, char **argv){ (void)argc;(void)argv;puts("split is managed by the terminal driver\n");return 1; }
static int b_disk(int c, char **v){ (void)c;(void)v; char *b=slurp("/proc/mounts",0);if(!b){puts("disk information unavailable\n");return 1;}puts(b);free(b);return 0; }
static int b_ver(int c, char **v){ (void)c; (void)v; puts("Pebble 0.2  preemptive single core\n"); return 0; }
static int b_reboot(int c, char **v){ (void)c;(void)v;puts("reboot is a kernel operation\n");return 1; }
static int b_halt(int c, char **v){ (void)c;(void)v;puts("halt is a kernel operation\n");return 1; }
static int b_true(int c, char **v){ (void)c; (void)v; return 0; }
static int b_false(int c, char **v){ (void)c; (void)v; return 1; }
static int b_history(int c, char **v){
    (void)c; (void)v; struct shell *sh = shell_current();
    for (int i = sh->hist_n > 16 ? sh->hist_n - 16 : 0; i < sh->hist_n; i++) printf("%3d  %s\n", i + 1, sh->hist[i % 16]);
    return 0;
}
static int b_jobs(int c, char **v){
    (void)c; (void)v; struct shell *sh = shell_current();
    for (int i = 0; i < 8; i++) if (sh->jobs[i].used) printf("[%d]  Running  pgid %d  %s\n", sh->jobs[i].id, sh->jobs[i].pgid, sh->jobs[i].text);
    return 0;
}
static void job_free(struct job *j);
static int b_wait(int argc, char **argv){
    struct shell *sh = shell_current(); int st = 0;
    for (int i = 0; i < 8; i++) {
        struct job *j = &sh->jobs[i]; if (!j->used) continue;
        if (argc > 1) { int ok = 0; for (int k = 0; k < j->npids; k++) if (j->pids[k] == atoi_(argv[1])) ok = 1; if (!ok) continue; }
        for (int k = 0; k < j->npids; k++) if (j->pids[k]) { wait_status(j->pids[k], &st, 0); j->pids[k] = 0; }
        job_free(j);
    }
    return st;
}
static int b_kill(int argc, char **argv){
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        int r = kill_status(atoi_(argv[i]), 137);
        if (r) { print_err("kill", argv[i], r); rc = 1; }
    }
    if (argc < 2) { puts("usage: kill [-9] pid...\n"); return 1; }
    return rc;
}
static int b_test(int argc, char **argv){
    if (!strcmp(argv[0], "[")) { if (argc < 2 || strcmp(argv[argc - 1], "]")) { puts("[: missing ]\n"); return 2; } argc--; }
    char **a = argv + 1; int n = argc - 1, neg = 0;
    if (n > 0 && !strcmp(a[0], "!")) { neg = 1; a++; n--; }
    int r = 0;
    if (n == 0) r = 0;
    else if (n == 1) r = a[0][0] != 0;
    else if (n == 2) {
        char ab[128]; struct vnode vn; const char *op = a[0];
        if (!strcmp(op, "-z")) r = a[1][0] == 0;
        else if (!strcmp(op, "-n")) r = a[1][0] != 0;
        else if (!strcmp(op, "-e") || !strcmp(op, "-f") || !strcmp(op, "-d")) {
            r = !apath(a[1], ab) && !vfs_stat(ab, &vn);
            if (r && !strcmp(op, "-f")) r = vn.type == KT_FILE;
            if (r && !strcmp(op, "-d")) r = vn.type == KT_DIR;
        } else { printf("test: unknown operator %s\n", op); return 2; }
    } else if (n == 3) {
        const char *x = a[0], *op = a[1], *y = a[2];
        if (!strcmp(op, "=") || !strcmp(op, "==")) r = !strcmp(x, y);
        else if (!strcmp(op, "!=")) r = strcmp(x, y) != 0;
        else if (!strcmp(op, "-eq")) r = atoi_(x) == atoi_(y);
        else if (!strcmp(op, "-ne")) r = atoi_(x) != atoi_(y);
        else if (!strcmp(op, "-lt")) r = atoi_(x) < atoi_(y);
        else if (!strcmp(op, "-le")) r = atoi_(x) <= atoi_(y);
        else if (!strcmp(op, "-gt")) r = atoi_(x) > atoi_(y);
        else if (!strcmp(op, "-ge")) r = atoi_(x) >= atoi_(y);
        else { printf("test: unknown operator %s\n", op); return 2; }
    } else { puts("test: too many arguments\n"); return 2; }
    return (r ^ neg) ? 0 : 1;
}
static int b_read(int argc, char **argv){
    struct shell *sh = shell_current(); char line[200]; int n = 0; char c;
    while (n < 199 && read(0, &c, 1) == 1) { if (c == '\n') break; line[n++] = c; }
    int eof = (n == 0 && c != '\n');
    line[n] = 0; if (argc > 1) env_set(sh, argv[1], line); else env_set(sh, "REPLY", line);
    return eof ? 1 : 0;
}
static int run_script(struct shell *sh, const char *abs, int argc, char **argv);
static int b_source(int argc, char **argv){
    if (argc < 2) { puts("usage: source file [args]\n"); return 1; }
    char a[128]; if (apath(argv[1], a)) return 1;
    return run_script(shell_current(), a, argc - 1, argv + 1);
}
static int b_help(int c, char **v);
static int b_time(int argc, char **argv){
    if (argc < 2) { puts("usage: time command...\n"); return 1; }
    uint64_t t0 = clock_counter(); int r = run_argv(shell_current(), argc - 1, argv + 1); uint64_t dt = clock_counter() - t0;
    unsigned long us = (unsigned long)(dt * 1000 / clock_khz());
    printf("\x1b[90mreal %lu.%03lu ms  (%lu Mcycles)\x1b[0m\n", us / 1000, us % 1000, (unsigned long)(dt >> 20));
    return r;
}
static int b_type(int argc, char **argv){
    struct shell *sh = shell_current(); int rc = 0;
    for (int i = 1; i < argc; i++) {
        const char *al = alias_get(sh, argv[i]);
        if (al) printf("%s is an alias for '%s'\n", argv[i], al);
        else if (find_builtin(argv[i])) printf("%s is a shell builtin\n", argv[i]);
        else { char p[128]; const char *pp = env_get("PATH"); int found = 0; if (!pp) pp = "/os/prog";
            while (*pp && !found) { char dir[64]; int l = 0; while (*pp && *pp != ':' && l < 63) dir[l++] = *pp++; dir[l] = 0; if (*pp == ':') pp++;
                struct vnode vn; join3(p, sizeof p, dir, "/", argv[i]); if (!vfs_stat(p, &vn)) { printf("%s is %s\n", argv[i], p); found = 1; } }
            if (!found) { printf("%s: not found\n", argv[i]); rc = 1; } }
    }
    return rc;
}
static const struct builtin builtins[] = {
    {"help", b_help, 0, "this list"}, {"cd", b_cd, 1, "cd [dir]"}, {"pwd", b_pwd, 0, "print working directory"},
    {"echo", b_echo, 0, "echo [-n] args"}, {"ls", b_ls, 0, "ls [-l] [dir]"}, {"cat", b_cat, 0, "cat [file...] (stdin if none)"},
    {"set", b_set, 1, "set [NAME=value...]  (list/assign)"}, {"export", b_set, 1, "same as set"}, {"env", b_set, 0, "list variables"},
    {"unset", b_unset, 1, "unset NAME"}, {"alias", b_alias, 1, "alias [name=value]"}, {"unalias", b_unalias, 1, "unalias name"},
    {"history", b_history, 1, "command history"}, {"jobs", b_jobs, 1, "background jobs"}, {"wait", b_wait, 1, "wait [pid]"},
    {"kill", b_kill, 0, "kill pid..."}, {"clear", b_clear, 0, "clear the pane"}, {"split", b_split, 0, "split 1|2|3  (terminal panes)"},
    {"source", b_source, 1, "source file [args]"}, {".", b_source, 1, "same as source"},
    {"test", b_test, 0, "test expr  (-e -f -d -z -n = != -eq -lt ...)"}, {"[", b_test, 0, "[ expr ]"},
    {"read", b_read, 1, "read VAR  (line from stdin)"}, {"time", b_time, 1, "time command..."}, {"type", b_type, 0, "how a name resolves"},
    {"true", b_true, 0, "exit 0"}, {"false", b_false, 0, "exit 1"}, {":", b_true, 0, "no-op"},
    {"disk", b_disk, 0, "block device + SlabFS info"}, {"ver", b_ver, 0, "version"}, {"reboot", b_reboot, 0, "reset"}, {"halt", b_halt, 0, "stop CPU"},
};
#define NB ((int)(sizeof builtins / sizeof builtins[0]))
static const struct builtin *find_builtin(const char *n){ for (int i = 0; i < NB; i++) if (!strcmp(builtins[i].name, n)) return &builtins[i]; return 0; }
static int b_help(int c, char **v){
    (void)c; (void)v;
    puts("\x1b[93mbuiltins\x1b[0m\n");
    for (int i = 0; i < NB; i++) printf("  %-8s %s\n", builtins[i].name, builtins[i].help);
    puts("\x1b[93mprograms\x1b[0m  ELF64 files in /os/prog (ls /os/prog), or run any path\n"
          "\x1b[93msyntax\x1b[0m    a | b   a && b   a || b   a ; b   a &   ! a   ( a )   { a; }\n"
          "          if/elif/else/fi  while/until/do/done  for x in ..; do ..; done\n"
          "          > >> < 2> 2>&1   $VAR ${V:-d} $? $$ $(cmd) $((1+2))  * ? [a-z]  ~  'q' \"q\"  # comment\n"
          "\x1b[93mkeys\x1b[0m      Up/Down history, Tab complete, Ctrl-A/E/U/L/C   |  Ctrl-B 1/2/3 split, o next, F1-F3 focus\n");
    return 0;
}

/* ---------------- execution ---------------- */
static void prog_unref(struct prog *pg){ if (pg && --pg->refs == 0) { free(pg->ar.p); free(pg); } }
static void job_free(struct job *j){ prog_unref(j->pg); memset(j, 0, sizeof *j); }
static int loop_tick(struct shell *sh){            /* let IRQs in, give others a turn, notice Ctrl-C */
    (void)sh;
    yield();
    return term_intr_take(sh->term);
}

struct iov { struct fobj *f[3]; };
static void iov_release(struct iov *io){ for (int i = 0; i < 3; i++) if (io->f[i]) { fclose(io->f[i]); io->f[i] = 0; } }
static int apply_redirs(struct shell *sh, struct redir *r, struct iov *io){
    for (; r; r = r->next) {
        if (r->fd < 0 || r->fd > 2) { puts("sh: only fds 0-2 can be redirected\n"); return 1; }
        if (r->kind == R_DUP) {
            if (r->dupfd < 0 || r->dupfd > 2) { puts("sh: bad fd duplication\n"); return 1; }
            struct fobj *src = io->f[r->dupfd] ? io->f[r->dupfd] : &stdio_fds[r->dupfd];
            if (!src) { puts("sh: bad fd\n"); return 1; }
            if (io->f[r->fd]) fclose(io->f[r->fd]);
            io->f[r->fd] = fref(src); continue;
        }
        char *t = expand_one(sh, r->target); char ab[128]; struct fobj *f;
        int fl = r->kind == R_IN ? O_RDONLY : (O_WRONLY | O_CREAT | (r->kind == R_APP ? O_APPEND : O_TRUNC));
        int e = apath(t, ab); if (!e) e = fopen(ab, fl, &f);
        if (e) { print_err("sh", t, e); free(t); return 1; }
        free(t);
        if (io->f[r->fd]) fclose(io->f[r->fd]);
        io->f[r->fd] = f;
    }
    return 0;
}
static int resolve(const char *name, char *out){
    struct vnode vn;
    if (strchr(name, '/')) { if (apath(name, out)) return E_INVAL; return vfs_stat(out, &vn) ? E_NOENT : 0; }
    const char *pp = env_get("PATH"); if (!pp) pp = "/os/prog";
    while (*pp) {
        char dir[64]; int l = 0;
        while (*pp && *pp != ':' && l < 63) dir[l++] = *pp++;
        dir[l] = 0; if (*pp == ':') pp++;
        join3(out, 128, dir, "/", name);
        if (!vfs_stat(out, &vn) && vn.type == KT_FILE) return 0;
    }
    return E_NOENT;
}
static int sub_main(int argc, char **argv);
static int is_script(const char *p){ size_t l = strlen(p); return l > 3 && !strcmp(p + l - 3, ".sh"); }

/* spawn argv as a process (builtin, script or ELF). returns pid > 0, or <= 0 with status already set */
static void ptr_text(char *b,size_t n,const void *p){ utoa((unsigned long)(uintptr_t)p,16,b,n); }
static uintptr_t ptr_value(const char *s){ uintptr_t v=0; for(;*s;s++){int d=*s>='0'&&*s<='9'?*s-'0':*s>='a'&&*s<='f'?*s-'a'+10:*s>='A'&&*s<='F'?*s-'A'+10:99;if(d>=16)break;v=v*16+d;}return v; }
static int fork_exec(const char *path, char **argv, struct iov *io, int pgid){
    /* Fork clones stack/image, not the shared kernel heap: snapshot child inputs here. */
    char file[128], data[4096], *av[129]; int fds[3]={-1,-1,-1}, n=0; size_t used=0;
    size_t z=strlen(path); if(z>=sizeof file)return E_INVAL; memcpy(file,path,z+1);
    for(;argv&&argv[n];n++){
        if(n==128)return E_INVAL; z=strlen(argv[n])+1; if(z>sizeof data-used)return E_NOSPC;
        av[n]=data+used; memcpy(av[n],argv[n],z); used+=z;
    }
    av[n]=0;
    for(int i=0;i<3;i++)if(io&&io->f[i])fds[i]=io->f[i]->fd;
    int pid=fork(); if(pid<0)return pid;
    if(!pid){
        if(setpgid(0,pgid)){printf("sh: setpgid: %s\n",strerror(E_SRCH));_exit(126);}
        for(int i=0;i<3;i++)if(fds[i]>=0&&dup2(fds[i],i)<0){printf("sh: dup2: %s\n",strerror(E_BADF));_exit(126);}
        for(int fd=3;fd<K_NFD;fd++)close(fd);
        int r=execv(file,av);printf("sh: %s: %s\n",file,strerror(r));_exit(126);
    }
    if(pgid>0)set_foreground(pgid); return pid;
}
static int spawn_argv(struct shell *sh, int argc, char **argv, struct iov *io, int pgid){
    char path[128], shp[20]; char *av[20]; int n = 0;
    const struct builtin *b = find_builtin(argv[0]); ptr_text(shp, sizeof shp, sh);
    if (b) { av[n++] = "sh"; av[n++] = "--builtin"; av[n++] = shp; for (int i = 0; i < argc && n < 19; i++) av[n++] = argv[i]; path[0] = 0; strlcpy(path, "/os/prog/sh", sizeof path); }
    else {
        int r = resolve(argv[0], path);
        if (r) { print_err("sh", argv[0], E_NOENT); sh->status = 127; return 0; }
        if (is_script(path)) { av[n++] = "sh"; av[n++] = "--script"; av[n++] = shp; av[n++] = path; for (int i = 1; i < argc && n < 19; i++) av[n++] = argv[i]; }
        else { int pid = fork_exec(path, argv, io, pgid); if (pid < 0) { print_err("sh", argv[0], pid); sh->status = 126; return 0; } return pid; }
    }
    av[n] = 0;
    int pid = fork_exec(path, av, io, pgid);
    if (pid < 0) { print_err("sh", argv[0], pid); sh->status = 126; return 0; }
    return pid;
}
static int wait_fg(struct shell *sh, int *pids, int n, int pgid, const char *title){
    (void)sh;(void)title; int st=0;
    term_set_fg(0,pgid);
    for(int i=0;i<n;i++) if(pids[i]) wait_status(pids[i],&st,0);
    term_set_fg(0,0); if(st==130)puts("^C\n"); return st;
}
static void job_add(struct shell *sh, int *pids, int n, int pgid, const char *text, struct prog *pg){
    for (int i = 0; i < 8; i++) if (!sh->jobs[i].used) {
        struct job *j = &sh->jobs[i]; memset(j, 0, sizeof *j); j->used = 1; j->id = ++sh->next_job; j->pgid = pgid;
        for (int k = 0; k < n && k < 8; k++) j->pids[j->npids++] = pids[k];
        strlcpy(j->text, text, sizeof j->text); j->pg = pg; if (pg) pg->refs++;
        printf("\x1b[90m[%d] %d\x1b[0m\n", j->id, pids[n - 1]); return;
    }
    puts("sh: too many background jobs\n");
}
static void jobs_reap(struct shell *sh){ (void)sh; }

static int run_node(struct shell *sh, struct node *n, struct prog *pg);
static int run_pipeline(struct shell *sh, struct node *p, int bg, struct prog *pg, const char *text);

static int expand_cmd(struct shell *sh, struct node *c, struct vec *av){
    expand_words(sh, c->words, av);
    if (av->n) {                                                   /* alias on the first word (one level) */
        const char *al = alias_get(sh, av->v[0]);
        if (al) {
            struct vec nv = {0}; char *copy = dupn(al, strlen(al)); char *s = copy;
            while (*s) { while (*s == ' ') s++; if (!*s) break; char *e = s; while (*e && *e != ' ') e++; vpush(&nv, dupn(s, e - s)); s = e; }
            free(copy);
            for (int i = 1; i < av->n; i++) { vpush(&nv, av->v[i]); av->v[i] = 0; }
            free(av->v[0]); free(av->v); *av = nv;
        }
    }
    return 0;
}
struct saved { char k[16], v[96]; int had; };
static int assign_temp(struct shell *sh, struct word *a, struct saved *sv){
    int n = 0;
    for (; a && n < 8; a = a->next, n++) {
        const char *eq = strchr(a->s, '='); size_t kl = eq - a->s; if (kl >= 16) kl = 15;
        memcpy(sv[n].k, a->s, kl); sv[n].k[kl] = 0;
        const char *old = env_get(sv[n].k); sv[n].had = old != 0; if (old) strlcpy(sv[n].v, old, 96);
        char *v = expand_one(sh, eq + 1); env_set(sh, sv[n].k, v); free(v);
    }
    return n;
}
static void assign_restore(struct shell *sh, struct saved *sv, int n){
    for (int i = 0; i < n; i++) { if (sv[i].had) env_set(sh, sv[i].k, sv[i].v); else env_unset(sh, sv[i].k); }
}

/* compound commands + their redirections, executed inside the shell process */
static int run_compound_inline(struct shell *sh, struct node *c, struct prog *pg){
    struct iov io = {{0}}; int save[3]={-1,-1,-1};
    if (apply_redirs(sh, c->redirs, &io)) { iov_release(&io); return 1; }
    for(int i=0;i<3;i++)if(io.f[i]){save[i]=fd_save(i);if(save[i]<0||dup2(io.f[i]->fd,i)<0){for(int j=0;j<i;j++)if(save[j]>=0)fd_restore(save[j],j);iov_release(&io);return 1;}}
    int st = 0;
    switch (c->type) {
    case N_IF: {
        st = run_node(sh, c->a, pg);
        if (st == 0) st = run_node(sh, c->b, pg); else if (c->c) st = run_node(sh, c->c, pg); else st = 0;
        break; }
    case N_WHILE:
        st = 0;
        for (;;) {
            int cs = run_node(sh, c->a, pg);
            if ((cs == 0) == (c->op != 0)) break;                  /* while: stop when cond fails; until: stop when it succeeds */
            st = run_node(sh, c->b, pg);
            if (loop_tick(sh)) { st = 130; break; }
        }
        break;
    case N_FOR: {
        struct vec items = {0}; expand_words(sh, c->words, &items); st = 0;
        for (int i = 0; i < items.n; i++) {
            env_set(sh, c->name, items.v[i]); st = run_node(sh, c->a, pg);
            if (loop_tick(sh)) { st = 130; break; }
        }
        vfree(&items); break; }
    case N_GROUP: st = run_node(sh, c->a, pg); break;
    }
    for(int i=0;i<3;i++)if(io.f[i]){fd_restore(save[i],i);fclose(io.f[i]);io.f[i]=0;}
    return st;
}

static int run_simple_inline(struct shell *sh, struct node *c, struct prog *pg, int bg, const char *text){
    (void)pg;
    struct vec av = {0}; struct saved sv[8]; int ns = 0;
    ns = assign_temp(sh, c->assign, sv);
    if (c->assign && !c->words && !c->redirs) return 0;          /* plain assignments stay set */
    expand_cmd(sh, c, &av);
    int st = 0;
    if (av.n == 0) { struct iov io = {{0}}; st = apply_redirs(sh, c->redirs, &io); iov_release(&io); vfree(&av); assign_restore(sh, sv, ns); return st; }
    struct iov io = {{0}};
    if (apply_redirs(sh, c->redirs, &io)) { iov_release(&io); vfree(&av); assign_restore(sh, sv, ns); return 1; }
    const struct builtin *b = find_builtin(av.v[0]);
    if (b && b->inl && !bg) {
        int save[3]={-1,-1,-1};
        for(int i=0;i<3;i++)if(io.f[i]){save[i]=fd_save(i);if(save[i]>=0)dup2(io.f[i]->fd,i);}
        st = b->fn(av.n, av.v);
        for(int i=0;i<3;i++)if(io.f[i]){if(save[i]>=0)fd_restore(save[i],i);fclose(io.f[i]);io.f[i]=0;}
        vfree(&av); assign_restore(sh, sv, ns); return st;
    }
    int pid = spawn_argv(sh, av.n, av.v, &io, 0);
    iov_release(&io);
    if (pid <= 0) { st = sh->status ? sh->status : 1; }
    else if (bg) { job_add(sh, &pid, 1, pid, text, pg); st = 0; }
    else st = wait_fg(sh, &pid, 1, pid, av.v[0]);
    vfree(&av); assign_restore(sh, sv, ns);
    return st;
}

static int sub_main(int argc,char **argv){
    if(argc<4)return 2; struct shell local=*(struct shell*)ptr_value(argv[2]);struct shell *sh=&local;active_shell=sh;
    struct node *n=(struct node*)ptr_value(argv[3]);int saved=sh->status;int st=run_node(sh,n,0);sh->status=saved;return st;
}
static int spawn_node(struct node *n,struct iov *io,int pgid){
    char shptr[20],nodeptr[20]; ptr_text(shptr,sizeof shptr,shell_current()); ptr_text(nodeptr,sizeof nodeptr,n);
    char *av[] = {"sh", "--node", shptr, nodeptr, 0};
    int pid = fork_exec("/os/prog/sh", av, io, pgid);
    if (pid < 0) { print_err("sh", "subshell", pid); return 0; }
    return pid;
}
static int run_pipeline(struct shell *sh, struct node *p, int bg, struct prog *pg, const char *text){
    int n = 0; for (struct node *c = p->a; c; c = c->next) n++;
    int st;
    if (n == 1) {
        struct node *c = p->a;
        if (c->type == N_CMD) st = run_simple_inline(sh, c, pg, bg, text);
        else if (bg) {                                          /* compound in background -> subshell process */
            struct iov io = {{0}}; int pid = 0;
            if (!apply_redirs(sh, c->redirs, &io)) pid = spawn_node(c, &io, 0);
            iov_release(&io);
            if (pid) job_add(sh, &pid, 1, pid, text, pg);
            st = 0;
        } else if (c->type == N_GROUP && c->sub) {             /* ( ... ) = real subshell process */
            struct iov io = {{0}}; int pid = 0;
            if (!apply_redirs(sh, c->redirs, &io)) pid = spawn_node(c, &io, 0);
            iov_release(&io);
            st = pid ? wait_fg(sh, &pid, 1, pid, "(sub)") : 1;
        } else st = run_compound_inline(sh, c, pg);
        return p->neg ? !st : st;
    }
    int pids[8], np = 0, pgid = 0;
    struct fobj *prev_r = 0;
    for (struct node *c = p->a; c && np < 8; c = c->next) {
        struct fobj *r = 0, *w = 0; int last = c->next == 0;
        if (!last && pipe_files(&r, &w)) { puts("sh: cannot create pipe\n"); break; }
        struct iov io = {{0}};
        io.f[0] = prev_r; io.f[1] = w; prev_r = r;               /* ownership moves into io */
        int pid = 0;
        if (c->type == N_CMD) {
            struct vec av = {0}; struct saved sv[8]; int ns = assign_temp(sh, c->assign, sv);
            expand_cmd(sh, c, &av);
            if (av.n && !apply_redirs(sh, c->redirs, &io)) pid = spawn_argv(sh, av.n, av.v, &io, pgid);
            vfree(&av); assign_restore(sh, sv, ns);
        } else if (!apply_redirs(sh, c->redirs, &io)) pid = spawn_node(c, &io, pgid);
        iov_release(&io);
        if (pid > 0) { if (!pgid) { pgid = pid; if(!bg)set_foreground(pgid); } pids[np++] = pid; }
    }
    if (prev_r) fclose(prev_r);
    if (!np) return 1;
    if (bg) { job_add(sh, pids, np, pgid, text, pg); st = 0; }
    else st = wait_fg(sh, pids, np, pgid, "pipe");
    return p->neg ? !st : st;
}

static int run_andor(struct shell *sh, struct node *ao, struct prog *pg, int force_fg){
    if (ao->bg && !force_fg) {
        if (!ao->a->next) return run_pipeline(sh, ao->a, 1, pg, sh->curtext);
        int pid = spawn_node(ao, 0, 0);
        if (pid) job_add(sh, &pid, 1, pid, sh->curtext, pg);
        return 0;
    }
    int st = 0;
    for (struct node *p = ao->a; p; p = p->next) {
        if (p->op == OP_AND && st != 0) continue;
        if (p->op == OP_OR && st == 0) continue;
        st = run_pipeline(sh, p, 0, pg, sh->curtext); sh->status = st;
    }
    return st;
}
static int run_list(struct shell *sh, struct node *l, struct prog *pg){
    int st = 0;
    for (struct node *ao = l->a; ao; ao = ao->next) { st = run_andor(sh, ao, pg, 0); sh->status = st; }
    return st;
}
static int run_node(struct shell *sh, struct node *n, struct prog *pg){
    switch (n->type) {
    case N_LIST: return run_list(sh, n, pg);
    case N_ANDOR: return run_andor(sh, n, pg, 1);
    case N_CMD: return run_simple_inline(sh, n, pg, 0, sh->curtext);
    default: return run_compound_inline(sh, n, pg);
    }
}
static int run_text(struct shell *sh, const char *text, int *incomplete){
    size_t len = strlen(text), cap = 8 * len + 4096;
    struct prog *pg = malloc(sizeof *pg); if (!pg) return 1;
    pg->ar.p = malloc(cap); pg->ar.n = 0; pg->ar.cap = cap; pg->refs = 1;
    if (!pg->ar.p) { free(pg); return 1; }
    struct node *root; const char *err = 0;
    int r = parse_program(text, &pg->ar, &root, &err), st = 0;
    if (incomplete) *incomplete = (r == 1);
    if (r == 1 && !incomplete) { puts("sh: syntax error: unexpected end of input\n"); st = 2; }
    else if (r < 0) { printf("\x1b[91msh: %s\x1b[0m\n", err); st = 2; }
    else if (r == 0) {
        char save[48]; strlcpy(save, sh->curtext, sizeof save);
        const char *nl = strchr(text, '\n'); size_t l = nl ? (size_t)(nl - text) : len; if (l > 47) l = 47;
        memcpy(sh->curtext, text, l); sh->curtext[l] = 0;
        st = run_list(sh, root, pg);
        strlcpy(sh->curtext, save, sizeof save);
    }
    prog_unref(pg);
    return st;
}
static int run_script(struct shell *sh, const char *abs, int argc, char **argv){
    struct fobj *f; int e = fopen(abs, O_RDONLY, &f);
    if (e) { print_err("source", abs, e); return 1; }
    struct vnode vn; if(vfs_stat(abs,&vn)){fclose(f);return 1;} uint32_t sz=vn.size; char *buf=malloc(sz+1);
    if (!buf) { fclose(f); return 1; }
    long n = fread(f, buf, sz); fclose(f); if (n < 0) n = 0; buf[n] = 0;
    int sargc = sh->argc; char **sargv = sh->argv; sh->argc = argc; sh->argv = argv;
    int st = run_text(sh, buf, 0);
    sh->argc = sargc; sh->argv = sargv; free(buf);
    return st;
}
static int run_argv(struct shell *sh, int argc, char **argv){
    const struct builtin *b = find_builtin(argv[0]);
    if (b) return b->fn(argc, argv);
    struct iov io = {{0}}; int pid = spawn_argv(sh, argc, argv, &io, 0);
    if (pid <= 0) return sh->status ? sh->status : 127;
    return wait_fg(sh, &pid, 1, pid, argv[0]);
}

/* ---------------- line editor ---------------- */
static void tw(struct shell *sh, const char *s, size_t n){ term_write(sh->term, s, n); }
static void tback(struct shell *sh, int n){ char b[64]; while (n > 0) { int k = n > 64 ? 64 : n; memset(b, '\b', k); tw(sh, b, k); n -= k; } }
static void tfill(struct shell *sh, char c, int n){ char b[64]; while (n > 0) { int k = n > 64 ? 64 : n; memset(b, c, k); tw(sh, b, k); n -= k; } }
/* cursor is at logical index oldcur; redraw whole buffer, blank `erase` trailing cells, park cursor at cur */
static void refresh(struct shell *sh, const char *buf, int len, int oldcur, int cur, int erase){
    tback(sh, oldcur); tw(sh, buf, len); tfill(sh, ' ', erase); tback(sh, len + erase - cur);
}
static void show_prompt(struct shell *sh){
    char b[220]; const char *color = sh->status ? "91" : "92";
    strlcpy(b, "\x1b[", sizeof b); append(b, sizeof b, color); append(b, sizeof b, "m[pebble\x1b[0m \x1b[96m");
    append(b, sizeof b, shell_current()->cwd); append(b, sizeof b, "\x1b["); append(b, sizeof b, color); append(b, sizeof b, "m]\x1b[93m $ \x1b[0m");
    tw(sh, b, strlen(b));
}
static void hist_add(struct shell *sh, const char *l){
    if (!*l || (sh->hist_n && !strcmp(sh->hist[(sh->hist_n - 1) % 16], l))) return;
    strlcpy(sh->hist[sh->hist_n % 16], l, 200); sh->hist_n++;
}

/* Tab completion: first word -> builtins/aliases/programs; later words -> paths */
static int complete(struct shell *sh, char *buf, int *len, int *curp, int max){
    if (*curp != *len) return 0;
    int ws = *len; while (ws > 0 && buf[ws - 1] != ' ') ws--;
    int first = 1; for (int i = 0; i < ws; i++) if (buf[i] != ' ') first = 0;
    char *word = buf + ws; int wl = *len - ws;
    char (*cand)[44] = malloc(64 * 44); int n = 0; if (!cand) return 0;
    char dirpart[128] = "", prefix[44]; const char *slash = 0;
    for (int i = 0; i < wl; i++) if (word[i] == '/') slash = word + i;
    if (first && !slash) {
        strlcpy(prefix, word, sizeof prefix);
        for (int i = 0; i < NB && n < 64; i++) if (!strncmp(builtins[i].name, prefix, wl)) strlcpy(cand[n++], builtins[i].name, 44);
        for (int i = 0; i < 16 && n < 64; i++) if (sh->alias[i].used && !strncmp(sh->alias[i].k, prefix, wl)) strlcpy(cand[n++], sh->alias[i].k, 44);
        struct kdirent d; const char *pp = env_get("PATH"); if (!pp) pp = "/os/prog";
        while (*pp) { char dir[64]; int l = 0; while (*pp && *pp != ':' && l < 63) dir[l++] = *pp++; dir[l] = 0; if (*pp == ':') pp++;
            for (int i = 0; vfs_readdir(dir, i, &d) == 0 && n < 64; i++) if (d.type == KT_FILE && !strncmp(d.name, prefix, wl)) strlcpy(cand[n++], d.name, 44); }
    } else {
        size_t dl = slash ? (size_t)(slash - word) + 1 : 0;
        memcpy(dirpart, word, dl); dirpart[dl] = 0; strlcpy(prefix, word + dl, sizeof prefix);
        char ab[128]; vfs_abspath(shell_current()->cwd, dl ? dirpart : ".", ab, sizeof ab);
        struct kdirent d; int pl = (int)strlen(prefix);
        for (int i = 0; vfs_readdir(ab, i, &d) == 0 && n < 64; i++) if (!strncmp(d.name, prefix, pl)) candidate(cand[n++], 44, d.name, d.type == KT_DIR);
    }
    int res = 0;
    if (n) {
        int common = (int)strlen(cand[0]);
        for (int i = 1; i < n; i++) { int k = 0; while (k < common && cand[i][k] == cand[0][k]) k++; common = k; }
        int pl = (int)strlen(prefix), oldlen = *len;
        if (n == 1 || common > pl) {
            char nw[200];
            strlcpy(nw, dirpart, sizeof nw); appendn(nw, sizeof nw, cand[0], common);
            if (n == 1 && cand[0][common - 1] != '/') append(nw, sizeof nw, " ");
            if (ws + (int)strlen(nw) < max) { strlcpy(word, nw, max - ws); *len = *curp = ws + (int)strlen(nw); res = 1; }
            refresh(sh, buf, *len, oldlen, *curp, 0);
        } else {
            out(sh, "\n");
            for (int i = 0; i < n; i++) { out(sh, cand[i]); out(sh, "  "); }
            out(sh, "\n"); show_prompt(sh); tw(sh, buf, *len); res = 2;
        }
    }
    free(cand); return res;
}

static int readline(struct shell *sh, char *buf, int max){      /* returns length, or -1 on Ctrl-C */
    int len = 0, cur_ = 0, hi = sh->hist_n; buf[0] = 0;
    for (;;) {
        int k = term_pop(sh->term, 1);
        if (k == '\n') { out(sh, "\n"); return len; }
        if (k == 3) { out(sh, "^C\n"); buf[0] = 0; return -1; }
        if (k == 12) { out(sh, "\x1b[2J\x1b[H"); show_prompt(sh); tw(sh, buf, len); tback(sh, len - cur_); }
        else if (k == '\b') {
            if (cur_ > 0) {
                memmove(buf + cur_ - 1, buf + cur_, len - cur_ + 1); cur_--; len--;
                if (cur_ == len) tw(sh, "\b \b", 3); else refresh(sh, buf, len, cur_ + 1, cur_, 1);
            }
        }
        else if (k == KEY_DEL) { if (cur_ < len) { memmove(buf + cur_, buf + cur_ + 1, len - cur_); len--; refresh(sh, buf, len, cur_, cur_, 1); } }
        else if (k == KEY_LEFT) { if (cur_ > 0) { cur_--; tback(sh, 1); } }
        else if (k == KEY_RIGHT) { if (cur_ < len) { tw(sh, buf + cur_, 1); cur_++; } }
        else if (k == KEY_HOME || k == 1) { tback(sh, cur_); cur_ = 0; }
        else if (k == KEY_END || k == 5) { tw(sh, buf + cur_, len - cur_); cur_ = len; }
        else if (k == 21) { int old = len, oc = cur_; len = cur_ = 0; buf[0] = 0; refresh(sh, buf, 0, oc, 0, old); }
        else if (k == KEY_UP || k == KEY_DOWN) {
            int old = len, oc = cur_, lo = sh->hist_n > 16 ? sh->hist_n - 16 : 0;
            if (k == KEY_UP && hi > lo) hi--; else if (k == KEY_DOWN && hi < sh->hist_n) hi++; else continue;
            if (hi == sh->hist_n) buf[0] = 0; else strlcpy(buf, sh->hist[hi % 16], max);
            len = cur_ = (int)strlen(buf); refresh(sh, buf, len, oc, cur_, old > len ? old - len : 0);
        }
        else if (k == '\t') { complete(sh, buf, &len, &cur_, max); }
        else if (k >= 32 && k < 127 && len < max - 1) {
            memmove(buf + cur_ + 1, buf + cur_, len - cur_ + 1); buf[cur_++] = (char)k; len++;
            if (cur_ == len) { char c = (char)k; tw(sh, &c, 1); } else refresh(sh, buf, len, cur_ - 1, cur_, 0);
        }
    }
}

static struct shell *shell_new(int term){
    struct shell *sh=calloc(1,sizeof *sh);if(!sh)return 0;sh->term=term;
    strlcpy(sh->cwd,getenv("PWD")?getenv("PWD"):"/",sizeof sh->cwd);
    env_set(sh,"PATH","/os/prog");env_set(sh,"HOME","/home");env_set(sh,"USER","root");return sh;
}
int main(int argc,char **argv){
    if(argc>1&&!strcmp(argv[1],"--builtin")){
        if(argc<4)return 2;struct shell local=*(struct shell*)ptr_value(argv[2]);active_shell=&local;return run_argv(&local,argc-3,argv+3);
    }
    if(argc>1&&!strcmp(argv[1],"--node"))return sub_main(argc,argv);
    if(argc>1&&!strcmp(argv[1],"--script")){
        if(argc<5)return 2;struct shell local=*(struct shell*)ptr_value(argv[2]);active_shell=&local;return run_script(&local,argv[3],argc-3,argv+3);
    }
    int term=argc>1?atoi_(argv[1]):0;struct shell *sh=shell_new(term);if(!sh)return 1;active_shell=sh;
    struct vnode vn;if(!vfs_stat("/etc/profile",&vn)){char *pa[]={"profile",0};run_script(sh,"/etc/profile",1,pa);}
    if(!vfs_stat("/etc/motd",&vn)&&term==0)b_cat(2,(char *[]){"cat","/etc/motd",0});
    char *acc=malloc(2048),*line=malloc(256);if(!acc||!line)return 1;
    for(;;){jobs_reap(sh);show_prompt(sh);int n=readline(sh,line,200);if(n<0){sh->status=130;continue;}if(!n)continue;hist_add(sh,line);strlcpy(acc,line,2048);
        for(;;){int inc=0;sh->status=run_text(sh,acc,&inc);if(!inc)break;tw(sh,"\x1b[93m> \x1b[0m",14);int m=readline(sh,line,200);if(m<0){sh->status=130;break;}if(strlen(acc)+m+2>=2048){out(sh,"sh: input too long\n");break;}strlcpy(acc+strlen(acc),"\n",2);strlcpy(acc+strlen(acc),line,2048-strlen(acc));}
    }
}
