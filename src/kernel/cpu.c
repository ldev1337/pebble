#include "kernel.h"

struct idt_ent { u16 lo, sel; u8 ist, attr; u16 mid; u32 hi, zero; } __attribute__((packed));
struct dtr { u16 limit; u64 base; } __attribute__((packed));

static u64 gdt[3] = { 0, 0x00AF9A000000FFFFULL, 0x00CF92000000FFFFULL };
static struct idt_ent idt[32];
extern const u64 isr_table[32];

volatile int in_program;
long prog_env[8];

void arch_init(void){
    struct dtr g = { sizeof gdt - 1, (u64)(uintptr_t)gdt };
    __asm__ volatile("lgdt %0"::"m"(g));
    __asm__ volatile(
        "pushq $0x08\n\t"
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n"
        "1:\n\t"
        "movw $0x10, %%ax\n\t"
        "movw %%ax, %%ds\n\tmovw %%ax, %%es\n\tmovw %%ax, %%ss\n\t"
        "xorl %%eax, %%eax\n\tmovw %%ax, %%fs\n\tmovw %%ax, %%gs\n"
        ::: "rax", "memory");
    for (int i = 0; i < 32; i++) {
        u64 a = isr_table[i];
        idt[i] = (struct idt_ent){ (u16)a, 0x08, 0, 0x8E, (u16)(a >> 16), (u32)(a >> 32), 0 };
    }
    struct dtr d = { sizeof idt - 1, (u64)(uintptr_t)idt };
    __asm__ volatile("lidt %0"::"m"(d));
    /* mask the legacy PICs: we run fully polled, interrupts stay off */
    outb(0x21, 0xFF); outb(0xA1, 0xFF);
}

static const char *const names[32] = {
    "divide error","debug","NMI","breakpoint","overflow","bound range","invalid opcode",
    "device n/a","double fault","coproc overrun","invalid TSS","segment not present",
    "stack fault","general protection","page fault","reserved","x87 FP","alignment check",
    "machine check","SIMD FP","virtualization","control protection","res","res","res","res",
    "res","res","hypervisor","VMM comm","security","res" };

void exc_handler(u64 vec, u64 err, u64 rip){
    u64 cr2 = 0;
    if (vec == 14) __asm__ volatile("mov %%cr2,%0":"=r"(cr2));
    con_serial_mute(0);
    con_setcolor(C_LRED, C_BLACK);
    kprintf("\n*** %s: #%lu (%s) err=%lx rip=%lx", in_program ? "program fault" : "KERNEL PANIC",
            (unsigned long)vec, names[vec & 31], (unsigned long)err, (unsigned long)rip);
    if (vec == 14) kprintf(" cr2=%lx", (unsigned long)cr2);
    kputs("\n");
    con_setcolor(C_LGRAY, C_BLACK);
    if (in_program) klongjmp(prog_env, 1);
    kputs("system halted.\n");
    for (;;) __asm__ volatile("cli; hlt");
}
