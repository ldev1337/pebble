#ifndef X86_64_TRAP_H
#define X86_64_TRAP_H
#include <stdint.h>

struct regs { uint64_t r15,r14,r13,r12,r11,r10,r9,r8,rdi,rsi,rbp,rbx,rdx,rcx,rax,vec,err,rip,cs,rflags,rsp,ss; };

#endif