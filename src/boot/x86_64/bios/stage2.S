/* Stage 2: read SlabFS superblock, load kernel to 0x10000, build identity map
 * (1 GiB, 2 MiB pages), switch real -> protected -> long mode, jump to kernel.
 * Scratch: superblock @0x500, page tables @0x1000..0x3FFF.                    */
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
    inb  $0x92, %al            /* fast A20 */
    orb  $2, %al
    outb %al, $0x92

    movl $32, dap_lba          /* superblock */
    movw $1, dap_cnt
    movw $0x500, dap_off
    movw $0, dap_seg
    call rd
    cmpl $0x42414C53, 0x500
    jne  bad_magic

    movl 0x508, %eax           /* kernel_lba */
    movl 0x50C, %ecx           /* kernel_sectors */
    movw $0, dap_off
    movw $0x1000, dap_seg      /* 0x1000:0 = 0x10000 */
1:  testl %ecx, %ecx
    jz   3f
    movl %ecx, %edx
    cmpl $64, %edx
    jbe  2f
    movl $64, %edx             /* 32 KiB chunks never cross a 64K segment */
2:  movl %eax, dap_lba
    movw %dx, dap_cnt
    pushl %eax
    pushl %ecx
    pushl %edx
    call rd
    popl %edx
    popl %ecx
    popl %eax
    addl %edx, %eax
    subl %edx, %ecx
    shll $5, %edx              /* sectors * 32 = paragraphs */
    addw %dx, dap_seg
    jmp  1b
3:
    cld                        /* page tables */
    movw $0x1000, %di
    xorl %eax, %eax
    movw $0xC00, %cx
    rep stosl
    movl $0x2003, 0x1000       /* PML4[0] -> PDPT */
    movl $0x3003, 0x2000       /* PDPT[0] -> PD   */
    movw $0x3000, %di
    movl $0x83, %eax           /* P|RW|PS */
    movw $512, %cx
4:  movl %eax, (%di)
    addl $0x200000, %eax
    addw $8, %di
    loop 4b

    cli
    lgdtl gdtr
    movl %cr0, %eax
    orl  $1, %eax
    movl %eax, %cr0
    ljmpl $0x08, $pm32

rd:
    movw $dap, %si
    movb drive, %dl
    movb $0x42, %ah
    int  $0x13
    jc   disk_err
    ret
bad_magic:
    movw $msg_magic, %si
    jmp  fail
disk_err:
    movw $msg_disk, %si
fail:
    lodsb
    testb %al, %al
    jz   hang
    movb $0x0E, %ah
    movw $7, %bx
    int  $0x10
    jmp  fail
hang:
    hlt
    jmp  hang

.code32
pm32:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs
    movl %cr4, %eax
    orl  $0x20, %eax           /* PAE */
    movl %eax, %cr4
    movl $0x1000, %eax
    movl %eax, %cr3
    movl $0xC0000080, %ecx     /* EFER.LME */
    rdmsr
    orl  $0x100, %eax
    wrmsr
    movl %cr0, %eax
    orl  $0x80000000, %eax     /* PG */
    movl %eax, %cr0
    ljmp $0x18, $lm64

.code64
lm64:
    xorl %eax, %eax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl $0x10000, %eax
    jmp  *%rax

.code16
.balign 8
gdt:
    .quad 0
    .quad 0x00CF9A000000FFFF   /* 0x08 code32 */
    .quad 0x00CF92000000FFFF   /* 0x10 data   */
    .quad 0x00AF9A000000FFFF   /* 0x18 code64 */
gdt_end:
gdtr:
    .word gdt_end - gdt - 1
    .long gdt
dap:
    .byte 0x10, 0
dap_cnt: .word 0
dap_off: .word 0
dap_seg: .word 0
dap_lba: .quad 0
drive:   .byte 0
msg_magic: .asciz "pebble: bad SlabFS superblock"
msg_disk:  .asciz "pebble: disk read error"
.org 8192
