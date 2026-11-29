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

typedef char heap_header_must_be_48[(sizeof(struct hblk) == HDR) ? 1 : -1];

static struct hblk *bins[NBINS];
static u32 binmap;
static u64 heap_lo, heap_hi;

static inline size_t align_up(size_t n) {
  return (n + ALIGN - 1) & ~(ALIGN - 1);
}

static inline int bin_index(size_t n) {
  u64 v = (u64)(n >> 4);
  int i = 0;
  while (v >>= 1)
    ++i;
  return i < NBINS ? i : NBINS - 1;
}

static inline struct hblk *next_block(struct hblk *b) {
  return (struct hblk *)((u8 *)(b + 1) + b->size);
}

static inline int valid_block(struct hblk *b) {
  u64 a = (u64)b;
  return a >= heap_lo && a <= heap_hi - HDR && !((a - heap_lo) & 15) &&
         b->magic == MAGIC && b->size >= ALIGN && !(b->size & 15) &&
         b->size <= heap_hi - a - HDR;
}

static void insert_free(struct hblk *b) {
  int i = bin_index(b->size);
  b->flags = FREE;
  b->prev = 0;
  b->next = bins[i];
  if (b->next)
    b->next->prev = b;
  bins[i] = b;
  binmap |= 1u << i;
}

static void remove_free(struct hblk *b) {
  int i = bin_index(b->size);
  if (b->prev)
    b->prev->next = b->next;
  else
    bins[i] = b->next;
  if (b->next)
    b->next->prev = b->prev;
  if (!bins[i])
    binmap &= ~(1u << i);
  b->next = b->prev = 0;
  b->flags = 0;
}

static struct hblk *find_free(size_t n) {
  u32 mask = binmap & (~0u << bin_index(n));
  while (mask) {
    int i = __builtin_ctz(mask);
    for (struct hblk *b = bins[i]; b; b = b->next)
      if (b->size >= n)
        return b;
    mask &= ~(1u << i);
  }
  return 0;
}

static void split_block(struct hblk *b, size_t n) {
  if (b->size < n + HDR + ALIGN)
    return;

  size_t old = b->size;
  struct hblk *r = (struct hblk *)((u8 *)(b + 1) + n);

  r->size = old - n - HDR;
  r->prev_size = n;
  r->magic = MAGIC;
  r->flags = FREE;
  r->next = r->prev = 0;

  b->size = n;

  u64 end = (u64)next_block(r);
  if (end < heap_hi)
    ((struct hblk *)end)->prev_size = r->size;

  insert_free(r);
}

static struct hblk *merge_next(struct hblk *b) {
  struct hblk *n = next_block(b);
  if ((u64)n >= heap_hi || !valid_block(n) || !(n->flags & FREE))
    return b;

  remove_free(n);
  b->size += HDR + n->size;

  struct hblk *after = next_block(b);
  if ((u64)after < heap_hi)
    after->prev_size = b->size;
  return b;
}

void heap_init(void *base, size_t size) {
  for (int i = 0; i < NBINS; ++i)
    bins[i] = 0;
  binmap = 0;
  heap_lo = heap_hi = 0;

  u64 raw = (u64)base;
  if (size > (u64)-1 - raw)
    return;

  size_t skip = (size_t)((-(u64)raw) & 15);
  if (skip >= size)
    return;

  raw += skip;
  size -= skip;
  size &= ~(size_t)15;

  if (size < HDR + ALIGN)
    return;

  heap_lo = raw;
  heap_hi = raw + size;

  struct hblk *b = (struct hblk *)raw;
  b->size = size - HDR;
  b->prev_size = 0;
  b->magic = MAGIC;
  b->flags = FREE;
  b->next = b->prev = 0;

  insert_free(b);
}

void *kmalloc(size_t n) {
  if (!n || n > (size_t)-1 - 15)
    return 0;
  n = align_up(n);

  struct hblk *b = find_free(n);
  if (!b)
    return 0;

  remove_free(b);
  split_block(b, n);
  b->flags = 0;
  return b + 1;
}

void kfree(void *p) {
  if (!p || !heap_lo)
    return;

  u64 a = (u64)p;
  if (a < heap_lo + HDR || a >= heap_hi || (a & 15))
    return;

  struct hblk *b = (struct hblk *)p - 1;
  if (!valid_block(b) || (b->flags & FREE))
    return;

  b->flags = FREE;
  b = merge_next(b);

  if (b->prev_size) {
    u64 a = (u64)b;
    if (b->prev_size <= a - heap_lo - HDR) {
      struct hblk *prev = (struct hblk *)(a - HDR - b->prev_size);
      if (valid_block(prev) && (prev->flags & FREE) && next_block(prev) == b) {
        remove_free(prev);
        prev->size += HDR + b->size;
        b = prev;
        struct hblk *after = next_block(b);
        if ((u64)after < heap_hi)
          after->prev_size = b->size;
      }
    }
  }

  insert_free(b);
}

void *kcalloc(size_t n, size_t m) {
  if (m && n > (size_t)-1 / m)
    return 0;
  size_t size = n * m;
  void *p = kmalloc(size);
  if (p)
    memset(p, 0, size);
  return p;
}

void *krealloc(void *p, size_t n) {
  if (!p)
    return kmalloc(n);
  if (!n) {
    kfree(p);
    return 0;
  }
  if (n > (size_t)-1 - 15)
    return 0;

  struct hblk *b = (struct hblk *)p - 1;
  if (!valid_block(b) || (b->flags & FREE))
    return 0;

  n = align_up(n);

  if (b->size >= n) {
    split_block(b, n);
    return p;
  }

  struct hblk *next = next_block(b);
  if ((u64)next < heap_hi && valid_block(next) && (next->flags & FREE) &&
      b->size + HDR + next->size >= n) {
    remove_free(next);
    b->size += HDR + next->size;
    struct hblk *after = next_block(b);
    if ((u64)after < heap_hi)
      after->prev_size = b->size;
    split_block(b, n);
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
  if (!heap_lo)
    return;

  u64 a = heap_lo;
  while (a < heap_hi) {
    struct hblk *b = (struct hblk *)a;
    if (!valid_block(b))
      break;

    if (b->flags & FREE)
      *freeb += b->size;
    else
      *used += b->size;
    ++*blocks;

    a += HDR + b->size;
  }
}
