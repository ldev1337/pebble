#include "kernel.h"

#define ALIGN 16UL
#define HDR 48UL
#define MAGIC 0xB10C4EADu
#define FREE 1u
#define NBINS 32

typedef struct hblk {
  size_t size, prev_size;
  struct hblk *next, *prev;
  u32 magic, flags;
  u64 pad;
} hblk;

typedef char chk_hdr[sizeof(hblk) == HDR ? 1 : -1];

static hblk *bins[NBINS];
static u32 binmap;
static u64 lo, hi;

static inline size_t up(size_t n) { return (n + 15) & ~15UL; }

static inline int bidx(size_t n) {
  int i = 63 - __builtin_clzll((u64)(n >> 4) | 1);
  return i < NBINS ? i : NBINS - 1;
}

static inline hblk *nxt(hblk *b) { return (hblk *)((u8 *)(b + 1) + b->size); }

static inline void sync_nxt(hblk *b) {
  hblk *n = nxt(b);
  if ((u64)n < hi) n->prev_size = b->size;
}

static inline int ok(hblk *b) {
  u64 a = (u64)b;
  return lo && a >= lo && a <= hi - HDR && !((a - lo) & 15) &&
         b->magic == MAGIC && b->size >= ALIGN && !(b->size & 15) &&
         b->size <= hi - a - HDR;
}

static inline hblk *hdr_of(void *p) {
  if (!p || (u64)p < lo + HDR) return 0;
  hblk *b = (hblk *)p - 1;
  return ok(b) && !(b->flags & FREE) ? b : 0;
}

static void ins(hblk *b) {
  int i = bidx(b->size);
  b->flags = FREE, b->prev = 0;
  if ((b->next = bins[i])) b->next->prev = b;
  bins[i] = b, binmap |= 1u << i;
}

static void rem(hblk *b) {
  int i = bidx(b->size);
  *(b->prev ? &b->prev->next : &bins[i]) = b->next;
  if (b->next) b->next->prev = b->prev;
  if (!bins[i]) binmap &= ~(1u << i);
  b->next = b->prev = 0, b->flags = 0;
}

static void split(hblk *b, size_t n) {
  if (b->size < n + HDR + ALIGN) return;
  hblk *r = (hblk *)((u8 *)(b + 1) + n);
  *r = (hblk){.size = b->size - n - HDR, .prev_size = n, .magic = MAGIC};
  b->size = n, sync_nxt(r), ins(r);
}

static int merge_nxt(hblk *b, size_t need) {
  hblk *n = nxt(b);
  if ((u64)n >= hi || !ok(n) || !(n->flags & FREE) || b->size + HDR + n->size < need)
    return 0;
  rem(n), b->size += HDR + n->size, sync_nxt(b);
  return 1;
}

void heap_init(void *base, size_t sz) {
  memset(bins, 0, sizeof(bins));
  binmap = lo = hi = 0;
  u64 raw = (u64)base;
  size_t skip = (size_t)(-raw & 15);
  if (sz > (u64)-1 - raw || skip >= sz) return;
  sz = (sz - skip) & ~15UL;
  if (sz < HDR + ALIGN) return;
  hblk *b = (hblk *)(lo = raw + skip);
  hi = lo + sz;
  *b = (hblk){.size = sz - HDR, .magic = MAGIC};
  ins(b);
}

void *kmalloc(size_t n) {
  if (!n || n > (size_t)-1 - 15) return 0;
  n = up(n);
  for (u32 m = binmap & (~0u << bidx(n)); m; m &= m - 1)
    for (hblk *b = bins[__builtin_ctz(m)]; b; b = b->next)
      if (b->size >= n)
        return rem(b), split(b, n), b + 1;
  return 0;
}

void kfree(void *p) {
  hblk *b = hdr_of(p);
  if (!b) return;
  b->flags = FREE, merge_nxt(b, 0);
  u64 a = (u64)b;
  if (b->prev_size && b->prev_size <= a - lo - HDR) {
    hblk *prev = (hblk *)(a - HDR - b->prev_size);
    if (ok(prev) && (prev->flags & FREE) && nxt(prev) == b)
      rem(prev), prev->size += HDR + b->size, sync_nxt(b = prev);
  }
  ins(b);
}

void *kcalloc(size_t n, size_t m) {
  if (m && n > (size_t)-1 / m) return 0;
  void *p = kmalloc(n *= m);
  return p ? memset(p, 0, n) : 0;
}

void *krealloc(void *p, size_t n) {
  if (!p) return kmalloc(n);
  if (!n) return kfree(p), (void *)0;
  hblk *b = hdr_of(p);
  if (!b || n > (size_t)-1 - 15) return 0;
  n = up(n);
  if (b->size >= n || merge_nxt(b, n)) return split(b, n), p;
  void *q = kmalloc(n);
  return q ? memcpy(q, p, b->size), kfree(p), q : 0;
}

void heap_stats(size_t *used, size_t *freeb, size_t *blocks) {
  *used = *freeb = *blocks = 0;
  for (u64 a = lo; a && a < hi; ++*blocks) {
    hblk *b = (hblk *)a;
    if (!ok(b)) break;
    *(b->flags & FREE ? freeb : used) += b->size, a += HDR + b->size;
  }
}
