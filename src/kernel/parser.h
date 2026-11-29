#ifndef PARSER_H
#define PARSER_H
#include "kernel.h"
/* Two-stage command-line parser.
 *  1. parse_split : quote/escape/comment-aware split into segments at  ;  &&  ||
 *  2. parse_expand: per segment: quoting, \ escapes, $VAR ${VAR} $? expansion, ~, > >> redirection
 * Expansion is lazy (stage 2 runs right before a segment executes) so
 * `set X=1 ; echo $X` works on one line.                                          */
#define MAX_SEGS 16
#define MAX_ARGS 16
#define POOL 1024
enum { CN_END, CN_SEQ, CN_AND, CN_OR };
struct seg { const char *start; size_t len; int conn; };
struct cmd { int argc; char *argv[MAX_ARGS + 1]; const char *redir; int append; char pool[POOL]; };
int parse_split(const char *line, struct seg *segs, int max, const char **err);
int parse_expand(const struct seg *s, struct cmd *c, const char **err);
#endif
