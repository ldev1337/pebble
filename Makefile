# Pebble: minimal OS.  Needs: gcc, binutils (as, ld, objcopy), make.  Optional: qemu.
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
SHM     := /dev/shm/pebble
MEM     ?= 1024M
# LINUX_ROOT: directory of Linux binaries/libraries to overlay on the image (see tools/linux-root.sh)
LINUX_ROOT ?=
CFLAGS  := -std=c99 -Os -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -ffreestanding -fno-builtin -fno-pic -fno-pie \
           -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables -freorder-blocks-and-partition\
           -mno-red-zone -mgeneral-regs-only -mcmodel=small -m64 -Iinclude -include include/types.h
KCFLAGS := $(CFLAGS) -flto=auto -g -Isrc/kernel
PCFLAGS := $(CFLAGS) -fPIE -fno-plt -fvisibility=hidden -Wno-unused-function
LDWARN  := $(shell $(LD) --help 2>/dev/null | grep -q no-warn-rwx-segments && echo -Wl,--no-warn-rwx-segments)

KSRC    := $(wildcard src/kernel/*.c src/linux/*.c src/arch/$(ARCH)/*.c src/arch/$(ARCH)/lib/*.c src/platform/$(PLATFORM)/*.c)
KASM    := $(wildcard src/arch/$(ARCH)/*.S src/linux/*.S)
KOBJ    := $(patsubst src/%.c,$(B)/k/%.o,$(KSRC)) $(patsubst src/%.S,$(B)/k/%.o,$(KASM))
PLIBSRC := $(wildcard src/arch/$(ARCH)/lib/*.c)
PLIBOBJ := $(patsubst src/arch/$(ARCH)/lib/%.c,$(B)/lib/%.o,$(PLIBSRC))
PROGS   := hello args fib seq yes sleep wc grep head cp mv mkdir rm calc hexdump ps top free uptime \
           peek poke crash tdemo spin bench edit tetris life sh tr uniq sort tail touch tee printf \
		       mount umount mkfs.slabfs fsck.slabfs bad peb vfstest matrix isatty date
PBIN    := $(addprefix $(B)/prog/,$(PROGS))
STK_peb := 8192
STK_cp := 12288
STK_mv := 12288
STK_sh := 12288
stk     = $(if $(STK_$(1)),-z stack-size=$(STK_$(1)))

all: $(B)/pebble.img

$(B)/k/kernel/heap.o : KCFLAGS += -O3
$(B)/k/%.o: src/%.c $(wildcard src/kernel/*.h src/linux/*.h src/arch/$(ARCH)/*.h include/*.h) | $(B)/k $(B)/k/kernel $(B)/k/linux $(B)/k/arch/$(ARCH) $(B)/k/arch/$(ARCH)/lib $(B)/k/platform/$(PLATFORM)
	$(CC) $(KCFLAGS) -include src/kernel/kernel.h -c $< -o $@
$(B)/k/%.o: src/%.S | $(B)/k $(B)/k/linux $(B)/k/arch/$(ARCH)
	$(CC) $(filter-out -include include/types.h -flto=auto,$(KCFLAGS)) -c $< -o $@
$(B)/kernel.elf: $(KOBJ) linker/kernel.ld
	$(CC) $(KCFLAGS) -nostdlib -static -Wl,-m,elf_$(ARCH) -Wl,-z,noexecstack $(LDWARN) -T linker/kernel.ld -o $@ $(KOBJ)
$(B)/kernel.bin: $(B)/kernel.elf
	$(OBJCOPY) -O binary -j .text -j .rodata -j .data $< $@

# Boot stages: link to ELF, then extract ONLY .text (newer binutils add .note.gnu.property, which
# `ld --oformat binary` would drag into the image and break the exact 512 / 8192 byte sizes).
$(B)/boot/stage1.bin: src/boot/$(ARCH)/bios/stage1.S | $(B)/boot
	$(AS) --64 -o $(B)/boot/stage1.o $<
	$(LD) -m elf_$(ARCH) -Ttext=0x7C00 -o $(B)/boot/stage1.elf $(B)/boot/stage1.o
	$(OBJCOPY) -O binary -j .text $(B)/boot/stage1.elf $@
	@test `wc -c < $@` -eq 512 || { echo "stage1 must be 512 bytes, got `wc -c < $@`"; exit 1; }
$(B)/boot/stage2.bin: src/boot/$(ARCH)/bios/stage2.S | $(B)/boot
	$(AS) --64 -o $(B)/boot/stage2.o $<
	$(LD) -m elf_$(ARCH) -Ttext=0x7E00 -o $(B)/boot/stage2.elf $(B)/boot/stage2.o
	$(OBJCOPY) -O binary -j .text $(B)/boot/stage2.elf $@
	@test `wc -c < $@` -le 8192 || { echo "stage2 larger than 16 sectors"; exit 1; }

$(B)/prog/%.o: src/prog/%.c src/prog/ulib.h include/pebble/kapi.h | $(B)/prog
	$(CC) $(PCFLAGS) -c $< -o $@
$(B)/lib/%.o: src/arch/$(ARCH)/lib/%.c src/prog/ulib.h include/pebble/kapi.h | $(B)/lib
	$(CC) $(PCFLAGS) -include src/prog/ulib.h -c $< -o $@
$(B)/prog/sh: $(B)/prog/sh.o $(B)/prog/parser.o $(B)/prog/start.o $(PLIBOBJ) linker/prog.ld
	$(LD) -m elf_$(ARCH) -pie --no-dynamic-linker -nostdlib -z noexecstack -z norelro -z max-page-size=0x1000 $(LDWARN:-Wl,%=%) $(call stk,sh) -T linker/prog.ld -o $@ $(B)/prog/sh.o $(B)/prog/parser.o $(B)/prog/start.o $(PLIBOBJ)
$(B)/prog/%: $(B)/prog/%.o $(B)/prog/start.o $(PLIBOBJ) linker/prog.ld
	$(LD) -m elf_$(ARCH) -pie --no-dynamic-linker -nostdlib -z noexecstack -z norelro -z max-page-size=0x1000 $(LDWARN:-Wl,%=%) $(call stk,$*) -T linker/prog.ld -o $@ $< $(B)/prog/start.o $(PLIBOBJ)

$(B)/mkimage: tools/mkimage.c include/pebble/slab.h | $(B)
	$(HOSTCC) -O2 -Wall -o $@ $<

$(B)/root: $(PBIN) $(shell find rootfs $(LINUX_ROOT) 2>/dev/null)
	rm -rf $@ && mkdir -p $@ && cp -r rootfs/. $@/ && mkdir -p $@/os/prog $@/data && cp $(PBIN) $@/os/prog/
	$(if $(LINUX_ROOT),cp -a $(LINUX_ROOT)/. $@/)
	yes 'pebble slab data block' | head -c 1048576 > $@/data/blob.bin
	touch $@

$(B)/pebble.img: $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/mkimage $(B)/root
	$(B)/mkimage $@ $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/root

$(B) $(B)/k $(B)/k/kernel $(B)/k/linux $(B)/k/arch/$(ARCH) $(B)/k/arch/$(ARCH)/lib $(B)/k/platform/$(PLATFORM) $(B)/boot $(B)/prog $(B)/lib $(SHM):
	mkdir -p $@

DISKS := $(SHM)/sata1.img $(SHM)/sata2.img $(SHM)/sata3.img $(SHM)/sata4.img $(SHM)/sata5.img $(SHM)/sata6.img
$(DISKS): | $(SHM)
	truncate -s 4M $@

$(SHM)/pebble.img: $(B)/pebble.img | $(SHM)
	cp -f $< $@

DRV := format=raw,if=none,cache=unsafe,aio=threads

run: $(SHM)/pebble.img
	$(QEMU) -drive file=$<,$(DRV) -device ide-hd,drive=none0 -m $(MEM) -smp 1 $(KVMFLAGS) -serial stdio
run-nox: $(SHM)/pebble.img
	$(QEMU) -drive file=$<,$(DRV) -device ide-hd,drive=none0 -m $(MEM) -smp 1 $(KVMFLAGS) -display curses
run-ahci: $(SHM)/pebble.img
	$(QEMU) -device ich9-ahci,id=ahci0 \
	  -drive id=boot,file=$<,$(DRV) -device ide-hd,drive=boot,bus=ahci0.0,bootindex=1 \
	  -m $(MEM) -smp 1 $(KVMFLAGS) -serial stdio
run-nvme: $(SHM)/pebble.img
	$(QEMU) -drive id=nv,file=$<,$(DRV) -device nvme,drive=nv,serial=pebble,bootindex=1 \
	  -m $(MEM) -smp 1 $(KVMFLAGS) -serial stdio
run-mixed: $(SHM)/pebble.img $(DISKS)
	$(QEMU) \
	  -drive id=nv0,file=$<,$(DRV) -device nvme,drive=nv0,serial=pebble0,bootindex=1 \
	  -drive id=nv1,file=$(word 1,$(DISKS)),$(DRV) -device nvme,drive=nv1,serial=pebble1 \
	  -device ich9-ahci,id=ahci0 \
	  -drive id=sata0,file=$(word 2,$(DISKS)),$(DRV) -device ide-hd,drive=sata0,bus=ahci0.0 \
	  -drive id=sata1,file=$(word 3,$(DISKS)),$(DRV) -device ide-hd,drive=sata1,bus=ahci0.1 \
	  -drive id=ide0,file=$(word 4,$(DISKS)),$(DRV) -device ide-hd,drive=ide0,bus=ide.0 \
	  -drive id=ide1,file=$(word 5,$(DISKS)),$(DRV) -device ide-hd,drive=ide1,bus=ide.1 \
	  -m $(MEM) -smp 1 $(KVMFLAGS) -monitor stdio
	
clean:
	rm -rf $(B) $(SHM)

image-size: $(B)/pebble.img $(B)/kernel.bin
	@printf '\nKernel and image sizes\n'
	@for file in $(B)/kernel.bin $(B)/pebble.img; do size=$$(stat -c '%s' $$file); human=$$(numfmt --to=iec-i --suffix=B $$size); printf '%-20s %12s\n' $$file $$human; done

prog-size: $(PBIN)
	@printf '\nProgram binary sizes\n'
	@for file in $(PBIN); do size=$$(stat -c '%s' $$file); human=$$(numfmt --to=iec-i --suffix=B $$size); name=$${file##*/}; printf '%-20s %12s\n' $$name $$human; done

size: image-size prog-size

format:
	find src include -type f \( -name '*.c' -o -name '*.h' \) -print0 | xargs -0 clang-format -i
	python3 tools/compact.py --width 120 src include

.PHONY: all run run-nox run-ahci run-nvme run-mixed clean image-size prog-size size format
