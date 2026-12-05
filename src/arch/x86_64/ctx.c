#define U __attribute__((unused))
#define PUSH "pushq %%rbp;pushq %%rbx;pushq %%r12;pushq %%r13;pushq %%r14;pushq %%r15;"
#define POP  "popq %%r15;popq %%r14;popq %%r13;popq %%r12;popq %%rbx;popq %%rbp;"
void arch_context_init(uptr *saved_sp,uptr stack_top,void (*entry)(void)){
	uptr *sp=(uptr *)((stack_top&~(uptr)15)-8*sizeof(uptr));
	sp[0]=sp[1]=sp[2]=sp[3]=sp[4]=sp[5]=0;
	sp[6]=(uptr)entry;
	*saved_sp=(uptr)sp;
}
__attribute__((naked)) void arch_context_switch(uptr *a U, uptr b U) {
	ASM (PUSH "movq %%rsp,(%%rdi);movq %%rsi,%%rsp;" POP "ret" ::: "memory");
}
__attribute__((used, noinline)) static i32 child_ret(void) { return 0; }
__attribute__((used, noinline)) static i32 fork_impl(uptr *csp, uptr *crsp, uptr *prsp, u8 *cbase, u8 *pbase, usize sz, uptr *regs) 
{
	u8 *src = (u8 *)(regs + 6);
	usize copy_sz = (usize)(pbase + sz - src);
	u8 *dst = cbase + sz - copy_sz;
	memcpy(dst, src, copy_sz);
	*crsp = (uptr)dst;
	*prsp = (uptr)src;
	uptr *f = (uptr *)dst - 7;
	memcpy(f, regs, 6 * sizeof(uptr));
	f[6] = (uptr)child_ret;
	*csp = (uptr)f;
	return 1;
}
__attribute__((naked)) i32 arch_fork_stack(uptr *a U, uptr *b U, uptr *c U, u8 *d U, u8 *e U, usize f U) {
	ASM (PUSH "pushq %%rsp;call %P0;addq $8,%%rsp;" POP "ret" :: "i"(fork_impl) : "memory");
}
__attribute__((noreturn)) void arch_call_stack(uptr top, void (*fn)(void *), void *arg) {
	ASM("movq %0,%%rsp;call *%1;ud2" :: "r"(top & -16), "r"(fn), "D"(arg) : "memory");
	__builtin_unreachable();
}
