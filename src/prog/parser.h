#ifndef PARSER_H
#define PARSER_H
#include "ulib.h"
/* Shell grammar (recursive descent -> AST):
 *   list     := andor { (';' | '&' | NEWLINE) andor }
 *   andor    := pipeline { ('&&' | '||') pipeline }
 *   pipeline := ['!'] command { '|' command }
 *   command  := simple | if | while | until | for | '{' list '}' | '(' list ')'   [redirections]
 *   simple   := { NAME=value } word { word | redirection }
 * Words stay RAW (quotes, $-expansions intact) and are expanded lazily at execution time. */
enum {
    N_LIST,  N_ANDOR,  N_PIPE,  N_CMD,  N_IF,  N_WHILE,  N_FOR,  N_GROUP
};
enum {
    OP_AND = 1, OP_OR = 2
};
enum {
    R_IN,  R_OUT,  R_APP,  R_DUP
};
struct word {
    const char *s;
    struct word *next;
};
struct redir {
    int fd, kind, dupfd;
    const char *target;
    struct redir *next;
};
struct node {
    int type, op, bg, neg, sub;
    struct node *a, *b, *c, *next;
    struct word *words, *assign;
    struct redir *redirs;
    const char *name;
};
struct arena {
    char *p;
    usize n, cap;
};
/* returns 0 = ok, 1 = incomplete (needs more input), -1 = error (*err set) */
int parse_program(const char *text, struct arena *ar, struct node **out, const char **err);
const char *parse_skip_paren(const char *p); /* p at '(' -> after matching ')' or NULL */
#endif
