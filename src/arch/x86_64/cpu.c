#include "kernel.h"
/* GDT, IDT, PIC remap, PIT, TSC calibration, interrupt dispatch, exception reports. */
struct idt_ent { u16 lo, sel; u8 ist, attr; u16 mid; u32 hi, zero; } __attribute__((packed));
struct dtr { u16 limit; u64 base; } __attribute__((packed));
static u64 gdt[3] = { 0, 0x00AF9A000000FFFFULL, 0x00CF92000000FFFFULL };
static struct idt_ent idt[48];
extern const u64 isr_table[48];
u64 irq_count, tick_count;

static const char *const exc_names[32] = {
    "divide error","debug","NMI","breakpoint","overflow","bound range","invalid opcode",
    "device n/a","double fault","coproc","invalid TSS","segment not present",
    "stack fault","general protection","page fault","reserved","x87 FP","alignment check",
    "machine check","SIMD FP","virtualization","control protection","r","r","r","r","r","r",
    "hypervisor","VMM comm","security","r" };

void arch_init(void){
    struct dtr g = { sizeof gdt - 1, (u64)(uintptr_t)gdt };
    __asm__ volatile("lgdt %0"::"m"(g));
    __asm__ volatile(
        "pushq $0x08\n\tleaq 1f(%%rip), %%rax\n\tpushq %%rax\n\tlretq\n1:\n\t"
        "movw $0x10, %%ax\n\tmovw %%ax, %%ds\n\tmovw %%ax, %%es\n\tmovw %%ax, %%ss\n\t"
        "xorl %%eax, %%eax\n\tmovw %%ax, %%fs\n\tmovw %%ax, %%gs\n" ::: "rax", "memory");
    for (int i = 0; i < 48; i++) {
        u64 a = isr_table[i];
        idt[i] = (struct idt_ent){ (u16)a, 0x08, 0, 0x8E, (u16)(a >> 16), (u32)(a >> 32), 0 };
    }
    struct dtr d = { sizeof idt - 1, (u64)(uintptr_t)idt };
    __asm__ volatile("lidt %0"::"m"(d));
    /* PIC: IRQ0-7 -> 0x20.., IRQ8-15 -> 0x28..; unmask timer(0), keyboard(1), cascade(2), COM1(4) */
    outb(0x20, 0x11); outb(0xA0, 0x11); outb(0x21, 0x20); outb(0xA1, 0x28);
    outb(0x21, 4); outb(0xA1, 2); outb(0x21, 1); outb(0xA1, 1);
    outb(0x21, 0xE8); outb(0xA1, 0xFF);
    /* PIT ch0: 100 Hz rate generator */
    outb(0x43, 0x34); outb(0x40, 11932 & 0xFF); outb(0x40, 11932 >> 8);
}
void arch_idle(void){ __asm__ volatile("hlt"); }
void arch_halt(void){ cli(); for (;;) __asm__ volatile("hlt"); }
void arch_reboot(void){ outb(0x64, 0xFE); for (;;) __asm__ volatile("hlt"); }

/* calibrate the TSC against PIT channel 2 (20 ms one-shot) */
extern u64 tsc_khz;
void tsc_calibrate(void){
    u8 v = inb(0x61);
    outb(0x61, v & 0xFC);
    outb(0x43, 0xB0); outb(0x42, 23864 & 0xFF); outb(0x42, 23864 >> 8);
    outb(0x61, (v & 0xFC) | 1);
    u64 t0 = rdtsc();
    for (long i = 0; i < 50000000 && !(inb(0x61) & 0x20); i++) ;
    u64 t1 = rdtsc();
    outb(0x61, v);
    u64 khz = (t1 - t0) / 20;
    if (khz > 100000) tsc_khz = khz;
}

void panic(const char *msg, struct regs *r){
    char b[400];
    cli();
    int n = ksnprintf(b, sizeof b, "KERNEL PANIC: %s", msg);
    if (r) ksnprintf(b + n, sizeof b - n,
        "\nvec=%lu err=%lx rip=%lx rsp=%lx rflags=%lx\nrax=%lx rbx=%lx rcx=%lx rdx=%lx rsi=%lx rdi=%lx rbp=%lx",
        (unsigned long)r->vec, (unsigned long)r->err, (unsigned long)r->rip, (unsigned long)r->rsp,
        (unsigned long)r->rflags, (unsigned long)r->rax, (unsigned long)r->rbx, (unsigned long)r->rcx,
        (unsigned long)r->rdx, (unsigned long)r->rsi, (unsigned long)r->rdi, (unsigned long)r->rbp);
    term_panic(b);
    for (;;) __asm__ volatile("hlt");
}

static void exception(struct regs *r){
    u64 cr2 = 0;
    if (r->vec == 14) __asm__ volatile("mov %%cr2,%0":"=r"(cr2));
    int user = cur->user && cur->proc && cur->proc->pid > 0 && r->rip >= HEAP_BASE;
    if (!user) {
        char m[64]; ksnprintf(m, sizeof m, "%s in kernel (cr2=%lx)", exc_names[r->vec & 31], (unsigned long)cr2);
        panic(m, r);
    }
    struct proc *p = cur->proc; char b[512];
    ksnprintf(b, sizeof b,
        "\n*** %s[%d] killed: #%lu %s  err=%lx cr2=%lx\n"
        "    rip=%lx (entry%+ld)  rsp=%lx\n"
        "    rax=%lx rbx=%lx rcx=%lx rdx=%lx rsi=%lx rdi=%lx rbp=%lx\n",
        p->name, p->pid, (unsigned long)r->vec, exc_names[r->vec & 31], (unsigned long)r->err, (unsigned long)cr2,
        (unsigned long)r->rip, (long)(r->rip - p->entry), (unsigned long)r->rsp,
        (unsigned long)r->rax, (unsigned long)r->rbx, (unsigned long)r->rcx, (unsigned long)r->rdx,
        (unsigned long)r->rsi, (unsigned long)r->rdi, (unsigned long)r->rbp);
    term_write(p->term, "\x1b[91m", 5); term_write(p->term, b, strlen(b)); term_write(p->term, "\x1b[0m", 4);
    procfs_note_crash(b);
    proc_kill_pid(p->pid, 139);                          /* retires every thread; we switch away */
    schedule();
    for (;;) __asm__ volatile("hlt");
}

void isr_dispatch(struct regs *r){
    if (r->vec < 32) { exception(r); return; }
    irq_count++;
    outb(0x20, 0x20);                                    /* EOI first: we may switch away */
    switch (r->vec) {
    case 32: timer_irq(r); break;
    case 33: kbd_irq(); break;
    case 36: serial_irq(); break;
    default: break;
    }
    if (r->rflags & 0x200) schedule();                   /* interrupted preemptible code (user/idle) */
}

void timer_irq(struct regs *r){ (void)r; tick_count++; if (tick_count % 100 == 0) mux_tick(); }
