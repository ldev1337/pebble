#include "../../arch/x86_64/io.h"
#include "kernel.h"
/* PS/2 keyboard (scancode set 1) and COM1, both IRQ-driven, feeding input_key(). */
static int uart;

void input_init(void) {
    outb(0x3FF, 0xAE);
    uart = inb(0x3FF) == 0xAE;
    if (uart) {
        outb(0x3F9, 0);
        outb(0x3FB, 0x80);
        outb(0x3F8, 1);
        outb(0x3F9, 0);
        outb(0x3FB, 3);
        outb(0x3FA, 0xC7);
        outb(0x3FC, 0x0B);
        outb(0x3F9, 1);
    }
    /* make sure the 8042 delivers IRQ1 */
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++);
    outb(0x64, 0x20);
    for (int i = 0; i < 100000 && !(inb(0x64) & 1); i++);
    u8 cmd = inb(0x60) | 1;
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++);
    outb(0x64, 0x60);
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++);
    outb(0x60, cmd);
    while (inb(0x64) & 1) inb(0x60);
}
void console_write(const char *b, usize n) {
    if (!uart) return;
    for (usize i = 0; i < n; i++) {
        if (b[i] == '\n') {
            int t = 20000;
            while (!(inb(0x3FD) & 0x20) && --t);
            outb(0x3F8, '\r');
        }
        int t = 20000;
        while (!(inb(0x3FD) & 0x20) && --t);
        outb(0x3F8, (u8)b[i]);
    }
}

static const char nm[58] = {0,    27,  '1', '2', '3', '4', '5', '6', '7', '8', '9',  '0', '-', '=',  '\b',
                            '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p',  '[', ']', '\n', 0,
                            'a',  's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0,   '\\', 'z',
                            'x',  'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,   '*',  0,   ' '};
static const char sm[58] = {0,    27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+',  '\b',
                            '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0,
                            'A',  'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0,   '|',  'Z',
                            'X',  'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0,   '*', 0,   ' '};

void kbd_irq(void) {
    static int shift, ctrl, caps, e0;
    while (inb(0x64) & 1) {
        if (inb(0x64) & 0x20) {
            inb(0x60);
            continue;
        } /* mouse byte */
        u8 sc = inb(0x60);
        if (sc == 0xE0) {
            e0 = 1;
            continue;
        }
        int rel = sc & 0x80, code = sc & 0x7F, was = e0;
        e0 = 0;
        if (code == 0x2A || code == 0x36) {
            shift = !rel;
            continue;
        }
        if (code == 0x1D) {
            ctrl = !rel;
            continue;
        }
        if (rel) continue;
        if (code == 0x3A) {
            caps ^= 1;
            continue;
        }
        if (code >= 0x3B && code <= 0x44 && !was) {
            input_key(KEY_F1 + code - 0x3B);
            continue;
        }
        if (was) {
            switch (code) {
            case 0x48: input_key(KEY_UP); break;
            case 0x50: input_key(KEY_DOWN); break;
            case 0x4B: input_key(KEY_LEFT); break;
            case 0x4D: input_key(KEY_RIGHT); break;
            case 0x47: input_key(KEY_HOME); break;
            case 0x4F: input_key(KEY_END); break;
            case 0x53: input_key(KEY_DEL); break;
            case 0x49: input_key(KEY_PGUP); break;
            case 0x51: input_key(KEY_PGDN); break;
            case 0x52: input_key(KEY_INS); break;
            }
            continue;
        }
        if (code >= 58) continue;
        int c = shift ? sm[code] : nm[code];
        if (!c) continue;
        int isl = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (caps && isl) c ^= 0x20;
        if (ctrl && isl) c &= 0x1F;
        input_key(c);
    }
}

/* COM1: also decodes ANSI arrow/home/end/pgup/pgdn so `-nographic` is fully usable */
void serial_irq(void) {
    static int st;
    static int num;
    while (uart && (inb(0x3FD) & 1)) {
        int c = inb(0x3F8);
        if (st == 0) {
            if (c == 27) {
                st = 1;
                continue;
            }
            if (c == '\r') c = '\n';
            if (c == 0x7F) c = '\b';
            input_key(c);
            continue;
        }
        if (st == 1) {
            if (c == '[' || c == 'O') {
                st = 2;
                num = 0;
                continue;
            }
            st = 0;
            input_key(27);
            input_key(c);
            continue;
        }
        if (c >= '0' && c <= '9') {
            num = num * 10 + (c - '0');
            continue;
        }
        st = 0;
        switch (c) {
        case 'A': input_key(KEY_UP); break;
        case 'B': input_key(KEY_DOWN); break;
        case 'C': input_key(KEY_RIGHT); break;
        case 'D': input_key(KEY_LEFT); break;
        case 'H': input_key(KEY_HOME); break;
        case 'F': input_key(KEY_END); break;
        case '~':
            input_key(num == 3   ? KEY_DEL
                      : num == 5 ? KEY_PGUP
                      : num == 6 ? KEY_PGDN
                      : num == 1 ? KEY_HOME
                      : num == 4 ? KEY_END
                      : num == 2 ? KEY_INS
                                 : 0);
            break;
        default: break;
        }
    }
}
