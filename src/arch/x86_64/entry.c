extern u8 __bss_start[], __bss_end[];
extern void kmain(void), isr_dispatch(void *);

__attribute__((used, aligned(16))) static u8 kstack[4096];

__attribute__((used, noinline, noreturn)) static void kentry(void) {
	for (u8 *p = __bss_start; p < __bss_end; p++)
		if ((uptr)p - (uptr)kstack >= sizeof kstack) *p = 0;
	kmain();
	for (;;) __asm__ volatile("hlt");
}

__attribute__((used, naked, section(".text.entry"))) void _start(void) {
	__asm__ volatile("cli;cld;leaq %c0+4096(%%rip),%%rsp;jmp %P1" :: "i"(kstack), "i"(kentry));
}

__attribute__((used, naked)) static void isr_common(void) {
	__asm__ volatile(
		"pushq %%rax;pushq %%rcx;pushq %%rdx;pushq %%rbx;pushq %%rbp;"
		"pushq %%rsi;pushq %%rdi;pushq %%r8;pushq %%r9;pushq %%r10;"
		"pushq %%r11;pushq %%r12;pushq %%r13;pushq %%r14;pushq %%r15;"
		"movq %%rsp,%%rdi;call %P0;"
		"popq %%r15;popq %%r14;popq %%r13;popq %%r12;popq %%r11;"
		"popq %%r10;popq %%r9;popq %%r8;popq %%rdi;popq %%rsi;"
		"popq %%rbp;popq %%rbx;popq %%rdx;popq %%rcx;popq %%rax;"
		"addq $16,%%rsp;iretq" :: "i"(isr_dispatch)
	);
}

#define ISR(n, p) __attribute__((used, naked)) static void isr##n(void) { \
	__asm__ volatile(p "pushq %0;jmp %P1" :: "i"(n), "i"(isr_common)); }
#define E(n) ISR(n, "")
#define N(n) ISR(n, "pushq $0;")

#define ISRS(X) \
	N(0)  N(1)  N(2)  N(3)  N(4)  N(5)  N(6)  N(7)  E(8)  N(9)  E(10) E(11) \
	E(12) E(13) E(14) N(15) N(16) E(17) N(18) N(19) N(20) E(21) N(22) N(23) \
	N(24) N(25) N(26) N(27) N(28) N(29) E(30) N(31) N(32) N(33) N(34) N(35) \
	N(36) N(37) N(38) N(39) N(40) N(41) N(42) N(43) N(44) N(45) N(46) N(47)

#define X
ISRS()
#undef N
#undef E
#define N(n) isr##n,
#define E(n) isr##n,
__attribute__((used)) void (*const isr_table[48])(void) = { ISRS() };
