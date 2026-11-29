# Pebble: minimal x86_64 OS.  Needs: gcc, binutils (as, ld, objcopy), make.  Optional: qemu.
CC      ?= gcc
LD      ?= ld
OBJCOPY ?= objcopy
AS      ?= as
HOSTCC  ?= cc
QEMU    ?= qemu-system-x86_64

B       := build
CFLAGS  := -std=gnu11 -O2 -Wall -Wextra -Wno-missing-field-initializers -ffreestanding -fno-builtin -fno-pic -fno-pie \
           -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables \
           -mno-red-zone -mgeneral-regs-only -mcmodel=small -m64 -Iinclude -msse
KCFLAGS := $(CFLAGS) -Isrc/kernel
LDWARN  := $(shell $(LD) --help 2>/dev/null | grep -q no-warn-rwx-segments && echo --no-warn-rwx-segments)

KSRC    := $(wildcard src/kernel/*.c)
KOBJ    := $(patsubst src/kernel/%.c,$(B)/k/%.o,$(KSRC)) $(B)/k/entry.o $(B)/k/setjmp.o
PROGS   := hello args fib calc hexdump sysinfo matrix
PBIN    := $(addprefix $(B)/prog/,$(PROGS))

all: $(B)/pebble.img

$(B)/k/%.o: src/kernel/%.c $(wildcard src/kernel/*.h include/*.h) | $(B)/k
	$(CC) $(KCFLAGS) -c $< -o $@
$(B)/k/%.o: src/kernel/%.S | $(B)/k
	$(CC) $(KCFLAGS) -c $< -o $@
$(B)/kernel.elf: $(KOBJ) linker/kernel.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z noexecstack $(LDWARN) -T linker/kernel.ld -Map=$(B)/kernel.map -o $@ $(KOBJ)
$(B)/kernel.bin: $(B)/kernel.elf
	$(OBJCOPY) -O binary $< $@

$(B)/boot/stage1.bin: src/boot/stage1.S | $(B)/boot
	$(AS) --64 -o $(B)/boot/stage1.o $<
	$(LD) -m elf_x86_64 -Ttext=0x7C00 -Map=$(B)/boot/stage1.map -o $(B)/boot/stage1.elf $(B)/boot/stage1.o
	$(OBJCOPY) -O binary -j .text $(B)/boot/stage1.elf $@
$(B)/boot/stage2.bin: src/boot/stage2.S | $(B)/boot
	$(AS) --64 -o $(B)/boot/stage2.o $<
	$(LD) -m elf_x86_64 -Ttext=0x7E00 -Map=$(B)/boot/stage2.map -o $(B)/boot/stage2.elf $(B)/boot/stage2.o
	$(OBJCOPY) -O binary -j .text $(B)/boot/stage2.elf $@

$(B)/prog/%.o: src/prog/%.c src/prog/ulib.h include/kapi.h | $(B)/prog
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/prog/%: $(B)/prog/%.o $(B)/prog/start.o linker/prog.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z noexecstack -z max-page-size=0x1000 $(LDWARN) -T linker/prog.ld -Map=$@.map -o $@ $< $(B)/prog/start.o

$(B)/mkimage: tools/mkimage.c include/slab.h | $(B)
	$(HOSTCC) -O2 -Wall -o $@ $<

$(B)/root: $(PBIN) $(shell find rootfs -type f)
	rm -rf $@ && mkdir -p $@ && cp -r rootfs/. $@/ && mkdir -p $@/os/prog && cp $(PBIN) $@/os/prog/
	touch $@

$(B)/pebble.img: $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/mkimage $(B)/root
	$(B)/mkimage $@ $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/root

$(B) $(B)/k $(B)/boot $(B)/prog:
	mkdir -p $@

run: $(B)/pebble.img
	$(QEMU) -drive file=$<,format=raw,if=ide -m 128M -serial stdio
run-nox: $(B)/pebble.img
	$(QEMU) -drive file=$<,format=raw,if=ide -m 128M -nographic
clean:
	rm -rf $(B)
.PHONY: all run run-nox clean

# Host-side tests: real shell/parser/VFS/SlabFS/ELF loader against the built image (no QEMU needed)
$(B)/host_test: tests/host_test.c tests/rename.h $(wildcard src/kernel/*.c src/kernel/*.h) | $(B)
	$(HOSTCC) -std=gnu11 -O1 -g -w -no-pie -fno-pic -mno-red-zone -fno-builtin -include tests/rename.h -Iinclude -Isrc/kernel -o $@ tests/host_test.c src/kernel/setjmp.S
test: $(B)/pebble.img $(B)/host_test
	$(B)/host_test $(B)/pebble.img < tests/commands.txt
.PHONY: test