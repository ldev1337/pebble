#include "kernel.h"
/* First-fit free list, address ordered, split on alloc, coalesce both ways on free. */
struct hblk { size_t size; struct hblk *prev, *next; u32 free, magic; };
#define HDR ((size_t)sizeof(struct hblk))
#define MAGIC 0xB10C4EADu
static struct hblk *head;

void heap_init(void *base, size_t size){
    head = base;
    *head = (struct hblk){ size - HDR, 0, 0, 1, MAGIC };
}
void *kmalloc(size_t n){
    n = (n + 15) & ~(size_t)15; if (!n) n = 16;
    for (struct hblk *b = head; b; b = b->next) {
        if (!b->free || b->size < n) continue;
        if (b->size >= n + HDR + 16) {
            struct hblk *r = (struct hblk *)((u8 *)(b + 1) + n);
            *r = (struct hblk){ b->size - n - HDR, b, b->next, 1, MAGIC };
            if (b->next) b->next->prev = r;
            b->next = r; b->size = n;
        }
        b->free = 0;
        return b + 1;
    }
    return 0;
}
void kfree(void *p){
    if (!p) return;
    struct hblk *b = (struct hblk *)p - 1;
    if (b->magic != MAGIC || b->free) { kprintf("heap: bad free %p\n", p); return; }
    b->free = 1;
    if (b->next && b->next->free) {
        b->size += HDR + b->next->size; b->next = b->next->next;
        if (b->next) b->next->prev = b;
    }
    if (b->prev && b->prev->free) {
        b->prev->size += HDR + b->size; b->prev->next = b->next;
        if (b->next) b->next->prev = b->prev;
    }
}
void *kcalloc(size_t n, size_t m){ void *p = kmalloc(n * m); if (p) memset(p, 0, n * m); return p; }
void *krealloc(void *p, size_t n){
    if (!p) return kmalloc(n);
    struct hblk *b = (struct hblk *)p - 1;
    if (b->size >= n) return p;
    void *q = kmalloc(n);
    if (!q) return 0;
    memcpy(q, p, b->size); kfree(p); return q;
}
void heap_stats(size_t *used, size_t *freeb, size_t *blocks){
    *used = *freeb = *blocks = 0;
    for (struct hblk *b = head; b; b = b->next) { if (b->free) *freeb += b->size; else *used += b->size; (*blocks)++; }
}
