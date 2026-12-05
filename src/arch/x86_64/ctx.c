#include <stddef.h>

#define U __attribute__((unused))
#define PUSH "pushq %%rbp;pushq %%rbx;pushq %%r12;pushq %%r13;pushq %%r14;pushq %%r15;"
#define POP  "popq %%r15;popq %%r14;popq %%r13;popq %%r12;popq %%rbx;popq %%rbp;"

void arch_context_init(uptr *saved_sp, uptr stack_top, void (*entry)(void)) {
	uptr *sp = (uptr *)(stack_top & -16) - 8;
	for (int i = 0; i < 8; i++) sp[i] = 0;
	sp[6] = (uptr)entry;
	*saved_sp = (uptr)sp;
}

__attribute__((naked)) void arch_context_switch(uptr *a U, uptr b U) {
	__asm__ volatile(PUSH "movq %%rsp,(%%rdi);movq %%rsi,%%rsp;" POP "ret" ::: "memory");
}

__attribute__((used, noinline)) static int child_ret(void) { return 0; }

__attribute__((used, noinline)) static int fork_impl(
	uptr *csp, uptr *crsp, uptr *prsp, u8 *cbase, u8 *pbase, size_t sz, uptr *regs
) {
	u8 *src = (u8 *)(regs + 6), *dst = cbase + sz - (pbase + sz - src);
	for (size_t i = 0; i < (size_t)(pbase + sz - src); i++) dst[i] = src[i];
	*crsp = (uptr)dst;
	*prsp = (uptr)src;
	uptr *f = (uptr *)dst - 7;
	for (int i = 0; i < 6; i++) f[i] = regs[i];
	f[6] = (uptr)child_ret;
	*csp = (uptr)f;
	return 1;
}

__attribute__((naked)) int arch_fork_stack(uptr *a U, uptr *b U, uptr *c U, u8 *d U, u8 *e U, size_t f U) {
	__asm__ volatile(PUSH "pushq %%rsp;call %P0;addq $8,%%rsp;" POP "ret" :: "i"(fork_impl) : "memory");
}

__attribute__((noreturn)) void arch_call_stack(uptr top, void (*fn)(void *), void *arg) {
	__asm__ volatile("movq %0,%%rsp;call *%1;ud2" :: "r"(top & -16), "r"(fn), "D"(arg) : "memory");
	__builtin_unreachable();
}
