#define ERR "pebble: disk read error"

struct dap { u8 size, zero; u16 count, off, seg; u32 lba_lo, lba_hi; } __attribute__((packed));
struct gdtr { u16 limit; u32 base; } __attribute__((packed));

static const u64 gdt[4] = {0, 0x00CF9A000000FFFF, 0x00CF92000000FFFF, 0x00AF9A000000FFFF};
static const struct gdtr gdtr = {sizeof gdt - 1, (u32)(uptr)gdt};

static void fail(const char *) __attribute__((noreturn));
static int bios_read(u8, u32, u16, u16, u16);

__attribute__((noreturn)) void stage2_main(u8 drive) {
	u8 a20;
	ASM("inb $0x92,%0" : "=a"(a20));
	a20 |= 2;
	ASM("outb %0,$0x92" :: "a"(a20));

	if (bios_read(drive, 32, 1, 0x500, 0)) fail(ERR);
	u32 *sb = (u32 *)0x500;
	if (*sb != 0x42414C53) fail("pebble: bad SlabFS superblock");

	u32 lba = sb[2], sectors = sb[3];
	u16 seg = 0x1000;
	while (sectors) {
		u16 chunk = sectors > 64 ? 64 : sectors;
		if (bios_read(drive, lba, chunk, 0, seg)) fail(ERR);
		lba += chunk; sectors -= chunk; seg += chunk << 5;
	}

	u64 *pml4 = (u64 *)0x1000, *pdpt = (u64 *)0x2000, *pd = (u64 *)0x3000;
	for (int i = 0; i < 512; i++)
		pml4[i] = pdpt[i] = 0, pd[i] = (u64)i << 21 | 0x83;
	*pml4 = 0x2003; *pdpt = 0x3003;

	ASM(
		"cli;lgdtl %0;movl %%cr0,%%eax;orl $1,%%eax;movl %%eax,%%cr0;ljmpl $8,$1f;.code32;1:"
		"movw $16,%%ax;movw %%ax,%%ds;movw %%ax,%%es;movw %%ax,%%ss;movw %%ax,%%fs;movw %%ax,%%gs;"
		"movl %%cr4,%%eax;orl $0x20,%%eax;movl %%eax,%%cr4;"
		"movl $0x1000,%%eax;movl %%eax,%%cr3;"
		"movl $0xC0000080,%%ecx;rdmsr;orl $0x100,%%eax;wrmsr;"
		"movl %%cr0,%%eax;orl $0x80000000,%%eax;movl %%eax,%%cr0;ljmpl $0x18,$2f;2:"
		"xorl %%eax,%%eax;movw %%ax,%%ds;movw %%ax,%%es;movw %%ax,%%ss;"
		"movl $0x10000,%%eax;jmp *%%eax;.code16gcc"
		:: "m"(gdtr));
	__builtin_unreachable();
}

static int bios_read(u8 drive, u32 lba, u16 count, u16 off, u16 seg) {
	struct dap d = {16, 0, count, off, seg, lba, 0};
	u16 ax = 0x4200, dx = drive, si = (uptr)&d;
	u8 err;
	ASM("pushl %%ebp;int $0x13;popl %%ebp;setc %0"
	    : "=qm"(err), "+a"(ax), "+d"(dx), "+S"(si) : "m"(d) : "cc", "memory");
	return err;
}

__attribute__((noreturn)) static void fail(const char *s) {
	for (; *s; s++) {
		u16 ax = 0x0E00 | (u8)*s;
		ASM("int $0x10" : "+a"(ax) : "b"(7));
	}
	for (;;) ASM("hlt");
}