#include <stddef.h>
#include <stdint.h>
#define used __attribute__((used))

used void *memcpy(void *dest, const void *src, usize n){
    void *result = dest;
    __asm__ volatile("cld; rep movsb"
                     : "+D"(dest), "+S"(src), "+c"(n)
                     :
                     : "memory", "cc");
    return result;
}

used void *memmove(void *dest, const void *src, usize n){
    void *result = dest;
    uptr to = (uptr)dest, from = (uptr)src;
    if (to < from || to - from >= n) {
        __asm__ volatile("cld; rep movsb"
                         : "+D"(dest), "+S"(src), "+c"(n)
                         :
                         : "memory", "cc");
    } else {
        u8 *to_end = (u8 *)dest + n - 1;
        const u8 *from_end = (const u8 *)src + n - 1;
        __asm__ volatile("std; rep movsb; cld"
                         : "+D"(to_end), "+S"(from_end), "+c"(n)
                         :
                         : "memory", "cc");
    }
    return result;
}

used void *memset(void *dest, i32 value, usize n){
    void *result = dest;
    __asm__ volatile("cld; rep stosb"
                     : "+D"(dest), "+c"(n)
                     : "a"((u8)value)
                     : "memory", "cc");
    return result;
}

used i32 memcmp(const void *a, const void *b, usize n){
    const u8 *left = a, *right = b;
    usize remaining = n;
    __asm__ volatile("cld; repe cmpsb"
                     : "+S"(left), "+D"(right), "+c"(remaining)
                     :
                     : "memory", "cc");
    if (remaining == n) return 0;
    return (i32)left[-1] - (i32)right[-1];
}