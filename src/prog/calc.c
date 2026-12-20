#include "ulib.h"
static const char *p;
static int bad;
static long expr(void);
static void ws(void) {
    while (*p == ' ') p++;
}
static long atom(void) {
    ws();
    if (*p == '(') {
        p++;
        long v = expr();
        ws();
        if (*p == ')') p++;
        else bad = 1;
        return v;
    }
    if (*p == '-') {
        p++;
        return -atom();
    }
    long v = 0;
    int any = 0;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        for (;; p++, any = 1) {
            int d = *p >= '0' && *p <= '9'   ? *p - '0'
                    : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10
                    : *p >= 'A' && *p <= 'F' ? *p - 'A' + 10
                                             : -1;
            if (d < 0) break;
            v = v * 16 + d;
        }
    } else
        for (; *p >= '0' && *p <= '9'; p++, any = 1) v = v * 10 + (*p - '0');
    if (!any) bad = 1;
    return v;
}
static long term(void) {
    long v = atom();
    for (;;) {
        ws();
        char o = *p;
        if (o != '*' && o != '/' && o != '%') return v;
        p++;
        long r = atom();
        if (o == '*') v *= r;
        else if (!r) {
            bad = 2;
            return 0;
        } else v = o == '/' ? v / r : v % r;
    }
}
static long expr(void) {
    long v = term();
    for (;;) {
        ws();
        char o = *p;
        if (o != '+' && o != '-') return v;
        p++;
        long r = term();
        v = o == '+' ? v + r : v - r;
    }
}
int main(int argc, char **argv) {
    if (argc < 2) {
        die(1, "usage: calc \"(1+2)*0x10 - 7 % 4\"\n");
        return 1;
    }
    char buf[128];
    int n = 0;
    for (int i = 1; i < argc; i++)
        for (const char *s = argv[i]; *s && n < 126; s++) buf[n++] = *s;
    buf[n] = 0;
    p = buf;
    long v = expr();
    ws();
    if (bad == 2) {
        die(1, "calc: division by zero\n");
        return 1;
    }
    if (bad || *p) {
        die(2, "calc: syntax error\n");
        return 2;
    }
    printf("%ld (0x%lx)\n", v, v);
    return 0;
}
