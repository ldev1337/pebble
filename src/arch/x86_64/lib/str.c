#include <stddef.h>

void *memcpy(void *restrict dest, const void *restrict src, size_t n);

size_t strlen(const char *s) {
    size_t len = (size_t)-1;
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

int strncmp(const char *a, const char *b, size_t n) {
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) break;
    }
    return 0;
}

char *strchr(const char *s, int c) {
    unsigned char target = (unsigned char)c;
    size_t len = strlen(s) + 1;
    __asm__ volatile(
        "cld; repne scasb"
        : "+D"(s), "+c"(len)
        : "a"(target)
        : "memory", "cc"
    );
    return ((unsigned char)s[-1] == target) ? (char *)(s - 1) : NULL;
}

size_t strlcpy(char *restrict d, const char *restrict s, size_t n) {
    size_t len = strlen(s);
    if (n) {
        size_t count = len >= n ? n - 1 : len;
        memcpy(d, s, count);
        d[count] = 0;
    }
    return len;
}
