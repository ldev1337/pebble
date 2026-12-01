#include "kernel.h"

void *memcpy(void *d, const void *s, size_t n){
    void *r = d;
    uint8_t *to = d; const uint8_t *from = s;
    while (n--) *to++ = *from++;
    return r;
}
void *memmove(void *d, const void *s, size_t n){
    uint8_t *a = d; const uint8_t *b = s;
    if (a == b || !n) return d;
    if (a < b) { while (n--) *a++ = *b++; }
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
void *memset(void *d, int c, size_t n){
    void *r = d;
    uint8_t *to = d;
    while (n--) *to++ = (uint8_t)c;
    return r;
}
int memcmp(const void *a, const void *b, size_t n){
    const uint8_t *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
size_t strlen(const char *s){ size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b){
    while (*a && *a == *b) { a++; b++; }
    return (uint8_t)*a - (uint8_t)*b;
}
int strncmp(const char *a, const char *b, size_t n){
    for (; n; n--, a++, b++) { if (*a != *b) return (uint8_t)*a - (uint8_t)*b; if (!*a) break; }
    return 0;
}
char *strchr(const char *s, int c){
    for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; }
}
size_t strlcpy(char *d, const char *s, size_t n){
    size_t l = strlen(s);
    if (n) { size_t c = l >= n ? n - 1 : l; memcpy(d, s, c); d[c] = 0; }
    return l;
}

const char *kstrerror(int e){
    switch (e) {
    case E_NOENT: return "no such file or directory";
    case E_IO: return "I/O error";
    case E_NOEXEC: return "exec format error";
    case E_BADF: return "bad file descriptor";
    case E_NOMEM: return "out of memory";
    case E_EXIST: return "file exists";
    case E_NOTDIR: return "not a directory";
    case E_ISDIR: return "is a directory";
    case E_INVAL: return "invalid argument";
    case E_NFILE: return "too many open files";
    case E_NOSPC: return "no space left";
    case E_ROFS: return "read-only file system";
    case E_PIPE: return "broken pipe";
    case E_NOTEMPTY: return "directory not empty";
    case E_SRCH: return "no such process";
    default: return "error";
    }
}

int kvsnprintf(char *buf, size_t n, const char *fmt, va_list ap){
    size_t o = 0;
#define PUT(c) do { if (o + 1 < n) buf[o] = (c); o++; } while (0)
    for (; *fmt; fmt++) {
        if (*fmt != '%') { PUT(*fmt); continue; }
        fmt++;
        int left = 0, zero = 0, width = 0, prec = -1, lng = 0;
        for (;; fmt++) { if (*fmt == '-') left = 1; else if (*fmt == '0') zero = 1; else break; }
        if (*fmt == '*') { width = va_arg(ap, int); fmt++; }
        else while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            fmt++; prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
            else while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        while (*fmt == 'l' || *fmt == 'z' || *fmt == 'h') { if (*fmt != 'h') lng++; fmt++; }
        char tmp[32]; const char *s = tmp; int len = 0; char sign = 0; int pfx = 0;
        switch (*fmt) {
        case 'c': tmp[0] = (char)va_arg(ap, int); len = 1; break;
        case 's': s = va_arg(ap, const char *); if (!s) s = "(null)";
                  len = (int)strlen(s); if (prec >= 0 && len > prec) len = prec; break;
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'p': {
            u64 v; int base = 10, up = (*fmt == 'X');
            if (*fmt == 'd' || *fmt == 'i') {
                long long sv = lng ? va_arg(ap, long long) : va_arg(ap, int);
                if (sv < 0) { sign = '-'; v = (u64)(-sv); } else v = (u64)sv;
            } else if (*fmt == 'p') { v = (u64)(uintptr_t)va_arg(ap, void *); base = 16; pfx = 1; }
            else {
                v = lng ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned int);
                if (*fmt != 'u') base = 16;
            }
            char r[24]; int k = 0;
            do { int dg = (int)(v % base); r[k++] = dg < 10 ? '0' + dg : (up ? 'A' : 'a') + dg - 10; v /= base; } while (v);
            while (k) tmp[len++] = r[--k];
            break; }
        case '%': tmp[0] = '%'; len = 1; break;
        default: PUT('%'); if (*fmt) PUT(*fmt); else fmt--; continue;
        }
        int pad = width - len - (sign ? 1 : 0) - (pfx ? 2 : 0); if (pad < 0) pad = 0;
        if (!left && !zero) while (pad--) PUT(' ');
        if (sign) PUT(sign);
        if (pfx) { PUT('0'); PUT('x'); }
        if (!left && zero) while (pad--) PUT('0');
        for (int i = 0; i < len; i++) PUT(s[i]);
        if (left) while (pad--) PUT(' ');
    }
    if (n) buf[o < n ? o : n - 1] = 0;
    return (int)o;
#undef PUT
}
int ksnprintf(char *b, size_t n, const char *f, ...){
    va_list ap; va_start(ap, f); int r = kvsnprintf(b, n, f, ap); va_end(ap); return r;
}
int kprintf(const char *f, ...){
    char b[512]; va_list ap; va_start(ap, f);
    int r = kvsnprintf(b, sizeof b, f, ap); va_end(ap);
    kputs(b); return r;
}

char klog_buf[8192]; unsigned klog_len;
void klog(const char *f, ...){
    char b[256]; va_list ap; va_start(ap, f);
    int n = kvsnprintf(b, sizeof b, f, ap); va_end(ap);
    if (n >= (int)sizeof b) n = sizeof b - 1;
    if (klog_len + n >= sizeof klog_buf) {                 /* drop oldest half */
        unsigned h = sizeof klog_buf / 2;
        memmove(klog_buf, klog_buf + h, klog_len - h); klog_len -= h;
    }
    memcpy(klog_buf + klog_len, b, n); klog_len += n;
    term_write(0, b, n);
}
