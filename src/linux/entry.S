/* Ring-3 entry/exit. A trap from user mode lands on the small static entry stack (mapped in every
 * address space), switches back to the kernel CR3 and copies the frame to the caller of user_enter. */
.text
/* void user_enter(struct regs *r, u64 *pml4): run until the next trap, which is left in *r */
.globl user_enter
user_enter:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushq %rdi
    movq %rsp, ksp(%rip)
    movq %cr3, %rax
    movq %rax, kcr3(%rip)
    movq %rsi, %rdx
    movq %rdi, %rsi
    leaq ustack_top-176(%rip), %rdi
    movq %rdi, %rsp
    movl $22, %ecx
    rep movsq
    movq %rdx, %cr3
    jmp isr_return
.globl user_trap
user_trap:
    movq kcr3(%rip), %rax
    movq %rax, %cr3
    movq %rsp, %rsi
    movq ksp(%rip), %rsp
    popq %rdi
    movl $22, %ecx
    rep movsq
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
/* SYSCALL does not switch stacks; build the same frame an interrupt would (vector 128) */
.globl syscall_entry
syscall_entry:
    movq %rsp, ursp(%rip)
    leaq ustack_top(%rip), %rsp
    pushq $0x1B
    pushq ursp(%rip)
    pushq %r11
    pushq $0x23
    pushq %rcx
    pushq $0
    pushq $128
    jmp isr_common

.bss
.balign 16
    .skip 512
.globl ustack_top
ustack_top:
ksp: .skip 8
kcr3: .skip 8
ursp: .skip 8
