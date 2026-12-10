#define ALIGN 16UL
#define HDR 16UL
#define FREE 1u
#define NBINS 32
#define MAXSZ 0xFFFFFFF0UL

typedef struct hblk {
  u32 szf, prev_size, rsv;
  union __attribute__((aligned(ALIGN))) {
    struct {
      struct hblk *next, *prev;
    };
    u8 data[];
  };
} hblk;

typedef char chk_hdr[offsetof(hblk, data) == HDR ? 1 : -1];

static hblk *bins[NBINS];
static u32 binmap;
static u64 lo, hi;

static inline size_t up(size_t n) { return (n + 15) & ~15UL; }
static inline size_t bsz(hblk *b) { return b->szf & ~15u; }
static inline int isfree(hblk *b) { return b->szf & FREE; }
static inline void setsz(hblk *b, size_t n) { b->szf = (u32)n | (b->szf & 15u); }
static inline void setfree(hblk *b, int f) { b->szf = (b->szf & ~15u) | (f ? FREE : 0); }
static inline int bidx(size_t n) {
  int i = 63 - __builtin_clzll((u64)(n >> 4) | 1);
  return i < NBINS ? i : NBINS - 1;
}
static inline hblk *nxt(hblk *b) { return (hblk *)(b->data + bsz(b)); }
static inline void sync_nxt(hblk *b) {
  hblk *n = nxt(b);
  if ((u64)n < hi) n->prev_size = (u32)bsz(b);
}
static inline hblk *hdr_of(void *p) {
  if (!p || (u64)p < lo + HDR) return 0;
  hblk *b = (hblk *)((u8 *)p - HDR);
  return isfree(b) ? 0 : b;
}

/* add=1: insert; add=0: unlink */
static void binop(hblk *b, int add) {
  int i = bidx(bsz(b));
  if (add) {
    setfree(b, 1), b->prev = 0;
    if ((b->next = bins[i])) b->next->prev = b;
    bins[i] = b, binmap |= 1u << i;
  } else {
    *(b->prev ? &b->prev->next : &bins[i]) = b->next;
    if (b->next) b->next->prev = b->prev;
    if (!bins[i]) binmap &= ~(1u << i);
    setfree(b, 0);
  }
}

static void split(hblk *b, size_t n) {
  size_t s = bsz(b);
  if (s < n + HDR + ALIGN) return;
  hblk *r = (hblk *)(b->data + n);
  r->szf = (u32)(s - n - HDR), r->prev_size = (u32)n;
  setsz(b, n), sync_nxt(r), binop(r, 1);
}

static int merge_nxt(hblk *b, size_t need) {
  hblk *n = nxt(b);
  if ((u64)n >= hi || !isfree(n) || bsz(b) + HDR + bsz(n) < need)
    return 0;
  binop(n, 0), setsz(b, bsz(b) + HDR + bsz(n)), sync_nxt(b);
  return 1;
}

static hblk *coalesce(hblk *b) {
  merge_nxt(b, 0);
  if (b->prev_size && b->prev_size <= (u64)b - lo - HDR) {
    hblk *p = (hblk *)((u8 *)b - HDR - b->prev_size);
    if (isfree(p) && nxt(p) == b) {
      binop(p, 0), setsz(p, bsz(p) + HDR + bsz(b));
      sync_nxt(b = p);
    }
  }
  return b;
}

void heap_init(void *base, size_t sz) {
  memset(bins, 0, sizeof(bins));
  binmap = lo = hi = 0;
  u64 raw = (u64)base;
  size_t skip = (size_t)(-raw & 15);
  if (sz > (u64)-1 - raw || skip >= sz) return;
  sz = (sz - skip) & ~15UL;
  if (sz > MAXSZ + HDR) sz = MAXSZ + HDR;
  if (sz < HDR + ALIGN) return;
  hblk *b = (hblk *)(lo = raw + skip);
  hi = lo + sz;
  b->szf = (u32)(sz - HDR), b->prev_size = 0;
  binop(b, 1);
}

void *kmalloc(size_t n) {
  if (!n || n > MAXSZ) return 0;
  n = up(n);
  for (u32 m = binmap & (~0u << bidx(n)); m; m &= m - 1)
    for (hblk *b = bins[__builtin_ctz(m)]; b; b = b->next)
      if (bsz(b) >= n)
        return binop(b, 0), split(b, n), b->data;
  return 0;
}

void kfree(void *p) {
  hblk *b = hdr_of(p);
  if (b) binop(coalesce(b), 1);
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
  if (!b || n > MAXSZ) return 0;
  n = up(n);
  if (bsz(b) >= n || merge_nxt(b, n)) return split(b, n), p;
  void *q = kmalloc(n);
  return q ? memcpy(q, p, bsz(b)), kfree(p), q : 0;
}

void heap_stats(size_t *used, size_t *freeb, size_t *blocks) {
  *used = *freeb = *blocks = 0;
  for (u64 a = lo; a && a < hi; ++*blocks) {
    hblk *b = (hblk *)a;
    *(isfree(b) ? freeb : used) += bsz(b);
    a += HDR + bsz(b);
  }
}