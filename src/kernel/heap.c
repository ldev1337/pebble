#define ALIGN 16UL
#define HDR 16UL
#define FREE 1u
#define NBINS 32
#define NIL 0xFFFFFFFFu
#define MAXSZ 0xFFFFFFF0UL

typedef struct hblk {
  u32 szf, prev_size, off, bin;
  union __attribute__((aligned(ALIGN))) {
    struct { u32 next, prev; };
    u8 data[];
  };
} hblk;

typedef char chk_hdr[
  offsetof(hblk, off) == 8 && offsetof(hblk, bin) == 12 &&
  offsetof(hblk, data) == HDR ? 1 : -1
];

static u32 bins[NBINS];
static u32 binmap;
static u64 lo, hi;
static inline hblk  *bptr(u32 o) { return (hblk *)(lo + o); }
static inline usize up(usize n) { return (n + 15) & ~15UL; }
static inline usize bsz(hblk *b) { return b->szf & ~15u; }
static inline int    isfree(hblk *b) { return b->szf & FREE; }
static inline int    bidx_flr(usize n) { return 31 ^ __builtin_clz((u32)(n >> 4)); }
static inline void   setsz(hblk *b, usize n) {b->szf = (u32)n | (b->szf & 15u); b->bin = bidx_flr(n); }
static inline void   setfree(hblk *b, int f) {b->szf = (b->szf & ~15u) | (f ? FREE : 0); }
static inline hblk  *nxt(hblk *b) {return (hblk *)(b->data + bsz(b)); }
static inline void   sync_nxt(hblk *b) {hblk *n = nxt(b); if ((u64)n < hi) n->prev_size = (u32)bsz(b); }
static inline hblk  *hdr_of(void *p) {return p ? (hblk *)((u8 *)p - HDR) : 0; }

static inline void bin_ins(hblk *b) {
  int i = b->bin;
  u32 self = b->off, h = bins[i];
  setfree(b, 1);
  b->prev = NIL;
  b->next = h;
  if (h != NIL) bptr(h)->prev = self;
  bins[i] = self;
  binmap |= 1u << i;
}

static inline void bin_del(hblk *b) {
  int i = b->bin;
  u32 p = b->prev, n = b->next;
  if (p != NIL) bptr(p)->next = n;
  else bins[i] = n;
  if (n != NIL) bptr(n)->prev = p;
  if (bins[i] == NIL) binmap &= ~(1u << i);
  setfree(b, 0);
}

static void split(hblk *b, usize n) {
  usize s = bsz(b);
  if (s < n + HDR + ALIGN) return;
  hblk *r = (hblk *)(b->data + n);
  r->szf = (u32)(s - n - HDR);
  r->prev_size = (u32)n;
  r->off = b->off + HDR + n;
  r->bin = bidx_flr(bsz(r));
  setsz(b, n);
  sync_nxt(r);
  bin_ins(r);
}

static int merge_nxt(hblk *b, usize need) {
  hblk *n = nxt(b);
  if ((u64)n >= hi || !isfree(n) || bsz(b) + HDR + bsz(n) < need)
    return 0;
  bin_del(n);
  setsz(b, bsz(b) + HDR + bsz(n));
  sync_nxt(b);
  return 1;
}

static hblk *coalesce(hblk *b) {
  merge_nxt(b, 0);
  if (b->off) {
    hblk *p = (hblk *)((u8 *)b - HDR - b->prev_size);
    if (isfree(p)) {
      bin_del(p);
      setsz(p, bsz(p) + HDR + bsz(b));
      sync_nxt(b = p);
    }
  }
  return b;
}

void heap_init(void *base, usize sz) {
  memset(bins, 0xFF, sizeof(bins));
  binmap = 0;
  lo = (u64)base;
  hi = lo + sz;
  hblk *b = (hblk *)lo;
  b->szf = (u32)(sz - HDR);
  b->prev_size = b->off = 0;
  b->bin = bidx_flr(bsz(b));
  bin_ins(b);
}

__attribute__((noinline)) void *kmalloc(usize n) {
  int f; u32 h, m; hblk *b;
  if (!n || n > MAXSZ) return 0;
  n = up(n);
  f = bidx_flr(n);
  h = bins[f];
  if (h == NIL || bsz(bptr(h)) < n) {
    m = binmap & (~0u << (f + ((n & (n - 1)) != 0)));
    if (!m) return 0;
    h = bins[__builtin_ctz(m)];
  }
  b = bptr(h);
  bin_del(b);
  split(b, n);
  return b->data;
}

void kfree(void *p) { hblk *b = hdr_of(p); if (b) bin_ins(coalesce(b)); }

void *kcalloc(usize n, usize m) {
  if (m && n > (usize)-1 / m) return 0;
  void *p = kmalloc(n *= m);
  return p ? memset(p, 0, n) : 0;
}

void *krealloc(void *p, usize n) {
  if (!p) return kmalloc(n);
  if (!n) return kfree(p), (void *)0;
  hblk *b = hdr_of(p);
  if (!b || n > MAXSZ) return 0;
  n = up(n);
  if (bsz(b) >= n || merge_nxt(b, n)) return split(b, n), p;
  void *q = kmalloc(n);
  return q ? memcpy(q, p, bsz(b)), kfree(p), q : 0;
}

void heap_stats(usize *used, usize *freeb, usize *blocks) {
  *used = *freeb = *blocks = 0;
  for (u64 a = lo; a && a < hi; ++*blocks) {
    hblk *b = (hblk *)a;
    *(isfree(b) ? freeb : used) += bsz(b);
    a += HDR + bsz(b);
  }
}