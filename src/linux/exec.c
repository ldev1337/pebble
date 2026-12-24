#include "linux.h"
/* Load a Linux ELF (static, static-PIE or dynamic via PT_INTERP) or a #! script into a new mm and
 * build the initial stack: argc, argv, envp, auxv. */
struct eh {
    u8 ident[16];
    u16 type, machine;
    u32 version;
    u64 entry, phoff, shoff;
    u32 flags;
    u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct ph {
    u32 type, flags;
    u64 offset, vaddr, paddr, filesz, memsz, align;
};
struct img {
    u64 entry, phdr, end, phnum;
    char interp[KPATH_MAX];
};
#define PIE_BASE 0x555555554000UL
#define LD_BASE 0x7F0000000000UL
#define STACK_TOP 0x7FFFFF000000UL
#define STACK_SIZE (64UL << 20)
#define NPH 32

static int open_exe(const char *path, struct vnode *vn) {
    int r = vfs_stat(path, vn);
    return r ? r : vn->type != KT_FILE ? E_NOEXEC : 0;
}
static int native(const struct vnode *vn, const struct eh *h) { /* Pebble ELF: ET_DYN, entry 0, no interp */
    struct ph p;
    if (h->type != 3 || h->entry) return 0;
    for (int i = 0; i < h->phnum; i++)
        if (vfs_pread(vn, h->phoff + (u64)i * sizeof p, &p, sizeof p) != sizeof p || p.type == 3) return 0;
    return 1;
}
static int load_elf(struct mm *m, const struct vnode *vn, u64 bias, struct img *g) {
    struct eh h;
    struct ph p[NPH];
    if (vfs_pread(vn, 0, &h, sizeof h) != sizeof h || memcmp(h.ident, "\177ELF\2\1", 6) || h.machine != 62 ||
        (h.type != 2 && h.type != 3) || h.phentsize != sizeof *p || !h.phnum || h.phnum > NPH)
        return E_NOEXEC;
    if (vfs_pread(vn, h.phoff, p, h.phnum * sizeof *p) != (long)(h.phnum * sizeof *p)) return E_NOEXEC;
    if (h.type == 2) bias = 0;
    *g = (struct img){.entry = h.entry + bias, .phnum = h.phnum};
    for (int i = 0; i < h.phnum; i++) {
        if (p[i].type == 3) { /* PT_INTERP */
            if (p[i].filesz >= KPATH_MAX || vfs_pread(vn, p[i].offset, g->interp, p[i].filesz) != (long)p[i].filesz) return E_NOEXEC;
            g->interp[p[i].filesz] = 0;
        }
        if (p[i].type != 1) continue;
        u64 va = p[i].vaddr + bias;
        if (p[i].filesz > p[i].memsz || p[i].memsz > UHI || va >= UHI) return E_NOEXEC;
        int r = mm_map(m, PG_DN(va), PG_UP(va + p[i].memsz));
        if (!r) r = mm_load(m, va, vn, p[i].offset, p[i].filesz);
        if (r) return r;
        if (p[i].offset <= h.phoff && h.phoff < p[i].offset + p[i].filesz) g->phdr = va + h.phoff - p[i].offset;
        if (va + p[i].memsz > g->end) g->end = va + p[i].memsz;
    }
    return 0;
}
static int push(struct mm *m, u64 *sp, const void *s, usize n) {
    *sp -= n;
    return mm_copy(m, *sp, (void *)s, n, 1);
}
static int build_stack(struct mm *m, const struct args *a, const struct img *g, u64 ld, u64 entry, u64 *out) {
    u64 sp = STACK_TOP, rnd[2] = {clock_counter(), clock_counter() * 0x9E3779B97F4A7C15ULL};
    if (mm_map(m, STACK_TOP - STACK_SIZE, STACK_TOP)) return E_NOMEM;
    usize words = (usize)a->argc + (usize)a->envc + 3, naux = 2 * 16;
    u64 *v = kmalloc((words + naux) * 8);
    if (!v) return E_NOMEM;
    int r = push(m, &sp, m->exe, strlen(m->exe) + 1);
    u64 exe = sp;
    r |= push(m, &sp, rnd, sizeof rnd);
    u64 rv = sp, n = 0;
    v[n++] = (u64)a->argc;
    for (int pass = 0; pass < 2; pass++) {
        char **s = pass ? a->envp : a->argv;
        for (int i = 0, c = pass ? a->envc : a->argc; i < c; i++) {
            r |= push(m, &sp, s[i], strlen(s[i]) + 1);
            v[n++] = sp;
        }
        v[n++] = 0;
    }
    const u64 aux[] = {3,  g->phdr, 4,  56, 5,  g->phnum, 6,  UPAGE, 7,  ld, 9,  entry, 11, 0, 12, 0, 13, 0,
                       14, 0,       17, 100, 23, 0,       25, rv,    31, exe, 0, 0};
    memcpy(v + n, aux, sizeof aux);
    n += sizeof aux / 8;
    sp = (sp - n * 8) & ~15UL;
    r |= mm_copy(m, sp, v, n * 8, 1);
    kfree(v);
    *out = sp;
    return r ? E_NOMEM : 0;
}
static int load(const char *abs, const struct args *a, struct mm **mm, struct regs *regs, int depth) {
    struct vnode vn;
    char head[256] = {0};
    int r = open_exe(abs, &vn);
    if (r) return r;
    long got = vfs_pread(&vn, 0, head, sizeof head - 1);
    if (got >= 2 && head[0] == '#' && head[1] == '!') { /* interp [one-arg] script args... */
        char path[KPATH_MAX], *s = head + 2, *arg = 0, *e;
        if (depth > 3) return E_LOOP;
        for (e = s; *e && *e != '\n'; e++);
        while (e > s && (e[-1] == ' ' || e[-1] == '\r')) e--;
        *e = 0;
        while (*s == ' ') s++;
        for (e = s; *e && *e != ' '; e++);
        if (*e) {
            *e++ = 0;
            while (*e == ' ') e++;
            arg = e;
        }
        if (!strcmp(s, "/bin/sh") && !vfs_stat("/usr/bin/sh", &vn)) s = "/usr/bin/sh"; /* /bin/sh may be Pebble's */
        if ((r = lx_walk("/", s, 1, path))) return r;
        char **av = kmalloc(((usize)a->argc + 3) * sizeof *av);
        if (!av) return E_NOMEM;
        struct args b = *a;
        int n = 0;
        av[n++] = s;
        if (arg) av[n++] = arg;
        av[n++] = (char *)abs;
        for (int i = 1; i < a->argc; i++) av[n++] = a->argv[i];
        b.argv = av;
        b.argc = n;
        r = load(path, &b, mm, regs, depth + 1);
        kfree(av);
        return r == 1 ? E_NOEXEC : r;
    }
    struct eh *h = (struct eh *)head;
    if (got < (long)sizeof *h || memcmp(head, "\177ELF\2\1", 6) || native(&vn, h)) return 1;
    struct mm *m = mm_new();
    struct img *g = kcalloc(2, sizeof *g); /* [0] program, [1] ld.so */
    if (!m || !g) r = E_NOMEM;
    u64 entry = 0, sp = 0, ld = 0;
    if (!r) r = load_elf(m, &vn, PIE_BASE, &g[0]);
    if (!r) entry = g[0].entry;
    if (!r && g[0].interp[0]) {
        char path[KPATH_MAX];
        struct vnode iv;
        r = lx_walk("/", g[0].interp, 1, path);
        if (!r) r = open_exe(path, &iv);
        if (!r) r = load_elf(m, &iv, LD_BASE, &g[1]);
        if (!r) entry = g[1].entry, ld = LD_BASE;
    }
    if (!r && entry >= UHI) r = E_NOEXEC; /* IRETQ would fault in the kernel */
    if (!r) {
        strlcpy(m->exe, abs, sizeof m->exe);
        m->brk0 = m->brk = PG_UP(g[0].end);
        r = build_stack(m, a, &g[0], ld, g[0].entry, &sp);
    }
    kfree(g);
    if (r) {
        mm_put(m);
        return r;
    }
    *mm = m;
    *regs = (struct regs){.rip = entry, .cs = 0x23, .rflags = 0x202, .rsp = sp, .ss = 0x1B};
    return 0;
}
int lx_load(const char *abs, const struct args *a, struct mm **mm, struct regs *r) {
    char path[KPATH_MAX];
    int e = lx_walk("/", abs, 1, path);
    return e ? e : load(path, a, mm, r, 0);
}
