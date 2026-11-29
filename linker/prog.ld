/* Position-independent ELF64 (ET_DYN) programs: linked at 0, relocated by the kernel loader. */
ENTRY(_start)
SECTIONS
{
    . = 0;
    .text         : { *(.text._start) *(.text .text.*) }
    .rodata       : { *(.rodata .rodata.*) }
    .data.rel.ro  : { *(.data.rel.ro*) }
    .dynamic      : { *(.dynamic) }
    .data         : { *(.data .data.*) *(.got*) }
    .bss          : { *(.bss .bss.*) *(COMMON) }
    .rela.dyn     : { *(.rela.*) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.interp) *(.dynsym) *(.dynstr) *(.hash) *(.gnu.hash) }
}
