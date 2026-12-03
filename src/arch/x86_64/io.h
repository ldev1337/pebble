#ifndef X86_64_IO_H
#define X86_64_IO_H
#include <stddef.h>
#include <stdint.h>

static inline void     outb (uint16_t p, uint8_t v)            { __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline uint8_t  inb  (uint16_t p)                       { uint8_t v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void     outw (uint16_t p, uint16_t v)           { __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline uint16_t inw  (uint16_t p)                       { uint16_t v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void     insw (uint16_t p, void *b, size_t n)    { __asm__ volatile("rep insw":"+D"(b),"+c"(n):"d"(p):"memory"); }
static inline void     outsw(uint16_t p,const void *b,size_t n){__asm__ volatile("rep outsw":"+S"(b),"+c"(n):"d"(p):"memory");}
#endif