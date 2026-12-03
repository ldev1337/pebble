/* ELF64 loader for position-independent executables (ET_DYN, x86-64).
 * Validates the headers and every PT_LOAD, allocates one contiguous image in the heap, copies segments
 * to base+vaddr, zero-fills .bss, applies R_X86_64_RELATIVE relocations from PT_DYNAMIC. Any other
 * relocation type is rejected (programs are static; there is no dynamic linking).                      */
typedef struct { u8 ident[16]; u16 type, machine; u32 version; u64 entry, phoff, shoff;
                 u32 flags; u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } Elf64_Ehdr;
typedef struct { u32 type, flags; u64 offset, vaddr, paddr, filesz, memsz, align; } Elf64_Phdr;
typedef struct { u64 off, info; long add; } Elf64_Rela;
typedef struct { long tag; u64 val; } Elf64_Dyn;
#define PT_LOAD 1
#define PT_DYNAMIC 2
#define PT_GNU_STACK 0x6474e551
#define IMG_MAX (4u << 20)

int arch_elf_load(const char *abs, u8 **image, u8 **mapped, size_t *stack, u64 *entry, u64 *lo_out, u64 *hi_out, u64 *dyn_out){
    struct vnode vn; int r = vfs_stat(abs, &vn);
    if (r) return r;
    if (vn.type != KT_FILE) return E_NOEXEC;
    Elf64_Ehdr eh;
    if (vfs_pread(&vn, 0, &eh, sizeof eh) != (long)sizeof eh) return E_NOEXEC;
    if (memcmp(eh.ident, "\x7f" "ELF", 4) || eh.ident[4] != 2 || eh.ident[5] != 1) return E_NOEXEC;
    if (eh.type != 3 /*ET_DYN*/ || eh.machine != 62 || eh.version != 1) return E_NOEXEC;
    if (eh.phentsize != sizeof(Elf64_Phdr) || eh.phnum == 0 || eh.phnum > 16) return E_NOEXEC;
    Elf64_Phdr ph[16]; size_t phsz = eh.phnum * sizeof(Elf64_Phdr);
    if (vfs_pread(&vn, (u32)eh.phoff, ph, phsz) != (long)phsz) return E_NOEXEC;
    u64 lo = ~0ULL, hi = 0; int dyn = -1; *stack = 0;
    for (int i = 0; i < eh.phnum; i++) {                            /* validate everything before touching memory */
        if (ph[i].type == PT_DYNAMIC) dyn = i;
        if (ph[i].type == PT_GNU_STACK) { if (ph[i].memsz > IMG_MAX) return E_NOEXEC; *stack = (size_t)ph[i].memsz; }
        if (ph[i].type != PT_LOAD) continue;
        if (ph[i].filesz > ph[i].memsz || ph[i].memsz > IMG_MAX || ph[i].vaddr > IMG_MAX) return E_NOEXEC;
        if (ph[i].offset > vn.size || ph[i].filesz > vn.size - ph[i].offset) return E_NOEXEC;
        if (ph[i].vaddr < lo) lo = ph[i].vaddr;
        if (ph[i].vaddr + ph[i].memsz > hi) hi = ph[i].vaddr + ph[i].memsz;
    }
    if (lo > hi || hi - lo > IMG_MAX || eh.entry < lo || eh.entry >= hi) return E_NOEXEC;
    if (dyn >= 0 && (ph[dyn].vaddr < lo || ph[dyn].vaddr > hi || ph[dyn].memsz > hi - ph[dyn].vaddr || ph[dyn].memsz < sizeof(Elf64_Dyn))) return E_NOEXEC;
    lo &= ~4095ULL; size_t span = (size_t)(hi - lo);
    u8 *raw = kmalloc(span + 4096); if (!raw) return E_NOMEM;
    u8 *base = (u8 *)(((uintptr_t)raw + 4095) & ~4095UL) - lo;      /* so that base + vaddr stays inside raw */
    memset(raw, 0, span + 4096);
    for (int i = 0; i < eh.phnum; i++) {
        if (ph[i].type != PT_LOAD || !ph[i].filesz) continue;
        if (vfs_pread(&vn, (u32)ph[i].offset, base + ph[i].vaddr, ph[i].filesz) != (long)ph[i].filesz) { kfree(raw); return E_IO; }
    }
    if (dyn >= 0) {
        u64 rela = 0, relasz = 0, relaent = 24;
        Elf64_Dyn *d = (Elf64_Dyn *)(base + ph[dyn].vaddr); u64 dn = ph[dyn].memsz / sizeof(*d), ended = 0;
        for (u64 i = 0; i < dn; i++, d++) {
            if (!d->tag) { ended = 1; break; }
            if (d->tag == 7) rela = d->val; else if (d->tag == 8) relasz = d->val; else if (d->tag == 9) relaent = d->val;
        }
        if (!ended || relaent != sizeof(Elf64_Rela) || relasz % sizeof(Elf64_Rela) ||
            (relasz && (rela < lo || rela > hi || relasz > hi - rela))) { kfree(raw); return E_NOEXEC; }
        for (u64 o = 0; o < relasz; o += sizeof(Elf64_Rela)) {
            Elf64_Rela *rl = (Elf64_Rela *)(base + rela + o);
            if (!rl->info) continue;
            if (rl->info != 8 || rl->off < lo || rl->off > hi || hi - rl->off < 8) { kfree(raw); return E_NOEXEC; }
            *(u64 *)(base + rl->off) = (u64)(uintptr_t)base + (u64)rl->add;
        }
    }
    *image = raw; *mapped = base; *entry = (u64)(uintptr_t)base + eh.entry;
    *lo_out = lo; *hi_out = hi; *dyn_out = dyn < 0 ? ~0ULL : ph[dyn].vaddr;
    return 0;
}

int arch_elf_clone(const struct proc *p, u8 **image, u8 **mapped){
    size_t span = (size_t)(p->image_hi - p->image_lo);
    u8 *raw = kmalloc(span + 4096); if (!raw) return E_NOMEM;
    u8 *base = (u8 *)(((uintptr_t)raw + 4095) & ~4095UL) - p->image_lo;
    memcpy(base + p->image_lo, p->base + p->image_lo, span);
    if (p->dyn != ~0ULL) {
        Elf64_Dyn *d = (Elf64_Dyn *)(base + p->dyn); u64 rela = 0, relasz = 0, ent = sizeof(Elf64_Rela);
        int ended = 0;
        for (; (uintptr_t)d < (uintptr_t)base + p->image_hi; d++) {
            if (!d->tag) { ended = 1; break; }
            if (d->tag == 7) rela = d->val; else if (d->tag == 8) relasz = d->val; else if (d->tag == 9) ent = d->val;
        }
        if (!ended || ent != sizeof(Elf64_Rela) || relasz % sizeof(Elf64_Rela) ||
            (relasz && (rela < p->image_lo || rela > p->image_hi || relasz > p->image_hi - rela))) { kfree(raw); return E_NOEXEC; }
        u64 delta = (u64)(uintptr_t)base - (u64)(uintptr_t)p->base;
        for (u64 o = 0; o < relasz; o += sizeof(Elf64_Rela)) {
            Elf64_Rela *r = (Elf64_Rela *)(base + rela + o);
            if (!r->info) continue;
            if (r->info != 8 || r->off < p->image_lo || r->off > p->image_hi || p->image_hi - r->off < 8) { kfree(raw); return E_NOEXEC; }
            *(u64 *)(base + r->off) += delta;
        }
    }
    *image = raw; *mapped = base; return 0;
}
