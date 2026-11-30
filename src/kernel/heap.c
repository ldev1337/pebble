#include "kernel.h"

#define ALIGN 16UL
#define HDR 48UL
#define MAGIC 0xB10C4EADu
#define FREE 1u
#define NBINS 32

struct hblk {
  size_t size, prev_size;
  struct hblk *next, *prev;
  u32 magic, flags;
  u64 pad;
};

typedef char chk_hdr[sizeof(struct hblk) == HDR ? 1 : -1];

static struct hblk *bins[NBINS];
static u32 binmap;
static u64 heap_lo, heap_hi;

static inline size_t align_up(size_t n) { return (n + ALIGN - 1) & ~(ALIGN - 1); }

static inline int bin_idx(size_t n) {
  int i = 63 - __builtin_clzll((u64)(n >> 4) | 1);
  return i < NBINS ? i : NBINS - 1;
}

static inline struct hblk *next_blk(struct hblk *b) {
  return (struct hblk *)((u8 *)(b + 1) + b->size);
}

static inline void sync_next(struct hblk *b) {
  struct hblk *n = next_blk(b);
  if ((u64)n < heap_hi)
    n->prev_size = b->size;
}

static inline int valid_blk(struct hblk *b) {
  u64 a = (u64)b;
  return heap_lo && a >= heap_lo && a <= heap_hi - HDR && !((a - heap_lo) & 15) &&
         b->magic == MAGIC && b->size >= ALIGN && !(b->size & 15) &&
         b->size <= heap_hi - a - HDR;
}

static void ins_free(struct hblk *b) {
  int i = bin_idx(b->size);
  b->flags = FREE;
  b->prev = 0;
  if ((b->next = bins[i]))
    b->next->prev = b;
  bins[i] = b;
  binmap |= 1u << i;
}

static void rem_free(struct hblk *b) {
  int i = bin_idx(b->size);
  *(b->prev ? &b->prev->next : &bins[i]) = b->next;
  if (b->next)
    b->next->prev = b->prev;
  if (!bins[i])
    binmap &= ~(1u << i);
  b->next = b->prev = 0;
  b->flags = 0;
}

static struct hblk *find_free(size_t n) {
  for (u32 m = binmap & (~0u << bin_idx(n)); m; m &= m - 1)
    for (struct hblk *b = bins[__builtin_ctz(m)]; b; b = b->next)
      if (b->size >= n)
        return b;
  return 0;
}

static void split_blk(struct hblk *b, size_t n) {
  if (b->size < n + HDR + ALIGN)
    return;
  struct hblk *r = (struct hblk *)((u8 *)(b + 1) + n);
  *r = (struct hblk){.size = b->size - n - HDR, .prev_size = n, .magic = MAGIC};
  b->size = n;
  sync_next(r);
  ins_free(r);
}

static int merge_next(struct hblk *b, size_t need) {
  struct hblk *n = next_blk(b);
  if ((u64)n >= heap_hi || !valid_blk(n) || !(n->flags & FREE) || b->size + HDR + n->size < need)
    return 0;
  rem_free(n);
  b->size += HDR + n->size;
  sync_next(b);
  return 1;
}

void heap_init(void *base, size_t size) {
  memset(bins, 0, sizeof(bins));
  binmap = 0;
  heap_lo = heap_hi = 0;

  u64 raw = (u64)base;
  size_t skip = (size_t)(-raw & 15);
  if (size > (u64)-1 - raw || skip >= size)
    return;

  size = (size - skip) & ~(size_t)15;
  if (size < HDR + ALIGN)
    return;

  heap_lo = raw + skip;
  heap_hi = heap_lo + size;

  struct hblk *b = (struct hblk *)heap_lo;
  *b = (struct hblk){.size = size - HDR, .magic = MAGIC};
  ins_free(b);
}

void *kmalloc(size_t n) {
  if (!n || n > (size_t)-1 - 15)
    return 0;
  struct hblk *b = find_free(n = align_up(n));
  if (!b)
    return 0;
  rem_free(b);
  split_blk(b, n);
  return b + 1;
}

void kfree(void *p) {
  if (!p || (u64)p < heap_lo + HDR)
    return;

  struct hblk *b = (struct hblk *)p - 1;
  if (!valid_blk(b) || (b->flags & FREE))
    return;

  b->flags = FREE;
  merge_next(b, 0);

  u64 ba = (u64)b;
  if (b->prev_size && b->prev_size <= ba - heap_lo - HDR) {
    struct hblk *prev = (struct hblk *)(ba - HDR - b->prev_size);
    if (valid_blk(prev) && (prev->flags & FREE) && next_blk(prev) == b) {
      rem_free(prev);
      prev->size += HDR + b->size;
      sync_next(b = prev);
    }
  }
  ins_free(b);
}

void *kcalloc(size_t n, size_t m) {
  if (m && n > (size_t)-1 / m)
    return 0;
  void *p = kmalloc(n *= m);
  return p ? memset(p, 0, n) : 0;
}

void *krealloc(void *p, size_t n) {
  if (!p)
    return kmalloc(n);
  if (!n) {
    kfree(p);
    return 0;
  }
  if (n > (size_t)-1 - 15 || (u64)p < heap_lo + HDR)
    return 0;

  struct hblk *b = (struct hblk *)p - 1;
  if (!valid_blk(b) || (b->flags & FREE))
    return 0;

  n = align_up(n);
  if (b->size >= n || merge_next(b, n)) {
    split_blk(b, n);
    return p;
  }

  void *q = kmalloc(n);
  if (!q)
    return 0;
  memcpy(q, p, b->size);
  kfree(p);
  return q;
}

void heap_stats(size_t *used, size_t *freeb, size_t *blocks) {
  *used = *freeb = *blocks = 0;
  for (u64 a = heap_lo; a && a < heap_hi; ++*blocks) {
    struct hblk *b = (struct hblk *)a;
    if (!valid_blk(b))
      break;
    *(b->flags & FREE ? freeb : used) += b->size;
    a += HDR + b->size;
  }
}