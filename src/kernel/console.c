#include "kernel.h"
#define VGA  ((volatile u16 *)0xB8000)
#define COLS 80
#define ROWS 25

static int pos;
static u8 attr = 0x07;
static int mute;
int con_has_serial;
unsigned con_scrolls;
static char *cap; static size_t cap_n, cap_cap; static int capturing;

static void serial_putc(char c){
    if (!con_has_serial) return;
    int t = 100000;
    while (!(inb(0x3FD) & 0x20) && --t) ;
    outb(0x3F8, (u8)c);
}
void con_init(void){
    outb(0x3FF, 0xAE); con_has_serial = inb(0x3FF) == 0xAE;       /* scratch-register UART probe */
    outb(0x3F9, 0); outb(0x3FB, 0x80); outb(0x3F8, 1); outb(0x3F9, 0);   /* 115200 8N1 */
    outb(0x3FB, 3); outb(0x3FA, 0xC7); outb(0x3FC, 0x0B);
    con_clear();
}
void con_sync(void){
    outb(0x3D4, 14); outb(0x3D5, (u8)(pos >> 8));
    outb(0x3D4, 15); outb(0x3D5, (u8)pos);
}
void con_clear(void){
    for (int i = 0; i < ROWS * COLS; i++) VGA[i] = (u16)(attr << 8) | ' ';
    pos = 0; con_sync();
}
void con_setcolor(int fg, int bg){ attr = (u8)((bg << 4) | fg); }
int  con_getpos(void){ return pos; }
void con_setpos(int p){ pos = p < 0 ? 0 : p >= ROWS * COLS ? ROWS * COLS - 1 : p; con_sync(); }
void con_serial_mute(int m){ mute = m; }

static void scroll(void){
    for (int i = 0; i < (ROWS - 1) * COLS; i++) VGA[i] = VGA[i + COLS];
    for (int i = (ROWS - 1) * COLS; i < ROWS * COLS; i++) VGA[i] = (u16)(attr << 8) | ' ';
    pos -= COLS; con_scrolls++;
}
void kputc(int c){
    if (capturing) {
        if (cap_n + 1 >= cap_cap) {
            size_t nc = cap_cap ? cap_cap * 2 : 512;
            char *nb = krealloc(cap, nc);
            if (!nb) return;
            cap = nb; cap_cap = nc;
        }
        cap[cap_n++] = (char)c; return;
    }
    if (!mute) { if (c == '\n') serial_putc('\r'); serial_putc((char)c); }
    switch (c) {
    case '\n': pos += COLS - pos % COLS; break;
    case '\r': pos -= pos % COLS; break;
    case '\b': if (pos > 0) pos--; break;
    case '\t': pos += 4 - pos % 4; break;
    default:   VGA[pos++] = (u16)(attr << 8) | (u8)c;
    }
    while (pos >= ROWS * COLS) scroll();
}
void kputs(const char *s){ while (*s) kputc(*s++); }

void con_capture_begin(void){ cap = 0; cap_n = cap_cap = 0; capturing = 1; }
char *con_capture_end(size_t *n){ capturing = 0; *n = cap_n; char *r = cap; cap = 0; return r; }
