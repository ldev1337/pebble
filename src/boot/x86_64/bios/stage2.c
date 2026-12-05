#include <stdint.h>

struct dap {
	uint8_t size;
	uint8_t zero;
	uint16_t count;
	uint16_t off;
	uint16_t seg;
	uint32_t lba_lo;
	uint32_t lba_hi;
} __attribute__((packed));

struct gdtr {
	uint16_t limit;
	uint32_t base;
} __attribute__((packed));

static const uint64_t gdt[4] = {
	0,
	0x00CF9A000000FFFFULL,
	0x00CF92000000FFFFULL,
	0x00AF9A000000FFFFULL
};

static const struct gdtr gdtr = { sizeof(gdt) - 1, (uint32_t)(uintptr_t)gdt };

static void fail(const char *s) __attribute__((noreturn));
static int bios_read(uint8_t drive, uint32_t lba, uint16_t count, uint16_t off, uint16_t seg);

__attribute__((noreturn)) void stage2_main(uint8_t drive) {
	uint8_t a20;
	__asm__ volatile("inb $0x92, %0" : "=a"(a20));
	a20 |= 2;
	__asm__ volatile("outb %0, $0x92" : : "a"(a20));

	if (bios_read(drive, 32, 1, 0x500, 0))
		fail("pebble: disk read error");

	uint32_t *sb = (uint32_t *)0x500;
	if (sb[0] != 0x42414C53U)
		fail("pebble: bad SlabFS superblock");

	uint32_t lba = sb[2];
	uint32_t sectors = sb[3];
	uint16_t seg = 0x1000;
	while (sectors > 0) {
		uint16_t chunk = sectors > 64 ? 64 : (uint16_t)sectors;
		if (bios_read(drive, lba, chunk, 0, seg))
			fail("pebble: disk read error");
		lba += chunk;
		sectors -= chunk;
		seg += (uint16_t)(chunk << 5);
	}

	uint64_t *pml4 = (uint64_t *)0x1000;
	uint64_t *pdpt = (uint64_t *)0x2000;
	uint64_t *pd   = (uint64_t *)0x3000;
	for (int i = 0; i < 512; i++) {
		pml4[i] = 0;
		pdpt[i] = 0;
		pd[i]   = ((uint64_t)i << 21) | 0x83ULL;
	}
	pml4[0] = 0x2003ULL;
	pdpt[0] = 0x3003ULL;

	__asm__ volatile(
		"cli\n\t"
		"lgdtl %0\n\t"
		"movl %%cr0, %%eax\n\t"
		"orl $1, %%eax\n\t"
		"movl %%eax, %%cr0\n\t"
		"ljmpl $0x08, $1f\n\t"
		".code32\n\t"
		"1:\n\t"
		"movw $0x10, %%ax\n\t"
		"movw %%ax, %%ds\n\t"
		"movw %%ax, %%es\n\t"
		"movw %%ax, %%ss\n\t"
		"movw %%ax, %%fs\n\t"
		"movw %%ax, %%gs\n\t"
		"movl %%cr4, %%eax\n\t"
		"orl $0x20, %%eax\n\t"
		"movl %%eax, %%cr4\n\t"
		"movl $0x1000, %%eax\n\t"
		"movl %%eax, %%cr3\n\t"
		"movl $0xC0000080, %%ecx\n\t"
		"rdmsr\n\t"
		"orl $0x100, %%eax\n\t"
		"wrmsr\n\t"
		"movl %%cr0, %%eax\n\t"
		"orl $0x80000000, %%eax\n\t"
		"movl %%eax, %%cr0\n\t"
		"ljmpl $0x18, $2f\n\t"
		"2:\n\t"
		"xorl %%eax, %%eax\n\t"
		"movw %%ax, %%ds\n\t"
		"movw %%ax, %%es\n\t"
		"movw %%ax, %%ss\n\t"
		"movl $0x10000, %%eax\n\t"
		"jmp *%%eax\n\t"
		".code16gcc"
		: : "m"(gdtr)
	);
	__builtin_unreachable();
}

static int bios_read(uint8_t drive, uint32_t lba, uint16_t count, uint16_t off, uint16_t seg) {
	struct dap d = { 16, 0, count, off, seg, lba, 0 };
	uint16_t ax = 0x4200, dx = drive, si = (uint16_t)(uintptr_t)&d;
	uint8_t err;
	__asm__ volatile(
		"pushl %%ebp\n\t"
		"int $0x13\n\t"
		"popl %%ebp\n\t"
		"setc %0"
		: "=qm"(err), "+a"(ax), "+d"(dx), "+S"(si)
		: "m"(d)
		: "cc", "memory"
	);
	return err;
}

__attribute__((noreturn)) static void fail(const char *s) {
	while (*s) {
		uint16_t ax = (uint16_t)(0x0E00U | (uint8_t)*s);
		__asm__ volatile("int $0x10" : "+a"(ax) : "b"((uint16_t)7));
		s++;
	}
	for (;;)
		__asm__ volatile("hlt");
}