#include "kernel.h"
/* ELF64 loader: validates headers, maps every PT_LOAD at its p_vaddr (identity-mapped
 * window PROG_BASE..PROG_LIMIT), zero-fills .bss, then calls e_entry as
 *     int entry(int argc, char **argv, const struct kapi *api)                      */
typedef struct { u8 ident[16]; u16 type, machine; u32 version; u64 entry, phoff, shoff;
                 u32 flags; u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } Elf64_Ehdr;
typedef struct { u32 type, flags; u64 offset, vaddr, paddr, filesz, memsz, align; } Elf64_Phdr;
#define PT_LOAD 1

int elf_exec(const char *abs, int argc, char **argv, int *status){
    struct vnode vn; int r = vfs_stat(abs, &vn);
    if (r) return r;
    if (vn.type != KT_FILE) return E_NOEXEC;
    Elf64_Ehdr eh;
    if (vfs_pread(&vn, 0, &eh, sizeof eh) != (long)sizeof eh) return E_NOEXEC;
    if (memcmp(eh.ident, "\x7f" "ELF", 4) || eh.ident[4] != 2 || eh.ident[5] != 1) return E_NOEXEC;
    if (eh.type != 2 /*ET_EXEC*/ || eh.machine != 62 /*x86-64*/ || eh.version != 1) return E_NOEXEC;
    if (eh.phentsize != sizeof(Elf64_Phdr) || eh.phnum == 0 || eh.phnum > 16) return E_NOEXEC;
    Elf64_Phdr ph[16];
    if (vfs_pread(&vn, (u32)eh.phoff, ph, eh.phnum * sizeof(Elf64_Phdr)) != (long)(eh.phnum * sizeof(Elf64_Phdr)))
        return E_NOEXEC;
    int entry_ok = 0;
    for (int i = 0; i < eh.phnum; i++) {                       /* validate everything first */
        if (ph[i].type != PT_LOAD) continue;
        if (ph[i].filesz > ph[i].memsz) return E_NOEXEC;
        if (ph[i].vaddr < PROG_BASE || ph[i].vaddr > PROG_LIMIT || ph[i].memsz > PROG_LIMIT - ph[i].vaddr) return E_NOEXEC;
        if (ph[i].offset > vn.size || ph[i].filesz > vn.size - ph[i].offset) return E_NOEXEC;
        if (eh.entry >= ph[i].vaddr && eh.entry < ph[i].vaddr + ph[i].memsz) entry_ok = 1;
    }
    if (!entry_ok) return E_NOEXEC;
    for (int i = 0; i < eh.phnum; i++) {
        if (ph[i].type != PT_LOAD) continue;
        u8 *dst = (u8 *)(uintptr_t)ph[i].vaddr;
        if (ph[i].filesz && vfs_pread(&vn, (u32)ph[i].offset, dst, ph[i].filesz) != (long)ph[i].filesz) return E_IO;
        memset(dst + ph[i].filesz, 0, ph[i].memsz - ph[i].filesz);
    }
    int (*entry)(int, char **, const struct kapi *) = (void *)(uintptr_t)eh.entry;
    volatile int rc = 0;
    in_program = 1;
    if (ksetjmp(prog_env) == 0) rc = entry(argc, argv, &kapi_table);
    else rc = 139;                                             /* faulted: shell survives */
    in_program = 0;
    *status = rc;
    return 0;
}
