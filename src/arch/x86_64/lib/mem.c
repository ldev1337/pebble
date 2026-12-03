#include <stddef.h>
#include <stdint.h>

void *memcpy(void *dest, const void *src, size_t n){
    void *result = dest;
    __asm__ volatile("cld; rep movsb"
                     : "+D"(dest), "+S"(src), "+c"(n)
                     :
                     : "memory", "cc");
    return result;
}

void *memmove(void *dest, const void *src, size_t n){
    void *result = dest;
    uintptr_t to = (uintptr_t)dest, from = (uintptr_t)src;
    if (to < from || to - from >= n) {
        __asm__ volatile("cld; rep movsb"
                         : "+D"(dest), "+S"(src), "+c"(n)
                         :
                         : "memory", "cc");
    } else {
        unsigned char *to_end = (unsigned char *)dest + n - 1;
        const unsigned char *from_end = (const unsigned char *)src + n - 1;
        __asm__ volatile("std; rep movsb; cld"
                         : "+D"(to_end), "+S"(from_end), "+c"(n)
                         :
                         : "memory", "cc");
    }
    return result;
}

void *memset(void *dest, int value, size_t n){
    void *result = dest;
    __asm__ volatile("cld; rep stosb"
                     : "+D"(dest), "+c"(n)
                     : "a"((unsigned char)value)
                     : "memory", "cc");
    return result;
}

int memcmp(const void *a, const void *b, size_t n){
    const unsigned char *left = a, *right = b;
    size_t remaining = n;
    __asm__ volatile("cld; repe cmpsb"
                     : "+S"(left), "+D"(right), "+c"(remaining)
                     :
                     : "memory", "cc");
    if (remaining == n) return 0;
    return (int)left[-1] - (int)right[-1];
}