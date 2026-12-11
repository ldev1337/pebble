#include <stddef.h>

void *memcpy(void *restrict dest, const void *restrict src, usize n);

usize strlen(const char *s) {
    usize len = (usize)-1;
    __asm__ volatile(
        "cld; repne scasb"
        : "+D"(s), "+c"(len)
        : "a"(0)
        : "memory", "cc"
    );
    return ~len - 1;
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, usize n) {
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) break;
    }
    return 0;
}

char *strchr(const char *s, int c) {
    unsigned char target = (unsigned char)c;
    usize len = strlen(s) + 1;
    __asm__ volatile(
        "cld; repne scasb"
        : "+D"(s), "+c"(len)
        : "a"(target)
        : "memory", "cc"
    );
    return ((unsigned char)s[-1] == target) ? (char *)(s - 1) : NULL;
}

usize strlcpy(char *restrict d, const char *restrict s, usize n) {
    usize len = strlen(s);
    if (n) {
        usize count = len >= n ? n - 1 : len;
        memcpy(d, s, count);
        d[count] = 0;
    }
    return len;
}
