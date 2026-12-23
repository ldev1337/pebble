#include "kernel.h"
static inline u64 div10_u64(u64 v) { return (u64)(((__uint128_t)v * 0xCCCCCCCCCCCCCCCDULL) >> 67); }
const char *kstrerror(int e) {
    static const struct {
        int e;
        const char *s;
    } t[] = {{E_NOENT, "no such file or directory"},
             {E_IO, "I/O error"},
             {E_NOEXEC, "exec format error"},
             {E_BADF, "bad file descriptor"},
             {E_NOMEM, "out of memory"},
             {E_BUSY, "device or resource busy"},
             {E_EXIST, "file exists"},
             {E_NOTDIR, "not a directory"},
             {E_ISDIR, "is a directory"},
             {E_INVAL, "invalid argument"},
             {E_NFILE, "too many open files"},
             {E_NOSPC, "no space left"},
             {E_ROFS, "read-only file system"},
             {E_PIPE, "broken pipe"},
             {E_NOTEMPTY, "directory not empty"},
             {E_SRCH, "no such process"},
             {E_EXDEV, "cross-device link"},
             {E_NAMETOOLONG, "file name too long"},
             {E_LOOP, "too many levels of symbolic links"}};
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++)
        if (t[i].e == e) return t[i].s;
    return "error";
}

int kvsnprintf(char *buf, usize n, const char *fmt, va_list ap) {
    usize o = 0;
#define PUT(c)                                                                                                                                                                                                                                                \
    do {                                                                                                                                                                                                                                                      \
        if (o + 1 < n) buf[o] = (c);                                                                                                                                                                                                                          \
        o++;                                                                                                                                                                                                                                                  \
    } while (0)
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            PUT(*fmt);
            continue;
        }
        fmt++;
        int left = 0, zero = 0, width = 0, prec = -1, lng = 0;
        for (;; fmt++) {
            if (*fmt == '-') left = 1;
            else if (*fmt == '0') zero = 1;
            else break;
        }
        if (*fmt == '*') {
            width = va_arg(ap, int);
            fmt++;
        } else
            while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') {
                prec = va_arg(ap, int);
                fmt++;
            } else
                while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        while (*fmt == 'l' || *fmt == 'z' || *fmt == 'h') {
            if (*fmt != 'h') lng++;
            fmt++;
        }
        char tmp[32];
        const char *s = tmp;
        int len = 0;
        char sign = 0;
        int pfx = 0;
        switch (*fmt) {
        case 'c':
            tmp[0] = (char)va_arg(ap, int);
            len = 1;
            break;
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            len = (int)strlen(s);
            if (prec >= 0 && len > prec) len = prec;
            break;
        case 'd':
        case 'i':
        case 'u':
        case 'x':
        case 'X':
        case 'p': {
            u64 v;
            int base = 10, up = (*fmt == 'X');
            if (*fmt == 'd' || *fmt == 'i') {
                long long sv = lng ? va_arg(ap, long long) : va_arg(ap, int);
                if (sv < 0) {
                    sign = '-';
                    v = (u64)(-sv);
                } else v = (u64)sv;
            } else if (*fmt == 'p') {
                v = (u64)(uptr)va_arg(ap, void *);
                base = 16;
                pfx = 1;
            } else {
                v = lng ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned int);
                if (*fmt != 'u') base = 16;
            }
            char r[24];
            int k = 0;
            if (base == 16) do {
                    r[k++] = (up ? "0123456789ABCDEF" : "0123456789abcdef")[v & 15];
                    v >>= 4;
                } while (v);
            else do {
                    u64 q = div10_u64(v);
                    r[k++] = '0' + (char)(v - q * 10);
                    v = q;
                } while (v);
            while (k) tmp[len++] = r[--k];
            break;
        }
        case '%':
            tmp[0] = '%';
            len = 1;
            break;
        default:
            PUT('%');
            if (*fmt) PUT(*fmt);
            else fmt--;
            continue;
        }
        int pad = width - len - (sign ? 1 : 0) - (pfx ? 2 : 0);
        if (pad < 0) pad = 0;
        if (!left && !zero)
            while (pad--) PUT(' ');
        if (sign) PUT(sign);
        if (pfx) {
            PUT('0');
            PUT('x');
        }
        if (!left && zero)
            while (pad--) PUT('0');
        for (int i = 0; i < len; i++) PUT(s[i]);
        if (left)
            while (pad--) PUT(' ');
    }
    if (n) buf[o < n ? o : n - 1] = 0;
    return (int)o;
#undef PUT
}
int ksnprintf(char *b, usize n, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    int r = kvsnprintf(b, n, f, ap);
    va_end(ap);
    return r;
}
int kprintf(const char *f, ...) {
    char b[512];
    va_list ap;
    va_start(ap, f);
    int r = kvsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    io_write(1, b, r);
    return r;
}

char klog_buf[8192];
unsigned klog_len;
void klog(const char *f, ...) {
    char b[256];
    va_list ap;
    va_start(ap, f);
    int n = kvsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    if (n >= (int)sizeof b) n = sizeof b - 1;
    if (klog_len + n >= sizeof klog_buf) { /* drop oldest half */
        unsigned h = sizeof klog_buf / 2;
        memmove(klog_buf, klog_buf + h, klog_len - h);
        klog_len -= h;
    }
    memcpy(klog_buf + klog_len, b, n);
    klog_len += n;
    term_write(0, b, n);
}