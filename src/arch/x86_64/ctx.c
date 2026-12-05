#include <stddef.h>
#include <stdint.h>

void arch_context_init(uintptr_t *saved_sp, uintptr_t stack_top, void (*entry)(void)) {
	uintptr_t *sp = (uintptr_t *)(stack_top & ~(uintptr_t)15) - 8;
	for (int i = 0; i < 8; i++)
		sp[i] = 0;
	sp[6] = (uintptr_t)entry;
	*saved_sp = (uintptr_t)sp;
}

__attribute__((naked)) void arch_context_switch(
	uintptr_t *old_sp __attribute__((unused)),
	uintptr_t new_sp __attribute__((unused))
) {
	__asm__ volatile(
		"pushq %%rbp\n\t"
		"pushq %%rbx\n\t"
		"pushq %%r12\n\t"
		"pushq %%r13\n\t"
		"pushq %%r14\n\t"
		"pushq %%r15\n\t"
		"movq %%rsp, (%%rdi)\n\t"
		"movq %%rsi, %%rsp\n\t"
		"popq %%r15\n\t"
		"popq %%r14\n\t"
		"popq %%r13\n\t"
		"popq %%r12\n\t"
		"popq %%rbx\n\t"
		"popq %%rbp\n\t"
		"ret"
		: : : "memory"
	);
}

__attribute__((used, noinline)) static int arch_fork_child_return(void) {
	return 0;
}

__attribute__((used, noinline)) static int arch_fork_stack_impl(
	uint64_t *child_saved_sp,
	uint64_t *child_rsp_out,
	uint64_t *parent_rsp_out,
	uint8_t *child_stack_base,
	uint8_t *parent_stack_base,
	size_t stack_size,
	uint64_t *saved_regs
) {
	uint8_t *active_parent_rsp = (uint8_t *)(saved_regs + 6);
	size_t bytes = (size_t)((parent_stack_base + stack_size) - active_parent_rsp);
	uint8_t *child_rsp = (child_stack_base + stack_size) - bytes;

	for (size_t i = 0; i < bytes; i++)
		child_rsp[i] = active_parent_rsp[i];

	*child_rsp_out = (uint64_t)(uintptr_t)child_rsp;
	*parent_rsp_out = (uint64_t)(uintptr_t)active_parent_rsp;

	uint64_t *frame = (uint64_t *)child_rsp - 7;
	for (int i = 0; i < 6; i++)
		frame[i] = saved_regs[i];
	frame[6] = (uint64_t)(uintptr_t)arch_fork_child_return;
	*child_saved_sp = (uint64_t)(uintptr_t)frame;
	return 1;
}

__attribute__((naked)) int arch_fork_stack(
	uint64_t *child_saved_sp __attribute__((unused)),
	uint64_t *child_rsp_out __attribute__((unused)),
	uint64_t *parent_rsp_out __attribute__((unused)),
	uint8_t *child_stack_base __attribute__((unused)),
	uint8_t *parent_stack_base __attribute__((unused)),
	size_t stack_size __attribute__((unused))
) {
	__asm__ volatile(
		"pushq %%rbp\n\t"
		"pushq %%rbx\n\t"
		"pushq %%r12\n\t"
		"pushq %%r13\n\t"
		"pushq %%r14\n\t"
		"pushq %%r15\n\t"
		"pushq %%rsp\n\t"
		"call %P0\n\t"
		"addq $8, %%rsp\n\t"
		"popq %%r15\n\t"
		"popq %%r14\n\t"
		"popq %%r13\n\t"
		"popq %%r12\n\t"
		"popq %%rbx\n\t"
		"popq %%rbp\n\t"
		"ret"
		: : "i"(arch_fork_stack_impl) : "memory"
	);
}

__attribute__((noreturn)) void arch_call_stack(uintptr_t top, void (*fn)(void *), void *arg) {
	uintptr_t aligned = top & ~(uintptr_t)15;
	__asm__ volatile(
		"movq %0, %%rsp\n\t"
		"call *%1\n\t"
		"ud2"
		: : "r"(aligned), "r"(fn), "D"(arg) : "memory"
	);
	__builtin_unreachable();
}