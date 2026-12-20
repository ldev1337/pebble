#include "../../arch/x86_64/io.h"
#include "kernel.h"

#define VGA ((volatile u16 *)0xB8000)

void console_init(void) {
    inb(0x3DA);
    outb(0x3C0, 0x30);
    u8 m = inb(0x3C1);
    inb(0x3DA);
    outb(0x3C0, 0x30);
    outb(0x3C0, m & ~8);
}
void console_cell(int index, u16 value) { VGA[index] = value; }
void console_cursor(int pos) {
    outb(0x3D4, 14);
    outb(0x3D5, (u8)(pos >> 8));
    outb(0x3D4, 15);
    outb(0x3D5, (u8)pos);
}