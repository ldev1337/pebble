#include "kernel.h"

static const char nm[58] = { 0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
 'q','w','e','r','t','y','u','i','o','p','[',']','\n',0,'a','s','d','f','g','h','j','k','l',';','\'','`',
 0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' ' };
static const char sm[58] = { 0,27,'!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
 'Q','W','E','R','T','Y','U','I','O','P','{','}','\n',0,'A','S','D','F','G','H','J','K','L',':','"','~',
 0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' ' };

/* Blocking read: PS/2 (scancode set 1) or COM1 (so `-nographic` works). */
int kb_getkey(void){
    static int shift, ctrl, caps, e0;
    con_sync();
    for (;;) {
        if (con_has_serial && (inb(0x3FD) & 1)) {
            int c = inb(0x3F8);
            if (c == '\r') c = '\n';
            if (c == 0x7F) c = '\b';
            return c;
        }
        if (!(inb(0x64) & 1)) { __asm__ volatile("pause"); continue; }
        u8 sc = inb(0x60);
        if (sc == 0xE0) { e0 = 1; continue; }
        int rel = sc & 0x80, code = sc & 0x7F, was_e0 = e0; e0 = 0;
        if (code == 0x2A || code == 0x36) { shift = !rel; continue; }
        if (code == 0x1D) { ctrl = !rel; continue; }
        if (rel) continue;
        if (code == 0x3A) { caps ^= 1; continue; }
        if (was_e0) {
            switch (code) {
            case 0x48: return KEY_UP;   case 0x50: return KEY_DOWN;
            case 0x4B: return KEY_LEFT; case 0x4D: return KEY_RIGHT;
            case 0x47: return KEY_HOME; case 0x4F: return KEY_END;
            case 0x53: return KEY_DEL;
            default: continue;
            }
        }
        if (code >= 58) continue;
        int c = shift ? sm[code] : nm[code];
        if (!c) continue;
        int isl = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (caps && isl) c ^= 0x20;
        if (ctrl && isl) c &= 0x1F;
        return c;
    }
}
