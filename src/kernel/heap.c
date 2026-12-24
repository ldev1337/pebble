#define ALIGN 16UL
#define HDR 8UL
#define FREE 1u
#define NBINS 32
#define NIL 0xFFFFFFFFu

typedef struct hblk {
    u32 szf, prev_size;
    union {
        struct { u32 next, prev; };
        u8 data[0];
    };
} hblk;

static u32 bins[NBINS];
static u32 binmap;
static uptr lo, hi;
static inline hblk *bptr(u32 o) { return (hblk *)(lo + o); }
static inline u32 boff(hblk *b) { return (u32)((uptr)b - lo); }
static inline usize up(usize n) { return ((n + 7) & ~15UL) + 8; }
static inline usize bsz(hblk *b) { return b->szf & ~7u; }
static inline int isfree(hblk *b) { return b->szf & FREE; }
static inline int bidx_flr(usize n) { return 31 ^ __builtin_clz((u32)((n + 8) >> 4)); }
static inline void setsz(hblk *b, usize n) { b->szf = (u32)n | (b->szf & 7u); }
static inline hblk *nxt(hblk *b) { return (hblk *)(b->data + bsz(b)); }
static inline void sync_nxt(hblk *b) {
    hblk *n = nxt(b);
    if ((uptr)n < hi) n->prev_size = (u32)bsz(b);
}
static inline hblk *hdr_of(void *p) { return (hblk *)((u8 *)p - HDR); }

static inline void bin_ins(hblk *b) {
    int i = bidx_flr(bsz(b));
    u32 self = boff(b), h = bins[i];
    b->szf |= FREE;
    b->prev = NIL;
    b->next = h;
    if (h != NIL) bptr(h)->prev = self;
    bins[i] = self;
    binmap |= 1u << i;
}

static inline void bin_del(hblk *b, int i) {
    u32 p = b->prev, n = b->next;
    if (p != NIL) bptr(p)->next = n;
    else bins[i] = n;
    if (n != NIL) bptr(n)->prev = p;
    binmap &= ~((u32)(bins[i] == NIL) << i);
    b->szf &= ~FREE;
}

static void split(hblk *b, usize n) {
    usize s = bsz(b);
    if (s < n + ALIGN) return;
    hblk *r = (hblk *)(b->data + n);
    r->szf = (u32)(s - n - HDR);
    r->prev_size = (u32)n;
    setsz(b, n);
    sync_nxt(r);
    bin_ins(r);
}

static int merge_nxt(hblk *b, usize need) {
    hblk *n = nxt(b);
    if ((uptr)n >= hi || !isfree(n) || bsz(b) + HDR + bsz(n) < need) return 0;
    bin_del(n, bidx_flr(bsz(n)));
    setsz(b, bsz(b) + HDR + bsz(n));
    sync_nxt(b);
    return 1;
}

static hblk *coalesce(hblk *b) {
    merge_nxt(b, 0);
    if ((uptr)b > lo) {
        hblk *p = (hblk *)((u8 *)b - HDR - b->prev_size);
        if (isfree(p)) {
            bin_del(p, bidx_flr(bsz(p)));
            setsz(p, bsz(p) + HDR + bsz(b));
            sync_nxt(b = p);
        }
    }
    return b;
}

void heap_init(void *base, usize sz) {
    memset(bins, 0xFF, sizeof(bins));
    binmap = 0;
    uptr raw = (uptr)base;
    lo = ((raw + 7) & ~15UL) + 8;
    if (sz <= lo - raw + HDR) {
        hi = lo;
        return;
    }
    hi = ((raw + sz - 8) & ~15UL) + 8;
    if (hi <= lo + HDR) {
        hi = lo;
        return;
    }
    hblk *b = (hblk *)lo;
    b->szf = (u32)(hi - lo - HDR);
    b->prev_size = 0;
    bin_ins(b);
}

__attribute__((noinline)) void *kmalloc(usize n) {
    if (!n) return 0;
    n = up(n);
    u32 x = (u32)(n + 8);
    int f = 31 ^ __builtin_clz(x >> 4);
    u32 h = bins[f];
    if (h == NIL || bsz(bptr(h)) < n) {
        u32 m = binmap & (~0u << (f + ((x & (x - 1)) != 0)));
        if (!m) return 0;
        f = __builtin_ctz(m);
        h = bins[f];
    }
    hblk *b = bptr(h);
    bin_del(b, f);
    split(b, n);
    return b->data;
}

void kfree(void *p) {
    if (p) bin_ins(coalesce(hdr_of(p)));
}

void *kcalloc(usize n, usize m) {
    n *= m;
    void *p = kmalloc(n);
    return p ? memset(p, 0, n) : 0;
}

void *krealloc(void *p, usize n) {
    if (!p) return kmalloc(n);
    if (!n) return kfree(p), (void *)0;
    hblk *b = hdr_of(p);
    n = up(n);
    if (bsz(b) >= n || merge_nxt(b, n)) return split(b, n), p;
    void *q = kmalloc(n);
    return q ? memcpy(q, p, bsz(b)), kfree(p), q : 0;
}

void heap_stats(usize *used, usize *freeb, usize *blocks) {
    *used = *freeb = *blocks = 0;
    for (uptr a = lo; a < hi; ++*blocks) {
        hblk *b = (hblk *)a;
        *(isfree(b) ? freeb : used) += bsz(b);
        a += HDR + bsz(b);
    }
}