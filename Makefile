# Pebble: minimal OS. Needs: gcc, binutils (as, ld, objcopy), make. Optional: qemu.
ARCH    ?= x86_64
PLATFORM ?= $(ARCH)_pc
CC      ?= gcc
LD      ?= ld
OBJCOPY ?= objcopy
AS      ?= as
HOSTCC  ?= cc
QEMU     ?= qemu-system-$(ARCH)
KVM      ?= $(shell [ -w /dev/kvm ] && echo 1 || echo 0)
KVMFLAGS := $(if $(filter 1,$(KVM)),-enable-kvm -cpu host)

B       := build
LTOFLAGS := -flto
CFLAGS  := -std=c99 -Os $(LTOFLAGS) -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -ffreestanding -fno-builtin -fno-pic -fno-pie \
           -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables \
           -mno-red-zone -mgeneral-regs-only -mcmodel=small -m64 -Iinclude -include include/types.h
KCFLAGS := $(CFLAGS) -Isrc/kernel
PCFLAGS := $(CFLAGS) -fPIE -fno-plt -fvisibility=hidden -Wno-unused-function

LDWARN  := $(shell $(LD) --help 2>/dev/null | grep -q no-warn-rwx-segments && echo --no-warn-rwx-segments)
comma   := ,
WLDWARN := $(if $(LDWARN),-Wl$(comma)$(LDWARN))

KSRC    := $(wildcard src/kernel/*.c src/arch/$(ARCH)/*.c src/arch/$(ARCH)/lib/*.c src/platform/$(PLATFORM)/*.c)
KASM    := $(wildcard src/arch/$(ARCH)/*.S)
KOBJ    := $(patsubst src/%.c,$(B)/k/%.o,$(KSRC)) $(patsubst src/%.S,$(B)/k/%.o,$(KASM))
PLIBSRC := $(wildcard src/arch/$(ARCH)/lib/*.c)
PLIBOBJ := $(patsubst src/arch/$(ARCH)/lib/%.c,$(B)/lib/%.o,$(PLIBSRC))
PROGS   := hello args fib seq yes sleep wc grep head cp mv mkdir rm calc hexdump ps top free uptime \
           peek poke crash tdemo spin bench edit tetris life procinfo tee sh exit cp437 lsblk blkid fdisk
PBIN    := $(addprefix $(B)/prog/,$(PROGS))

# user stack size per program (bytes); omitted = kernel floor (8 KiB). Stored in PT_GNU_STACK.
STK_sh := 32768
STK_cp := 12288
STK_mv := 12288
stk     = $(if $(STK_$(1)),-Wl$(comma)-z$(comma)stack-size=$(STK_$(1)))

all: $(B)/pebble.img

$(B)/k/%.o: src/%.c $(wildcard src/kernel/*.h src/arch/$(ARCH)/*.h include/*.h) | $(B)/k $(B)/k/kernel $(B)/k/arch/$(ARCH) $(B)/k/arch/$(ARCH)/lib $(B)/k/platform/$(PLATFORM)
	$(CC) $(KCFLAGS) -include src/kernel/kernel.h -c $< -o $@

$(B)/k/%.o: src/%.S | $(B)/k $(B)/k/arch/$(ARCH)
	$(CC) $(KCFLAGS) -c $< -o $@

# GCC driver is required for the LTO linker plugin.
$(B)/kernel.elf: $(KOBJ) linker/kernel.ld
	$(CC) $(KCFLAGS) -nostdlib -static -no-pie -Wl,-m,elf_$(ARCH) -Wl,-z,noexecstack $(WLDWARN) -Wl,-T,linker/kernel.ld -o $@ $(KOBJ)

$(B)/kernel.bin: $(B)/kernel.elf
	$(OBJCOPY) -O binary -j .text -j .rodata -j .data $< $@

# Boot stages: link to ELF, then extract ONLY .text (newer binutils add .note.gnu.property, which
# `ld --oformat binary` would drag into the image and break the exact 512 / 8192 byte sizes).
$(B)/boot/stage1.bin: src/boot/$(ARCH)/bios/stage1.S | $(B)/boot
	$(AS) --64 -o $(B)/boot/stage1.o $<
	$(LD) -m elf_$(ARCH) -Ttext=0x7C00 -o $(B)/boot/stage1.elf $(B)/boot/stage1.o
	$(OBJCOPY) -O binary -j .text $(B)/boot/stage1.elf $@
	@test `wc -c < $@` -eq 512 || { echo "stage1 must be 512 bytes, got `wc -c < $@`"; exit 1; }

$(B)/boot/stage2.bin: src/boot/$(ARCH)/bios/stage2.c include/types.h | $(B)/boot
	$(CC) -m32 -m16 -march=i386 -Os -ffreestanding -fno-builtin -fno-pic -fno-pie \
	      -fno-stack-protector -fno-toplevel-reorder -fomit-frame-pointer -Iinclude -include include/types.h -c $< -o $(B)/boot/stage2.o
	$(LD) -m elf_i386 -N -Ttext=0x7E00 -e stage2_main -o $(B)/boot/stage2.elf $(B)/boot/stage2.o
	$(OBJCOPY) -O binary -j .text -j .rodata -j .data $(B)/boot/stage2.elf $@
	@test `wc -c < $@` -le 8192 || { echo "stage2 larger than 16 sectors"; exit 1; }

$(B)/prog/%.o: src/prog/%.c src/prog/ulib.h include/kapi.h include/types.h | $(B)/prog
	$(CC) $(PCFLAGS) -c $< -o $@

$(B)/lib/%.o: src/arch/$(ARCH)/lib/%.c src/prog/ulib.h include/kapi.h include/types.h | $(B)/lib
	$(CC) $(PCFLAGS) -include src/prog/ulib.h -c $< -o $@

# Userspace ELF links also go through GCC for LTO.
$(B)/prog/sh: $(B)/prog/sh.o $(B)/prog/parser.o $(B)/prog/start.o $(PLIBOBJ) linker/prog.ld
	$(CC) $(PCFLAGS) -pie -nostdlib -Wl,--no-dynamic-linker -Wl,-z,noexecstack -Wl,-z,norelro -Wl,-z,max-page-size=0x1000 $(WLDWARN) $(call stk,sh) -Wl,-T,linker/prog.ld -o $@ $(B)/prog/sh.o $(B)/prog/parser.o $(B)/prog/start.o $(PLIBOBJ)

$(B)/prog/%: $(B)/prog/%.o $(B)/prog/start.o $(PLIBOBJ) linker/prog.ld
	$(CC) $(PCFLAGS) -pie -nostdlib -Wl,--no-dynamic-linker -Wl,-z,noexecstack -Wl,-z,norelro -Wl,-z,max-page-size=0x1000 $(WLDWARN) $(call stk,$*) -Wl,-T,linker/prog.ld -o $@ $< $(B)/prog/start.o $(PLIBOBJ)

$(B)/mkimage: tools/mkimage.c include/slab.h include/types.h | $(B)
	$(HOSTCC) -O2 -Wall -Iinclude -include include/types.h -o $@ $<

$(B)/root: $(PBIN) $(shell find rootfs -type f)
	rm -rf $@ && mkdir -p $@ && cp -r rootfs/. $@/ && mkdir -p $@/os/prog $@/data && cp $(PBIN) $@/os/prog/
	yes 'pebble slab data block' | head -c 1048576 > $@/data/blob.bin
	touch $@

$(B)/pebble.img: $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/mkimage $(B)/root
	$(B)/mkimage $@ $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/root

$(B) $(B)/k $(B)/k/kernel $(B)/k/arch/$(ARCH) $(B)/k/arch/$(ARCH)/lib $(B)/k/platform/$(PLATFORM) $(B)/boot $(B)/prog $(B)/lib:
	mkdir -p $@

CACHE ?= writeback
EXTRA_DRIVES ?=

run: $(B)/pebble.img
	$(QEMU) -drive file=$<,format=raw,if=ide,cache=$(CACHE) $(EXTRA_DRIVES) -m 32M -smp 1 $(KVMFLAGS) -serial stdio

run-nox: $(B)/pebble.img
	$(QEMU) -drive file=$<,format=raw,if=ide,cache=$(CACHE) $(EXTRA_DRIVES) -m 32M -smp 1 $(KVMFLAGS) -nographic

run-multi: $(B)/pebble.img
	@test -f build/disk1.img || truncate -s 32M build/disk1.img
	$(QEMU) -drive file=$<,format=raw,if=ide,cache=$(CACHE) -drive file=build/disk1.img,format=raw,if=ide,index=1,cache=$(CACHE) -m 32M -smp 1 $(KVMFLAGS)
clean:
	rm -rf $(B)

.PHONY: all run run-nox run-multi clean

# Host-side tests: the real scheduler/pipes/ELF loader/SlabFS/shell run in a process (no QEMU needed)
$(B)/host_test: tests/host_test.c tests/rename.h include/types.h $(wildcard src/kernel/*.c src/kernel/*.h src/arch/$(ARCH)/* src/arch/$(ARCH)/lib/*.c src/platform/$(PLATFORM)/*)
	$(HOSTCC) -std=gnu11 -O1 -g -w -no-pie -fno-pic -mno-red-zone -fno-builtin -DHOSTTEST -include include/types.h -include tests/rename.h -Iinclude -Isrc/kernel -o $@ tests/host_test.c src/arch/$(ARCH)/ctx.c

test: $(B)/pebble.img $(B)/host_test
	@cp $(B)/pebble.img $(B)/test.img
	@timeout 120 $(B)/host_test $(B)/test.img < tests/commands.txt  > $(B)/t1.log 2>&1; echo "run1 exit=$$?"
	@timeout 60  $(B)/host_test $(B)/test.img < tests/commands2.txt > $(B)/t2.log 2>&1; echo "run2 (second boot) exit=$$?"
	@timeout 60  $(B)/host_test $(B)/test.img < tests/commands3.txt > $(B)/t3.log 2>&1; echo "run3 (editor/panes) exit=$$?"
	@timeout 60  $(B)/host_test $(B)/test.img < tests/commands4.txt > $(B)/t4.log 2>&1; echo "run4 (tetris) exit=$$?"
	@sh tests/check.sh $(B)

.PHONY: test

image-size: $(B)/pebble.img $(B)/kernel.bin
	@printf '\nKernel and image sizes\n'
	@for file in $(B)/kernel.bin $(B)/pebble.img; do size=$$(stat -c '%s' $$file); human=$$(numfmt --to=iec-i --suffix=B $$size); printf '%-20s %12s\n' $$file $$human; done

prog-size: $(PBIN)
	@printf '\nProgram binary sizes\n'
	@for file in $(PBIN); do size=$$(stat -c '%s' $$file); human=$$(numfmt --to=iec-i --suffix=B $$size); name=$${file##*/}; printf '%-20s %12s\n' $$name $$human; done

size: image-size prog-size

loc:
	@printf "  %-42s %8s\n" "Folder (nested folders listed separately)" "LoC"; \
	printf "  %42s %8s\n" "------------------------------------------" "--------"; \
	git ls-files 'src/*.c' 'src/*.S' 'src/*.h' 'include/*.c' 'include/*.S' 'include/*.h' | xargs awk ' \
	function count_line(s, i,c,n,q,has_code) { \
		n=length(s); has_code=0; \
		for(i=1;i<=n;i++) { \
			c=substr(s,i,1); \
			if(blk) { if(c=="*"&&substr(s,i+1,1)=="/") { blk=0; i++; } continue; } \
			if(q) { if(c=="\\") { i++; continue; } if(c==q) q=0; has_code=1; continue; } \
			if(c=="\""||c=="\x27") { q=c; has_code=1; continue; } \
			if(c=="/"&&substr(s,i+1,1)=="/") break; \
			if(c=="/"&&substr(s,i+1,1)=="*") { blk=1; i++; continue; } \
			if(c!~/[ \t\r]/) has_code=1; \
		} \
		return has_code; \
	} \
	FNR==1 { \
		blk=0; n=split(FILENAME,p,"/"); dir=p[1]; \
		for(i=2;i<n;i++) dir=dir "/" p[i]; \
		dirs[dir]=1; \
	} \
	count_line($$0) { sum[dir]++; total++; } \
	END { \
		for(d in dirs) printf "  %-42s %8d\n",d "/",sum[d]+0 | "sort -k1,1"; \
		close("sort -k1,1"); \
		printf "  %42s %8s\n","------------------------------------------","--------"; \
		printf "  %-42s %8d\n","SUM (all tracked files)",total+0; \
	}'

.PHONY: all run run-nox run-multi clean image-size prog-size size loc

$(B)/fork_stack_test: tests/fork_stack.c src/arch/$(ARCH)/ctx.c include/types.h | $(B)
	$(HOSTCC) -std=c11 -O1 -fno-omit-frame-pointer -mno-red-zone -pthread -include include/types.h -o $@ $^

fork-stack-test: $(B)/fork_stack_test
	$(B)/fork_stack_test

.PHONY: fork-stack-test