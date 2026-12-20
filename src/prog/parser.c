#include "parser.h"
enum {
    T_EOF,  T_NL,  T_WORD,  T_OP
};
struct tok {
    int k;
    const char *s;
    int len;
    char op[3];
    int fdpre;
};
struct ps {
    const char *p;
    struct arena *ar;
    const char *err;
    int incomplete, oom;
    struct tok la;
    int have;
};

static void *ar_alloc(struct ps *ps, usize n) {
    struct arena *a = ps->ar;
    n = (n + 7) & ~(usize)7;
    if (a->n + n > a->cap) {
        ps->oom = 1;
        return 0;
    }
    void *r = a->p + a->n;
    a->n += n;
    memset(r, 0, n);
    return r;
}
static const char *ar_str(struct ps *ps, const char *s, int len) {
    char *d = ar_alloc(ps, len + 1);
    if (!d) return "";
    memcpy(d, s, len);
    d[len] = 0;
    return d;
}
static int is_op_char(char c) {
    return c == ';' || c == '&' || c == '|' || c == '(' || c == ')' || c == '<' || c == '>';
}

/* skip a balanced $( ... ) starting at '(' ; returns pointer after ')' or 0 if unterminated */
const char *parse_skip_paren(const char *p) {
    int d = 0;
    for (; *p; p++) {
        if (*p == '\\' && p[1]) {
            p++;
            continue;
        }
        if (*p == '\'') {
            p++;
            while (*p && *p != '\'') p++;
            if (!*p) return 0;
            continue;
        }
        if (*p == '"') {
            p++;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) p++;
                p++;
            }
            if (!*p) return 0;
            continue;
        }
        if (*p == '(') d++;
        else if (*p == ')' && --d == 0) return p + 1;
    }
    return 0;
}
static int scan_word(const char **pp) { /* 0 ok, 1 incomplete */
    const char *p = *pp;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && !is_op_char(*p)) {
        if (*p == '\\') {
            if (p[1]) p += 2;
            else p++;
            continue;
        }
        if (*p == '\'') {
            p++;
            while (*p && *p != '\'') p++;
            if (!*p) return 1;
            p++;
            continue;
        }
        if (*p == '"') {
            p++;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) {
                    p += 2;
                    continue;
                }
                if (*p == '$' && p[1] == '(') {
                    const char *e = parse_skip_paren(p + 1);
                    if (!e) return 1;
                    p = e;
                    continue;
                }
                p++;
            }
            if (!*p) return 1;
            p++;
            continue;
        }
        if (*p == '$' && p[1] == '(') {
            const char *e = parse_skip_paren(p + 1);
            if (!e) return 1;
            p = e;
            continue;
        }
        if (*p == '$' && p[1] == '{') {
            while (*p && *p != '}') p++;
            if (!*p) return 1;
            p++;
            continue;
        }
        if (*p == '`') {
            p++;
            while (*p && *p != '`') p++;
            if (!*p) return 1;
            p++;
            continue;
        }
        p++;
    }
    *pp = p;
    return 0;
}
static void lex(struct ps *ps, struct tok *t) {
    const char *p = ps->p;
    memset(t, 0, sizeof *t);
    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\\' && p[1] == '\n') {
            p += 2;
            continue;
        }
        if (*p == '#') {
            while (*p && *p != '\n') p++;
            continue;
        }
        break;
    }
    t->fdpre = -1;
    if (!*p) {
        t->k = T_EOF;
        ps->p = p;
        return;
    }
    if (*p == '\n') {
        t->k = T_NL;
        ps->p = p + 1;
        return;
    }
    const char *start = p;
    if (!is_op_char(*p)) {
        if (scan_word(&p)) {
            ps->incomplete = 1;
            t->k = T_EOF;
            ps->p = p;
            return;
        }
        int digits = 1;
        for (const char *q = start; q < p; q++)
            if (*q < '0' || *q > '9') digits = 0;
        if (!(digits && (*p == '<' || *p == '>'))) {
            t->k = T_WORD;
            t->s = start;
            t->len = (int)(p - start);
            ps->p = p;
            return;
        }
        t->fdpre = 0;
        for (const char *q = start; q < p; q++) t->fdpre = t->fdpre * 10 + (*q - '0');
    }
    t->k = T_OP;
    t->op[0] = *p++;
    if ((t->op[0] == '&' && *p == '&') || (t->op[0] == '|' && *p == '|') ||
        (t->op[0] == '>' && (*p == '>' || *p == '&')) || (t->op[0] == '<' && *p == '&'))
        t->op[1] = *p++;
    ps->p = p;
}
static struct tok *peek(struct ps *ps) {
    if (!ps->have) {
        lex(ps, &ps->la);
        ps->have = 1;
    }
    return &ps->la;
}
static void eat(struct ps *ps) { ps->have = 0; }
static int is_op(struct tok *t, const char *o) { return t->k == T_OP && !strcmp(t->op, o); }
static int is_kw(struct tok *t, const char *w) {
    return t->k == T_WORD && (int)strlen(w) == t->len && !memcmp(t->s, w, t->len);
}
static int is_term(struct tok *t) {
    return is_kw(t, "then") || is_kw(t, "elif") || is_kw(t, "else") || is_kw(t, "fi") || is_kw(t, "do") ||
           is_kw(t, "done") || is_kw(t, "}") || is_op(t, ")");
}
static struct node *fail(struct ps *ps, const char *m) {
    if (!ps->err) ps->err = m;
    return 0;
}
static struct node *need_more(struct ps *ps) {
    ps->incomplete = 1;
    return 0;
}
static void skip_nl(struct ps *ps) {
    while (peek(ps)->k == T_NL) eat(ps);
}

static struct node *parse_list(struct ps *ps);
static struct node *mk(struct ps *ps, int type) {
    struct node *n = ar_alloc(ps, sizeof *n);
    if (n) n->type = type;
    return n;
}

static int expect_kw(struct ps *ps, const char *w) {
    skip_nl(ps);
    struct tok *t = peek(ps);
    if (t->k == T_EOF) {
        ps->incomplete = 1;
        return 0;
    }
    if (!is_kw(t, w)) {
        ps->err = "syntax error: unexpected token";
        return 0;
    }
    eat(ps);
    return 1;
}
static int parse_redir(struct ps *ps, struct node *n) { /* after seeing a redirection operator */
    struct tok *t = peek(ps);
    struct redir *r = ar_alloc(ps, sizeof *r);
    if (!r) return 0;
    char c0 = t->op[0], c1 = t->op[1];
    r->fd = t->fdpre >= 0 ? t->fdpre : (c0 == '<' ? 0 : 1);
    r->kind = c0 == '<' ? (c1 == '&' ? R_DUP : R_IN) : c1 == '>' ? R_APP : c1 == '&' ? R_DUP : R_OUT;
    eat(ps);
    t = peek(ps);
    if (t->k != T_WORD) {
        if (t->k == T_EOF && !ps->incomplete) ps->err = "syntax error: missing redirection target";
        else if (t->k == T_EOF) ps->incomplete = 1;
        else ps->err = "syntax error: missing redirection target";
        return 0;
    }
    r->target = ar_str(ps, t->s, t->len);
    eat(ps);
    if (r->kind == R_DUP) r->dupfd = (r->target[0] >= '0' && r->target[0] <= '9') ? r->target[0] - '0' : -1;
    struct redir **pp = &n->redirs;
    while (*pp) pp = &(*pp)->next;
    *pp = r;
    return 1;
}
static void trailing_redirs(struct ps *ps, struct node *n) {
    for (;;) {
        struct tok *t = peek(ps);
        if (t->k == T_OP && (t->op[0] == '<' || t->op[0] == '>')) {
            if (!parse_redir(ps, n)) return;
        } else if (t->k == T_OP && t->fdpre >= 0) {
            if (!parse_redir(ps, n)) return;
        } else return;
    }
}
static int is_assign(const char *s, int len) {
    int i = 0;
    if (!(s[0] == '_' || (s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z'))) return 0;
    for (; i < len && (s[i] == '_' || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') ||
                       (s[i] >= '0' && s[i] <= '9'));
         i++);
    return i < len && s[i] == '=';
}
static struct node *parse_simple(struct ps *ps) {
    struct node *n = mk(ps, N_CMD);
    if (!n) return 0;
    struct word **wp = &n->words, **ap = &n->assign;
    for (;;) {
        struct tok *t = peek(ps);
        if (t->k == T_WORD) {
            struct word *w = ar_alloc(ps, sizeof *w);
            if (!w) return 0;
            w->s = ar_str(ps, t->s, t->len);
            if (!n->words && is_assign(t->s, t->len)) {
                *ap = w;
                ap = &w->next;
            } else {
                *wp = w;
                wp = &w->next;
            }
            eat(ps);
        } else if (t->k == T_OP && (t->op[0] == '<' || t->op[0] == '>' || t->fdpre >= 0)) {
            if (!parse_redir(ps, n)) return 0;
        } else break;
    }
    if (!n->words && !n->assign && !n->redirs) return fail(ps, "syntax error: unexpected token");
    return n;
}
static struct node *parse_command(struct ps *ps) {
    struct tok *t = peek(ps);
    if (t->k == T_EOF) return need_more(ps);
    struct node *n;
    if (is_kw(t, "if")) {
        eat(ps);
        n = mk(ps, N_IF);
        if (!n) return 0;
        n->a = parse_list(ps);
        if (!n->a) return 0;
        if (!expect_kw(ps, "then")) return 0;
        n->b = parse_list(ps);
        if (!n->b) return 0;
        struct node *tail = n;
        for (;;) {
            skip_nl(ps);
            t = peek(ps);
            if (is_kw(t, "elif")) {
                eat(ps);
                struct node *e = mk(ps, N_IF);
                if (!e) return 0;
                e->a = parse_list(ps);
                if (!e->a) return 0;
                if (!expect_kw(ps, "then")) return 0;
                e->b = parse_list(ps);
                if (!e->b) return 0;
                tail->c = e;
                tail = e;
            } else if (is_kw(t, "else")) {
                eat(ps);
                tail->c = parse_list(ps);
                if (!tail->c) return 0;
                if (!expect_kw(ps, "fi")) return 0;
                break;
            } else {
                if (!expect_kw(ps, "fi")) return 0;
                break;
            }
        }
    } else if (is_kw(t, "while") || is_kw(t, "until")) {
        int until = is_kw(t, "until");
        eat(ps);
        n = mk(ps, N_WHILE);
        if (!n) return 0;
        n->op = until;
        n->a = parse_list(ps);
        if (!n->a) return 0;
        if (!expect_kw(ps, "do")) return 0;
        n->b = parse_list(ps);
        if (!n->b) return 0;
        if (!expect_kw(ps, "done")) return 0;
    } else if (is_kw(t, "for")) {
        eat(ps);
        n = mk(ps, N_FOR);
        if (!n) return 0;
        t = peek(ps);
        if (t->k == T_EOF) return need_more(ps);
        if (t->k != T_WORD) return fail(ps, "syntax error: for NAME in ...");
        n->name = ar_str(ps, t->s, t->len);
        eat(ps);
        if (!expect_kw(ps, "in")) return 0;
        struct word **wp = &n->words;
        for (;;) {
            t = peek(ps);
            if (t->k != T_WORD) break;
            struct word *w = ar_alloc(ps, sizeof *w);
            if (!w) return 0;
            w->s = ar_str(ps, t->s, t->len);
            *wp = w;
            wp = &w->next;
            eat(ps);
        }
        t = peek(ps);
        if (t->k == T_OP && !strcmp(t->op, ";")) eat(ps);
        if (!expect_kw(ps, "do")) return 0;
        n->a = parse_list(ps);
        if (!n->a) return 0;
        if (!expect_kw(ps, "done")) return 0;
    } else if (is_kw(t, "{")) {
        eat(ps);
        n = mk(ps, N_GROUP);
        if (!n) return 0;
        n->a = parse_list(ps);
        if (!n->a) return 0;
        if (!expect_kw(ps, "}")) return 0;
    } else if (is_op(t, "(")) {
        eat(ps);
        n = mk(ps, N_GROUP);
        if (!n) return 0;
        n->sub = 1;
        n->a = parse_list(ps);
        if (!n->a) return 0;
        skip_nl(ps);
        t = peek(ps);
        if (t->k == T_EOF) return need_more(ps);
        if (!is_op(t, ")")) return fail(ps, "syntax error: expected ')'");
        eat(ps);
    } else {
        if (is_term(t) || (t->k == T_OP && !(t->op[0] == '<' || t->op[0] == '>' || t->fdpre >= 0)))
            return fail(ps, "syntax error: unexpected token");
        return parse_simple(ps);
    }
    trailing_redirs(ps, n);
    return ps->err || ps->incomplete ? 0 : n;
}
static struct node *parse_pipeline(struct ps *ps) {
    struct node *p = mk(ps, N_PIPE);
    if (!p) return 0;
    struct tok *t = peek(ps);
    if (is_kw(t, "!")) {
        p->neg = 1;
        eat(ps);
    }
    struct node **tail = &p->a;
    for (;;) {
        struct node *c = parse_command(ps);
        if (!c) return 0;
        *tail = c;
        tail = &c->next;
        t = peek(ps);
        if (is_op(t, "|")) {
            eat(ps);
            skip_nl(ps);
            if (peek(ps)->k == T_EOF) return need_more(ps);
            continue;
        }
        break;
    }
    return p;
}
static struct node *parse_andor(struct ps *ps) {
    struct node *ao = mk(ps, N_ANDOR);
    if (!ao) return 0;
    struct node **tail = &ao->a;
    int op = 0;
    for (;;) {
        struct node *p = parse_pipeline(ps);
        if (!p) return 0;
        p->op = op;
        *tail = p;
        tail = &p->next;
        struct tok *t = peek(ps);
        if (is_op(t, "&&") || is_op(t, "||")) {
            op = t->op[0] == '&' ? OP_AND : OP_OR;
            eat(ps);
            skip_nl(ps);
            if (peek(ps)->k == T_EOF) return need_more(ps);
            continue;
        }
        break;
    }
    return ao;
}
static struct node *parse_list(struct ps *ps) {
    struct node *l = mk(ps, N_LIST);
    if (!l) return 0;
    struct node **tail = &l->a;
    for (;;) {
        while (peek(ps)->k == T_NL || is_op(peek(ps), ";")) eat(ps);
        struct tok *t = peek(ps);
        if (t->k == T_EOF || is_term(t)) break;
        struct node *ao = parse_andor(ps);
        if (!ao) return 0;
        *tail = ao;
        tail = &ao->next;
        t = peek(ps);
        if (is_op(t, "&")) {
            ao->bg = 1;
            eat(ps);
        } else if (is_op(t, ";") || t->k == T_NL) eat(ps);
        else if (t->k != T_EOF && !is_term(t)) return fail(ps, "syntax error: unexpected token");
    }
    if (ps->incomplete) return 0;
    return l;
}
int parse_program(const char *text, struct arena *ar, struct node **out, const char **err) {
    struct ps ps;
    memset(&ps, 0, sizeof ps);
    ps.p = text;
    ps.ar = ar;
    *out = 0;
    struct node *l = parse_list(&ps);
    if (ps.oom) {
        *err = "command too large";
        return -1;
    }
    if (ps.incomplete) return 1;
    if (!l) {
        *err = ps.err ? ps.err : "syntax error";
        return -1;
    }
    struct tok *t = peek(&ps);
    if (ps.incomplete) return 1;
    if (t->k != T_EOF) {
        *err = "syntax error: unexpected token";
        return -1;
    }
    *out = l;
    return 0;
}
