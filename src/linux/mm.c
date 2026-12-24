#include "linux.h"
/* Physical frames above the kernel heap, 4-level user page tables, and VMAs with demand-zero paging.
 * Page tables are only edited while the kernel CR3 is live; user_enter reloads CR3 (full TLB flush). */
static u64 fr_next, fr_end, fr_total, fr_free;
static void *fr_list;

void frames_init(u64 lo, u64 hi) {
    fr_next = lo;
    fr_end = hi > lo ? hi : lo;
    fr_total = fr_free = (fr_end - lo) / UPAGE;
}
void frames_stat(u64 *total, u64 *avail) {
    *total = fr_total * UPAGE;
    *avail = fr_free * UPAGE;
}
static void *frame(void) {
    void *p = fr_list;
    if (p) fr_list = *(void **)p;
    else if (fr_next < fr_end) {
        p = (void *)(uptr)fr_next;
        fr_next += UPAGE;
    } else return 0;
    fr_free--;
    return memset(p, 0, UPAGE);
}
static void unframe(void *p) {
    *(void **)p = fr_list;
    fr_list = p;
    fr_free++;
}
#define TAB(e) ((u64 *)(uptr)((e) & 0x000FFFFFFFFFF000ULL))

static u64 *pte(struct mm *m, u64 va, int make) {
    u64 *t = m->pml4;
    for (int s = 39; s > 12; s -= 9) {
        u64 *e = &t[(va >> s) & 511];
        if (!*e) {
            void *p = make ? frame() : 0;
            if (!p) return 0;
            *e = (uptr)p | 7;
        }
        t = TAB(*e);
    }
    return &t[(va >> 12) & 511];
}
struct mm *mm_new(void) {
    struct mm *m = kcalloc(1, sizeof *m);
    u64 cr3, *pdpt = 0, *pd = 0;
    if (!m) return 0;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    if (!(m->pml4 = frame()) || !(pdpt = frame()) || !(pd = frame())) {
        if (pdpt) unframe(pdpt);
        if (m->pml4) unframe(m->pml4);
        kfree(m);
        return 0;
    }
    m->pml4[0] = (uptr)pdpt | 7;
    pdpt[0] = (uptr)pd | 7;
    pd[0] = TAB(TAB(TAB(cr3)[0])[0])[0]; /* supervisor-only 2 MiB: kernel text, GDT/IDT/TSS, entry stack */
    m->ref = 1;
    m->next = 0x700000000000UL;
    return m;
}
/* level 3 = PML4. Frees everything below t; the shared kernel PD entry has no U bit and is skipped. */
static void tree_free(u64 *t, int level) {
    for (int i = 0; i < 512; i++)
        if (t[i] & 4) {
            if (level) tree_free(TAB(t[i]), level - 1);
            else unframe(TAB(t[i]));
        }
    unframe(t);
}
void mm_put(struct mm *m) {
    if (!m || --m->ref) return;
    tree_free(m->pml4, 3);
    kfree(m->v);
    kfree(m);
}
static int find(struct mm *m, u64 va) {
    for (int i = 0; i < m->nv; i++)
        if (va >= m->v[i].lo && va < m->v[i].hi) return i;
    return -1;
}
static int add(struct mm *m, u64 lo, u64 hi) {
    for (int i = 0; i < m->nv; i++) /* extend a neighbour so brk/stack-like growth stays one entry */
        if (m->v[i].hi == lo) return m->v[i].hi = hi, 0;
    if (m->nv == m->cap) {
        int n = m->cap ? m->cap * 2 : 16;
        struct vma *v = krealloc(m->v, (usize)n * sizeof *v);
        if (!v) return E_NOMEM;
        m->v = v;
        m->cap = n;
    }
    m->v[m->nv++] = (struct vma){lo, hi};
    return 0;
}
int mm_map(struct mm *m, u64 lo, u64 hi) { return lo < ULO || hi > UHI || lo >= hi ? E_NOMEM : add(m, lo, hi); }
void mm_drop(struct mm *m, u64 lo, u64 hi) { /* free the frames; VMAs stay, so pages return zeroed */
    for (u64 va = lo; va < hi; va += UPAGE) {
        u64 *e = pte(m, va, 0);
        if (!e) va |= 0x1FFFFF & ~(UPAGE - 1); /* no leaf table: skip its 2 MiB */
        else if (*e & 4) unframe(TAB(*e)), *e = 0;
    }
}
int mm_unmap(struct mm *m, u64 lo, u64 hi) {
    if (lo < ULO || hi > UHI || lo >= hi) return E_INVAL;
    for (int i = 0; i < m->nv; i++) {
        struct vma v = m->v[i];
        if (v.hi <= lo || v.lo >= hi) continue;
        mm_drop(m, v.lo > lo ? v.lo : lo, v.hi < hi ? v.hi : hi);
        if (v.lo < lo && v.hi > hi) { /* hole: the tail becomes a new entry */
            m->v[i].hi = lo;
            if (add(m, hi, v.hi)) return E_NOMEM;
        } else if (v.lo < lo) m->v[i].hi = lo;
        else if (v.hi > hi) m->v[i].lo = hi;
        else m->v[i--] = m->v[--m->nv];
    }
    return 0;
}
u8 *mm_page(struct mm *m, u64 va) {
    if (va < ULO || va >= UHI) return 0;
    u64 *e = pte(m, va, 0);
    if (!e || !(*e & 4)) {
        void *p;
        if (find(m, va) < 0 || !(e = pte(m, va, 1)) || !(p = frame())) return 0;
        *e = (uptr)p | 7;
    }
    return (u8 *)TAB(*e) + (va & (UPAGE - 1));
}
/* page fault from ring 3: only a not-yet-present page inside a VMA is recoverable */
int mm_fault(struct mm *m, u64 va) {
    u64 *e = va >= ULO && va < UHI ? pte(m, va, 0) : 0;
    return !(e && (*e & 4)) && mm_page(m, va) != 0;
}
int mm_copy(struct mm *m, u64 va, void *k, usize n, int to_user) {
    for (u8 *b = k; n;) {
        u8 *p = mm_page(m, va);
        usize c = UPAGE - (va & (UPAGE - 1));
        if (!p) return E_FAULT;
        if (c > n) c = n;
        if (to_user) memcpy(p, b, c);
        else memcpy(b, p, c);
        va += c;
        b += c;
        n -= c;
    }
    return 0;
}
int mm_load(struct mm *m, u64 va, const struct vnode *vn, u64 off, u64 n) {
    u8 *b = kmalloc(65536);
    int r = b ? 0 : E_NOMEM;
    while (n && !r) {
        long got = vfs_pread(vn, off, b, n < 65536 ? (usize)n : 65536);
        if (got <= 0) r = got ? (int)got : 0, n = 0;
        else {
            r = mm_copy(m, va, b, (usize)got, 1) ? E_NOMEM : 0;
            va += (u64)got;
            off += (u64)got;
            n -= (u64)got;
        }
    }
    kfree(b);
    return r;
}
static int tree_copy(struct mm *to, u64 *t, int level, u64 va) {
    for (int i = 0; i < 512; i++)
        if (t[i] & 4) {
            u64 a = va | (u64)i << (12 + 9 * level);
            if (level) {
                if (tree_copy(to, TAB(t[i]), level - 1, a)) return E_NOMEM;
                continue;
            }
            u64 *e = pte(to, a, 1);
            void *p = e ? frame() : 0;
            if (!p) return E_NOMEM;
            memcpy(p, TAB(t[i]), UPAGE);
            *e = (uptr)p | 7;
        }
    return 0;
}
struct mm *mm_fork(struct mm *m) { /* eager copy: simple, and vfork/posix_spawn avoid it entirely */
    struct mm *c = mm_new();
    if (!c) return 0;
    c->brk0 = m->brk0;
    c->brk = m->brk;
    c->next = m->next;
    strlcpy(c->exe, m->exe, sizeof c->exe);
    for (int i = 0; i < m->nv; i++)
        if (add(c, m->v[i].lo, m->v[i].hi)) goto fail;
    if (!tree_copy(c, m->pml4, 3, 0)) return c;
fail:
    mm_put(c);
    return 0;
}
