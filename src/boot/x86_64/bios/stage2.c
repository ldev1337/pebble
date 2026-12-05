static const u64 gdt[]={0,0xCF9A000000FFFF,0xCF92000000FFFF,0xAF9A000000FFFF};
static const struct __attribute((packed)){u16 l;u32 b;}gdtr={31,(u32)gdt};

__attribute((noreturn))static void fail(const char*s){
	while(*s){u16 a=0xE00|(u8)*s++;__asm__ volatile("int $0x10":"+a"(a):"b"(7));}
	for(;;)__asm__("hlt");
}

static void bios_read(u8 d,u32 l,u16 c,u16 o,u16 s){
	u16 p[8]={16,c,o,s,l,l>>16},a=0x4200,x=d,i=(u32)p;
	u8 e;
	__asm__ volatile("pushl %%ebp;int $0x13;popl %%ebp;setc %0":"=qm"(e),"+a"(a),"+d"(x),"+S"(i):"m"(p):"cc","memory");
	if(e)fail("pebble: disk read error");
}

__attribute((noreturn))void stage2_main(u8 d){
	__asm__("in $0x92,%%al;or $2,%%al;out %%al,$0x92":::"eax");
	bios_read(d,32,1,0x500,0);
	u32*s=(u32*)0x500;
	if(*s!=0x42414C53)fail("pebble: bad SlabFS superblock");
	for(u32 l=s[2],n=s[3],g=0x1000,c;n;l+=c,n-=c,g+=c<<5)bios_read(d,l,c=n>64U?64U:n,0,g);
	u64*p=(u64*)0x1000;
	for(int i=0;i<512;i++)p[i]=p[i+512]=0,p[i+1024]=(u64)i<<21|0x83;
	*p=0x2003;p[512]=0x3003;
	__asm__(
		"cli;lgdtl %0;mov %%cr0,%%eax;or $1,%%eax;mov %%eax,%%cr0;ljmpl $8,$1f;"
		".code32;1:mov $16,%%ax;mov %%ax,%%ds;mov %%ax,%%es;mov %%ax,%%ss;mov %%ax,%%fs;mov %%ax,%%gs;"
		"mov %%cr4,%%eax;or $32,%%eax;mov %%eax,%%cr4;mov $0x1000,%%eax;mov %%eax,%%cr3;"
		"mov $0xC0000080,%%ecx;rdmsr;or $256,%%eax;wrmsr;mov %%cr0,%%eax;or $0x80000000,%%eax;mov %%eax,%%cr0;"
		"ljmpl $24,$2f;2:xor %%eax,%%eax;mov %%ax,%%ds;mov %%ax,%%es;mov %%ax,%%ss;mov $0x10000,%%eax;jmp *%%eax;.code16gcc"
		::"m"(gdtr)
	);
	__builtin_unreachable();
}