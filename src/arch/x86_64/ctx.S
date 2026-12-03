/* Architecture task context: SysV callee-saved registers and initial return address. */
.text
.globl arch_context_init
arch_context_init:
    andq $-16, %rsi
    subq $64, %rsi
    movq $0, 0(%rsi)
    movq $0, 8(%rsi)
    movq $0, 16(%rsi)
    movq $0, 24(%rsi)
    movq $0, 32(%rsi)
    movq $0, 40(%rsi)
    movq %rdx, 48(%rsi)
    movq $0, 56(%rsi)
    movq %rsi, (%rdi)
    ret
.globl arch_context_switch
arch_context_switch:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, (%rdi)
    movq %rsi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret

/* Clone the active C stack. Parent returns 1; the copy returns 0 at the same call site. */
.globl arch_fork_stack
arch_fork_stack:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rdi, %r12                 /* child saved_sp */
    movq %rsi, %r13                 /* child rsp output */
    movq %rdx, %r14                 /* parent rsp output */
    movq %rcx, %r15                 /* child stack base */
    leaq 48(%rsp), %r10             /* active parent rsp (return address) */
    leaq (%r8,%r9), %r11            /* parent stack top */
    subq %r10, %r11                 /* bytes to copy */
    leaq (%r15,%r9), %rbp           /* child stack top */
    movq %rbp, %rbx
    subq %r11, %rbx                 /* child rsp */
    movq %rbx, %rdi
    movq %r10, %rsi
    movq %r11, %rcx
    cld
    rep movsb
    movq %rbx, (%r13)
    movq %r10, (%r14)
    leaq -56(%rbx), %rax
    movq %rax, (%r12)
    movq 0(%rsp), %rdx
    movq %rdx, 0(%rax)
    movq 8(%rsp), %rdx
    movq %rdx, 8(%rax)
    movq 16(%rsp), %rdx
    movq %rdx, 16(%rax)
    movq 24(%rsp), %rdx
    movq %rdx, 24(%rax)
    movq 32(%rsp), %rdx
    movq %rdx, 32(%rax)
    movq 40(%rsp), %rdx
    movq %rdx, 40(%rax)
    leaq arch_fork_child_return(%rip), %rdx
    movq %rdx, 48(%rax)
    movl $1, %eax
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.globl arch_fork_child_return
arch_fork_child_return:
    xorl %eax, %eax
    ret

/* Enter a C function on a fresh stack; used by exec after the old stack is abandoned. */
.globl arch_call_stack
arch_call_stack:
    movq %rdi, %rsp
    andq $-16, %rsp
    movq %rdx, %rdi
    call *%rsi
    ud2
