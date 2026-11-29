/* Stage 1: MBR. Loads stage 2 (LBA 1..16) to 0x7E00 via INT13h extensions. */
.code16
.text
.globl _start
_start:
    cli
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $0x7C00, %sp
    sti
    movb %dl, drive
    movw $dap, %si
    movb $0x42, %ah
    int  $0x13
    jc   err
    movb drive, %dl
    ljmp $0, $0x7E00
err:
    movw $0x0E45, %ax          /* 'E' */
    xorw %bx, %bx
    int  $0x10
1:  hlt
    jmp  1b
dap:
    .byte 0x10, 0
    .word 16
    .word 0x7E00, 0
    .quad 1
drive:
    .byte 0
.org 510
    .word 0xAA55
