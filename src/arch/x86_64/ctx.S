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
