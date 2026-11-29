.section .text.entry, "ax"
.globl _start
_start:
    cli
    cld
    leaq stack_top(%rip), %rsp
    leaq __bss_start(%rip), %rdi
    leaq __bss_end(%rip), %rcx
    subq %rdi, %rcx
    xorl %eax, %eax
    rep stosb
    call kmain
1:  hlt
    jmp 1b

/* CPU exception stubs: stack = [vec][err][rip]... */
.macro ISR n
isr\n:
 .if (\n == 8) || ((\n >= 10) && (\n <= 14)) || (\n == 17) || (\n == 21) || (\n == 30)
 .else
    pushq $0
 .endif
    pushq $\n
    jmp isr_common
.endm
.irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    ISR \n
.endr
isr_common:
    movq  (%rsp), %rdi
    movq 8(%rsp), %rsi
    movq 16(%rsp), %rdx
    andq $-16, %rsp
    call exc_handler
1:  hlt
    jmp 1b

.section .rodata
.globl isr_table
.balign 8
isr_table:
.irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    .quad isr\n
.endr

.bss
.balign 4096
stack_bottom: .skip 65536
stack_top:
