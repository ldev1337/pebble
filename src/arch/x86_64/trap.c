#include "io.h"
#include "memory.h"
#include "trap.h"

/* IDT, PIC remap, IRQ flag helpers, interrupt dispatch, and exception/panic reports. */
struct idt_ent {
    u16 lo, sel;
    u8 ist, attr;
    u16 mid;
    u32 hi, zero;
} __attribute__((packed));

struct dtr {
    u16 limit;
    u64 base;
} __attribute__((packed));

static struct idt_ent idt[48];
extern const u64 isr_table[48];
u64 irq_count;

u64 irq_save(void) {
    u64 f;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(f)::"memory");
    return f;
}

void irq_restore(u64 f) {
    if (f & 0x200) __asm__ volatile("sti" ::: "memory");
}

inline void interrupts_enable(void) { __asm__ volatile("sti" ::: "memory"); }
inline void interrupts_disable(void) { __asm__ volatile("cli" ::: "memory"); }
inline void irq_window(void) { __asm__ volatile("sti; nop; cli" ::: "memory"); }

static const char *const exc_names[32] = {"divide error",
                                          "debug",
                                          "NMI",
                                          "breakpoint",
                                          "overflow",
                                          "bound range",
                                          "invalid opcode",
                                          "device n/a",
                                          "double fault",
                                          "coproc",
                                          "invalid TSS",
                                          "segment not present",
                                          "stack fault",
                                          "general protection",
                                          "page fault",
                                          "reserved",
                                          "x87 FP",
                                          "alignment check",
                                          "machine check",
                                          "SIMD FP",
                                          "virtualization",
                                          "control protection",
                                          "r",
                                          "r",
                                          "r",
                                          "r",
                                          "r",
                                          "r",
                                          "hypervisor",
                                          "VMM comm",
                                          "security",
                                          "r"};

void trap_init(void) {
    for (int i = 0; i < 48; i++) {
        u64 a = isr_table[i];
        idt[i] = (struct idt_ent){(u16)a, 0x08, 0, 0x8E, (u16)(a >> 16), (u32)(a >> 32), 0};
    }
    struct dtr d = {sizeof idt - 1, (u64)(uptr)idt};
    __asm__ volatile("lidt %0" ::"m"(d));

    /* PIC: IRQ0-7 -> 0x20.., IRQ8-15 -> 0x28..; unmask timer(0), keyboard(1), cascade(2), COM1(4) */
    outb(0x20, 0x11);
    outb(0xA0, 0x11);
    outb(0x21, 0x20);
    outb(0xA1, 0x28);
    outb(0x21, 4);
    outb(0xA1, 2);
    outb(0x21, 1);
    outb(0xA1, 1);
    outb(0x21, 0xE8);
    outb(0xA1, 0xFF);
}

static void panic_regs(const char *msg, struct regs *r) {
    char b[400];
    interrupts_disable();
    int n = ksnprintf(b, sizeof b, "KERNEL PANIC: %s", msg);
    if (r)
        ksnprintf(b + n, sizeof b - n,
                  "\nvec=%lu err=%lx rip=%lx rsp=%lx rflags=%lx\nrax=%lx rbx=%lx rcx=%lx rdx=%lx "
                  "rsi=%lx rdi=%lx rbp=%lx",
                  (unsigned long)r->vec, (unsigned long)r->err, (unsigned long)r->rip, (unsigned long)r->rsp, (unsigned long)r->rflags, (unsigned long)r->rax, (unsigned long)r->rbx, (unsigned long)r->rcx, (unsigned long)r->rdx, (unsigned long)r->rsi,
                  (unsigned long)r->rdi, (unsigned long)r->rbp);
    term_panic(b);
    for (;;) __asm__ volatile("hlt");
}

void panic(const char *msg) { panic_regs(msg, 0); }

static void exception(struct regs *r) {
    u64 cr2 = 0;
    if (r->vec == 14) __asm__ volatile("mov %%cr2,%0" : "=r"(cr2));
    int user = (r->cs & 3) || (cur->user && cur->proc && cur->proc->pid > 0 && r->rip >= X86_HEAP_BASE);
    if (!user) {
        char m[64];
        ksnprintf(m, sizeof m, "%s in kernel (cr2=%lx)", exc_names[r->vec & 31], (unsigned long)cr2);
        panic_regs(m, r);
    }
    struct proc *p = cur->proc;
    char b[512];
    ksnprintf(b, sizeof b,
              "\n*** %s[%d] killed: #%lu %s  err=%lx cr2=%lx\n"
              "    rip=%lx (entry%+ld)  rsp=%lx\n"
              "    rax=%lx rbx=%lx rcx=%lx rdx=%lx rsi=%lx rdi=%lx rbp=%lx\n",
              p->name, p->pid, (unsigned long)r->vec, exc_names[r->vec & 31], (unsigned long)r->err, (unsigned long)cr2, (unsigned long)r->rip, (long)(r->rip - p->entry), (unsigned long)r->rsp, (unsigned long)r->rax, (unsigned long)r->rbx,
              (unsigned long)r->rcx, (unsigned long)r->rdx, (unsigned long)r->rsi, (unsigned long)r->rdi, (unsigned long)r->rbp);
    term_write(p->term, "\x1b[91m", 5);
    term_write(p->term, b, strlen(b));
    term_write(p->term, "\x1b[0m", 4);
    procfs_note_crash(b);
    proc_kill_pid(p->pid, 139); /* retires every thread; we switch away */
    schedule();
    for (;;) __asm__ volatile("hlt");
}

void isr_dispatch(struct regs *r) {
    if (r->vec < 32) {
        exception(r);
        return;
    }
    irq_count++;
    outb(0x20, 0x20); /* EOI first: we may switch away */
    switch (r->vec) {
    case 32: timer_tick(); break;
    case 33: kbd_irq(); break;
    case 36: serial_irq(); break;
    default: break;
    }
    if (r->rflags & 0x200) schedule(); /* interrupted preemptible code (user/idle) */
}