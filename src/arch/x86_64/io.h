#ifndef X86_64_IO_H
#define X86_64_IO_H

static inline void outb (u16 p, u8 v)                 { __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8   inb  (u16 p)                       { u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void outl (u16 p, u32 v)                { __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline u32  inl  (u16 p)                       { u32 v; __asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void outw (u16 p, u16 v)                { __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline u16  inw  (u16 p)                       { u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void insw (u16 p, void *b, usize n)     { __asm__ volatile("rep insw":"+D"(b),"+c"(n):"d"(p):"memory"); }
static inline void outsw(u16 p,const void *b,usize n) {__asm__ volatile("rep outsw":"+S"(b),"+c"(n):"d"(p):"memory");}
#endif