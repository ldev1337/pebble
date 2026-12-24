#include "io.h"
#include "memory.h"
#include "../../linux/linux.h"

/* GDT, FPU/SSE enable, CPUID, and core x86_64 lifecycle routines. */
struct dtr {
    u16 limit;
    u64 base;
} __attribute__((packed));

/* null, kernel code/data, user data/code (0x1B, 0x23), 16-byte TSS (0x28) */
static u64 gdt[7] = {0, 0x00AF9A000000FFFFULL, 0x00CF92000000FFFFULL, 0x00CFF2000000FFFFULL, 0x00AFFA000000FFFFULL};
static struct {
    u32 r0;
    u64 rsp[3], r1, ist[7], r2;
    u16 r3, iomap;
} __attribute__((packed)) tss;
extern u8 ustack_top[];
void syscall_entry(void);
static void msr_write(u32 m, u64 v) { __asm__ volatile("wrmsr" ::"c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
/* everything ring 3 needs: TSS entry stack, SYSCALL MSRs, SSE (but not XSAVE/AVX) */
void lx_arch_init(void) {
    u64 b = (uptr)&tss, cr0, cr4;
    tss.rsp[0] = (uptr)ustack_top;
    tss.iomap = sizeof tss;
    gdt[5] = (sizeof tss - 1) | (b & 0xFFFFFF) << 16 | 0x89ULL << 40 | (b >> 24 & 0xFF) << 56;
    gdt[6] = b >> 32;
    __asm__ volatile("ltr %w0" ::"r"(0x28));
    msr_write(0xC0000080, 0x501);                     /* EFER: SCE | LME | LMA */
    msr_write(0xC0000081, 0x08ULL << 32);             /* STAR */
    msr_write(0xC0000082, (uptr)syscall_entry);       /* LSTAR */
    msr_write(0xC0000084, 0x47700);                   /* SFMASK: TF IF DF IOPL NT AC */
    __asm__ volatile("mov %%cr0,%0\n\tmov %%cr4,%1" : "=r"(cr0), "=r"(cr4));
    __asm__ volatile("mov %0,%%cr0\n\tmov %1,%%cr4" ::"r"((cr0 & ~0xCUL) | 0x22), "r"(cr4 | 0x600));
}

void trap_init(void);
void clock_init(void);

void arch_init(void) {
    struct dtr g = {sizeof gdt - 1, (u64)(uptr)gdt};
    __asm__ volatile("lgdt %0" ::"m"(g));
    __asm__ volatile("pushq $0x08\n\tleaq 1f(%%rip), %%rax\n\tpushq %%rax\n\tlretq\n1:\n\t"
                     "movw $0x10, %%ax\n\tmovw %%ax, %%ds\n\tmovw %%ax, %%es\n\tmovw %%ax, %%ss\n\t"
                     "xorl %%eax, %%eax\n\tmovw %%ax, %%fs\n\tmovw %%ax, %%gs\n" ::
                         : "rax", "memory");
    lx_arch_init();
    trap_init();
    clock_init();
}

static u8 cmos(u8 reg) {
    outb(0x70, reg);
    return inb(0x71);
}
/* CMOS reports memory above 16 MiB in 64 KiB units; stage2 identity-maps at most 1 GiB. With enough
 * RAM the kernel heap grows to 128 MiB; everything above the heap holds Linux user pages. */
void arch_heap_init(void) {
    u64 top = (16UL << 20) + ((u64)(cmos(0x34) | cmos(0x35) << 8) << 16);
    if (top > 1UL << 30) top = 1UL << 30;
    u64 end = top >= 256UL << 20 ? 128UL << 20 : X86_HEAP_END;
    heap_init((void *)X86_HEAP_BASE, end - X86_HEAP_BASE);
    frames_init(end, top);
}

void arch_idle(void) { __asm__ volatile("hlt"); }

void arch_halt(void) {
    interrupts_disable();
    for (;;) __asm__ volatile("hlt");
}

void arch_reboot(void) {
    outb(0x64, 0xFE);
    for (;;) __asm__ volatile("hlt");
}

void arch_cpu_identify(char vendor[13], char brand[49]) {
    unsigned a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
    memcpy(vendor, &b, 4);
    memcpy(vendor + 4, &d, 4);
    memcpy(vendor + 8, &c, 4);
    vendor[12] = 0;
    for (unsigned i = 0; i < 3; i++) {
        __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000002 + i), "c"(0));
        memcpy(brand + i * 16, &a, 4);
        memcpy(brand + i * 16 + 4, &b, 4);
        memcpy(brand + i * 16 + 8, &c, 4);
        memcpy(brand + i * 16 + 12, &d, 4);
    }
    brand[48] = 0;
}