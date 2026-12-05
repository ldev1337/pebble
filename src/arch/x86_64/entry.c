#include <stdint.h>

extern char __bss_start[], __bss_end[];
extern void kmain(void);
extern void isr_dispatch(void *frame);

__attribute__((used, aligned(16))) static uint8_t kstack[4096];

__attribute__((used, noinline, noreturn)) static void kentry(void) {
	for (char *p = __bss_start; p < __bss_end; p++)
		if (p < (char *)kstack || p >= (char *)kstack + sizeof(kstack))
			*p = 0;
	kmain();
	for (;;)
		__asm__ volatile("hlt");
}

__attribute__((used, naked, section(".text.entry"))) void _start(void) {
	__asm__ volatile(
		"cli\n\t"
		"cld\n\t"
		"leaq %c0+4096(%%rip), %%rsp\n\t"
		"jmp %P1"
		: : "i"(kstack), "i"(kentry)
	);
}

__attribute__((used, naked)) static void isr_common(void) {
	__asm__ volatile(
		"pushq %%rax\n\t"
		"pushq %%rcx\n\t"
		"pushq %%rdx\n\t"
		"pushq %%rbx\n\t"
		"pushq %%rbp\n\t"
		"pushq %%rsi\n\t"
		"pushq %%rdi\n\t"
		"pushq %%r8\n\t"
		"pushq %%r9\n\t"
		"pushq %%r10\n\t"
		"pushq %%r11\n\t"
		"pushq %%r12\n\t"
		"pushq %%r13\n\t"
		"pushq %%r14\n\t"
		"pushq %%r15\n\t"
		"movq %%rsp, %%rdi\n\t"
		"call %P0\n\t"
		"popq %%r15\n\t"
		"popq %%r14\n\t"
		"popq %%r13\n\t"
		"popq %%r12\n\t"
		"popq %%r11\n\t"
		"popq %%r10\n\t"
		"popq %%r9\n\t"
		"popq %%r8\n\t"
		"popq %%rdi\n\t"
		"popq %%rsi\n\t"
		"popq %%rbp\n\t"
		"popq %%rbx\n\t"
		"popq %%rdx\n\t"
		"popq %%rcx\n\t"
		"popq %%rax\n\t"
		"addq $16, %%rsp\n\t"
		"iretq"
		: : "i"(isr_dispatch)
	);
}

#define ISR_NOERR(n) \
	__attribute__((used, naked)) static void isr##n(void) { \
		__asm__ volatile("pushq $0\n\tpushq %0\n\tjmp %P1" : : "i"(n), "i"(isr_common)); \
	}

#define ISR_ERR(n) \
	__attribute__((used, naked)) static void isr##n(void) { \
		__asm__ volatile("pushq %0\n\tjmp %P1" : : "i"(n), "i"(isr_common)); \
	}

#define ISR_LIST(X) \
	X(0, NOERR)  X(1, NOERR)  X(2, NOERR)  X(3, NOERR) \
	X(4, NOERR)  X(5, NOERR)  X(6, NOERR)  X(7, NOERR) \
	X(8, ERR)    X(9, NOERR)  X(10, ERR)   X(11, ERR) \
	X(12, ERR)   X(13, ERR)   X(14, ERR)   X(15, NOERR) \
	X(16, NOERR) X(17, ERR)   X(18, NOERR) X(19, NOERR) \
	X(20, NOERR) X(21, ERR)   X(22, NOERR) X(23, NOERR) \
	X(24, NOERR) X(25, NOERR) X(26, NOERR) X(27, NOERR) \
	X(28, NOERR) X(29, NOERR) X(30, ERR)   X(31, NOERR) \
	X(32, NOERR) X(33, NOERR) X(34, NOERR) X(35, NOERR) \
	X(36, NOERR) X(37, NOERR) X(38, NOERR) X(39, NOERR) \
	X(40, NOERR) X(41, NOERR) X(42, NOERR) X(43, NOERR) \
	X(44, NOERR) X(45, NOERR) X(46, NOERR) X(47, NOERR)

#define DEF_ISR(n, kind) ISR_##kind(n)
ISR_LIST(DEF_ISR)

#define PTR_ISR(n, kind) isr##n,
__attribute__((used)) void (*const isr_table[48])(void) = {
	ISR_LIST(PTR_ISR)
};