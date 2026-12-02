#ifndef ULIB_H
#define ULIB_H
#include <kapi.h>
extern const struct kapi *k;
#define printf(...) k->printf(__VA_ARGS__)
#define puts(s) k->puts(s)
#define putchar(c) k->putc(c)
#define ESC "\x1b"
#define CLS ESC "[2J" ESC "[H"
int main(int argc, char **argv);
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
static inline void *memmove(void *d, const void *s, size_t n){ unsigned char *a = d; const unsigned char *b = s; if ((uintptr_t)a < (uintptr_t)b) while (n--) *a++ = *b++; else { a += n; b += n; while (n--) *--a = *--b; } return d; }
static inline int memcmp(const void *a, const void *b, size_t n){ const unsigned char *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return (int)*x - (int)*y; return 0; }
static inline size_t strlen(const char *s){ size_t n = 0; while (s[n]) n++; return n; }
static inline int strcmp(const char *a, const char *b){ while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
static inline int strncmp(const char *a, const char *b, size_t n){ for (; n; n--, a++, b++) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) break; } return 0; }
static inline char *strchr(const char *s, int c){ for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
static inline size_t strlcpy(char *d, const char *s, size_t n){ size_t len = strlen(s); if (n) { size_t count = len >= n ? n - 1 : len; memcpy(d, s, count); d[count] = 0; } return len; }
static inline int u_atoi(const char *s){ int n = 0, neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0'); return neg ? -n : n; }
static inline unsigned long u_atoul(const char *s, int base){
    unsigned long n = 0; if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (;; s++) { int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 99; if (d >= base) break; n = n * base + d; }
    return n;
}
static inline char *strstr(const char *h, const char *n){
    size_t nl = strlen(n); if (!nl) return (char *)h;
    for (; *h; h++) { size_t i = 0; while (i < nl && h[i] == n[i]) i++; if (i == nl) return (char *)h; if (!h[i]) return 0; }
    return 0;
}
/* read a whole file (or an fd to EOF) into a malloc'd, NUL-terminated buffer */
static inline char *u_readfd(int fd, size_t *len){
    size_t cap = 1024, n = 0; char *b = k->malloc(cap); if (!b) return 0;
    for (;;) {
        if (n + 512 >= cap) { cap *= 2; char *nb = k->realloc(b, cap); if (!nb) { k->free(b); return 0; } b = nb; }
        long r = k->read(fd, b + n, cap - n - 1); if (r <= 0) break; n += r;
    }
    b[n] = 0; if (len) *len = n; return b;
}
static inline char *u_slurp(const char *path, size_t *len){
    int fd = k->open(path, O_RDONLY); if (fd < 0) return 0;
    char *b = u_readfd(fd, len); k->close(fd); return b;
}
/* next whitespace separated token from *p; returns 0 at end */
static inline char *u_tok(char **p){
    char *s = *p; while (*s == ' ' || *s == '\t') s++; if (!*s || *s == '\n') { *p = s; return 0; }
    char *e = s; while (*e && *e != ' ' && *e != '\t' && *e != '\n') e++;
    if (*e) *e++ = 0; *p = e; return s;
}
static inline char *u_nextline(char **p){
    char *s = *p; if (!*s) return 0; char *e = s; while (*e && *e != '\n') e++;
    if (*e) *e++ = 0; *p = e; return s;
}
#endif
