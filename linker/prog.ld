/* ELF64 user programs: ET_EXEC, linked at 16 MiB, one RWX PT_LOAD (no ELF header mapped). */
ENTRY(_start)
PHDRS { image PT_LOAD FLAGS(7); }
SECTIONS
{
    . = 0x1000000;
    .text   : { *(.text._start) *(.text .text.*) } :image
    .rodata : { *(.rodata .rodata.*) } :image
    .data   : { *(.data .data.*) } :image
    .bss    : { *(.bss .bss.*) *(COMMON) } :image
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
