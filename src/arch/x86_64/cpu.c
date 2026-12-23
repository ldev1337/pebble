#include "io.h"
#include "memory.h"

/* GDT, FPU/SSE enable, CPUID, and core x86_64 lifecycle routines. */
struct dtr {
    u16 limit;
    u64 base;
} __attribute__((packed));

static u64 gdt[3] = {0, 0x00AF9A000000FFFFULL, 0x00CF92000000FFFFULL};

void trap_init(void);
void clock_init(void);

void arch_init(void) {
    struct dtr g = {sizeof gdt - 1, (u64)(uptr)gdt};
    __asm__ volatile("lgdt %0" ::"m"(g));
    __asm__ volatile("pushq $0x08\n\tleaq 1f(%%rip), %%rax\n\tpushq %%rax\n\tlretq\n1:\n\t"
                     "movw $0x10, %%ax\n\tmovw %%ax, %%ds\n\tmovw %%ax, %%es\n\tmovw %%ax, %%ss\n\t"
                     "xorl %%eax, %%eax\n\tmovw %%ax, %%fs\n\tmovw %%ax, %%gs\n" ::
                         : "rax", "memory");
    /* enable x87 + SSE for userspace ports (picolibc/git) */
    __asm__ volatile("mov %%cr0, %%rax\n\t"
                     "and $~0x04, %%rax\n\t" /* clear EM */
                     "or  $0x02, %%rax\n\t"  /* set MP */
                     "mov %%rax, %%cr0\n\t"
                     "mov %%cr4, %%rax\n\t"
                     "or  $0x600, %%rax\n\t" /* set OSFXSR | OSXMMEXCPT */
                     "mov %%rax, %%cr4" ::
                         : "rax");
    trap_init();
    clock_init();
}

void arch_heap_init(void) { heap_init((void *)X86_HEAP_BASE, HEAP_SIZE); }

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