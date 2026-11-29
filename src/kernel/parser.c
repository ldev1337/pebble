#include "parser.h"

static int is_sp(char c){ return c == ' ' || c == '\t'; }

int parse_split(const char *line, struct seg *segs, int max, const char **err){
    int n = 0; const char *p = line, *start = line, *cm = 0; char q = 0; int word_start = 1; int prev_conn = CN_SEQ;
    for (;; p++) {
        char c = *p;
        int conn = -1; size_t adv = 0;
        if (!c) conn = CN_END;
        else if (q == '\'') { if (c == '\'') q = 0; continue; }
        else if (q == '"') { if (c == '\\' && p[1]) p++; else if (c == '"') q = 0; continue; }
        else if (c == '\\') { if (p[1]) p++; word_start = 0; continue; }
        else if (c == '\'' || c == '"') { q = c; word_start = 0; continue; }
        else if (c == '#' && word_start) { cm = p; while (p[1]) p++; continue; }
        else if (c == ';') { conn = CN_SEQ; adv = 1; }
        else if (c == '&' && p[1] == '&') { conn = CN_AND; adv = 2; }
        else if (c == '|' && p[1] == '|') { conn = CN_OR; adv = 2; }
        else if (c == '&') { *err = "background jobs ('&') are not supported"; return -1; }
        else if (c == '|') { *err = "pipes are not supported (use > redirection)"; return -1; }
        else { word_start = is_sp(c); continue; }

        if (conn == CN_END && q) { *err = "unterminated quote"; return -1; }
        /* segment is [start, p) -- trimmed; '#' comments were skipped by advancing p */
        const char *e = cm ? cm : p; const char *s = start;   /* cut trailing # comment */
        while (s < e && is_sp(*s)) s++;
        while (e > s && is_sp(e[-1])) e--;
        if (s == e) {
            if (conn == CN_END) {
                if (prev_conn == CN_AND || prev_conn == CN_OR) { *err = "syntax error: command expected after operator"; return -1; }
                break;
            }
            *err = conn == CN_SEQ ? "syntax error near ';'" : conn == CN_AND ? "syntax error near '&&'" : "syntax error near '||'";
            return -1;
        }
        if (n == max) { *err = "too many commands on one line"; return -1; }
        segs[n++] = (struct seg){ s, (size_t)(e - s), conn };
        prev_conn = conn;
        if (conn == CN_END) break;
        p += adv - 1; start = p + 1; word_start = 1;
    }
    return n;
}

struct ex { struct cmd *c; char *w; char *end; int inword; int quoted_any; int redir_pending; int append; const char **err; };

static int emit(struct ex *x, char ch){
    if (x->w >= x->end - 1) { *x->err = "line too long"; return -1; }
    *x->w++ = ch; return 0;
}
static int finish(struct ex *x, char *start){
    if (!x->inword) return 0;
    if (emit(x, 0)) return -1;
    if (x->redir_pending) { x->c->redir = start; x->c->append = x->append; x->redir_pending = 0; }
    else {
        if (x->c->argc >= MAX_ARGS) { *x->err = "too many arguments"; return -1; }
        x->c->argv[x->c->argc++] = start;
    }
    x->inword = 0; return 0;
}
static int expand_var(struct ex *x, const char **pp){
    const char *p = *pp + 1; char name[24]; int l = 0;           /* p after '$' */
    if (*p == '?') { char b[12]; ksnprintf(b, sizeof b, "%d", shell_status); p++;
        for (char *t = b; *t; t++) { if (emit(x, *t)) return -1; }
        *pp = p - 1; return 0; }
    if (*p == '{') { p++; while (*p && *p != '}' && l < 23) name[l++] = *p++;
        if (*p != '}') { *x->err = "bad ${...} substitution"; return -1; } p++; }
    else { while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '_' || (l && *p >= '0' && *p <= '9')) { if (l < 23) name[l++] = *p; p++; } }
    if (!l) { *pp = *pp; return emit(x, '$'); }                  /* lone '$' stays literal */
    name[l] = 0;
    const char *v = env_get(name);
    for (; v && *v; v++) if (emit(x, *v)) return -1;
    *pp = p - 1; return 0;
}

int parse_expand(const struct seg *s, struct cmd *c, const char **err){
    struct ex x = { c, c->pool, c->pool + POOL, 0, 0, 0, 0, err };
    c->argc = 0; c->redir = 0; c->append = 0;
    char *wstart = x.w; char q = 0;
    const char *p = s->start, *end = s->start + s->len;
    for (; p < end; p++) {
        char ch = *p;
        if (q == '\'') { if (ch == '\'') q = 0; else if (emit(&x, ch)) return -1; continue; }
        if (q == '"') {
            if (ch == '"') q = 0;
            else if (ch == '\\' && p + 1 < end && (p[1] == '"' || p[1] == '\\' || p[1] == '$')) { if (emit(&x, *++p)) return -1; }
            else if (ch == '$') { if (expand_var(&x, &p)) return -1; }
            else if (emit(&x, ch)) return -1;
            continue;
        }
        if (is_sp(ch)) { if (finish(&x, wstart)) return -1; wstart = x.w; continue; }
        if (ch == '>' ) {
            if (finish(&x, wstart)) return -1;
            wstart = x.w;
            if (x.redir_pending || c->redir) { *err = "multiple redirections"; return -1; }
            x.append = (p + 1 < end && p[1] == '>'); if (x.append) p++;
            x.redir_pending = 1; continue;
        }
        if (ch == '<') { *err = "input redirection '<' is not supported"; return -1; }
        if (!x.inword) { wstart = x.w; x.inword = 1; }
        if (ch == '\'' || ch == '"') { q = ch; continue; }       /* quotes keep an (empty) word alive */
        if (ch == '\\') { if (p + 1 < end) { if (emit(&x, *++p)) return -1; } continue; }
        if (ch == '$') { if (expand_var(&x, &p)) return -1; continue; }
        if (ch == '~' && x.w == wstart && (p + 1 == end || p[1] == '/' || is_sp(p[1]))) {
            const char *h = env_get("HOME"); for (; h && *h; h++) if (emit(&x, *h)) return -1; continue; }
        if (emit(&x, ch)) return -1;
    }
    if (q) { *err = "unterminated quote"; return -1; }
    if (finish(&x, wstart)) return -1;
    if (x.redir_pending) { *err = "syntax error: missing redirect target"; return -1; }
    c->argv[c->argc] = 0;
    return 0;
}
