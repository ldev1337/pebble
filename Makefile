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
CFLAGS  := -std=c99 -Os -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -ffreestanding -fno-builtin -fno-pic -fno-pie \
           -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables -freorder-blocks-and-partition\
           -mno-red-zone -mgeneral-regs-only -mcmodel=small -m64 -Iinclude -include include/types.h
KCFLAGS := $(CFLAGS) -g -Isrc/kernel
PCFLAGS := $(CFLAGS) -fPIE -fno-plt -fvisibility=hidden -Wno-unused-function
LDWARN  := $(shell $(LD) --help 2>/dev/null | grep -q no-warn-rwx-segments && echo --no-warn-rwx-segments)

KSRC    := $(wildcard src/kernel/*.c src/arch/$(ARCH)/*.c src/arch/$(ARCH)/lib/*.c src/platform/$(PLATFORM)/*.c)
KASM    := $(wildcard src/arch/$(ARCH)/*.S)
KOBJ    := $(patsubst src/%.c,$(B)/k/%.o,$(KSRC)) $(patsubst src/%.S,$(B)/k/%.o,$(KASM))
PLIBSRC := $(wildcard src/arch/$(ARCH)/lib/*.c)
PLIBOBJ := $(patsubst src/arch/$(ARCH)/lib/%.c,$(B)/lib/%.o,$(PLIBSRC))
PROGS   := hello args fib seq yes sleep wc grep head cp mv mkdir rm calc hexdump ps top free uptime \
           peek poke crash tdemo spin bench edit tetris life sh tr uniq sort tail touch tee printf mount umount mkfs.slabfs fsck.slabfs
PBIN    := $(addprefix $(B)/prog/,$(PROGS))

STK_cp := 12288
STK_mv := 12288
stk     = $(if $(STK_$(1)),-z stack-size=$(STK_$(1)))

all: $(B)/pebble.img

$(B)/k/kernel/heap.o : KCFLAGS += -O3
$(B)/k/%.o: src/%.c $(wildcard src/kernel/*.h src/arch/$(ARCH)/*.h include/*.h) | $(B)/k $(B)/k/kernel $(B)/k/arch/$(ARCH) $(B)/k/arch/$(ARCH)/lib $(B)/k/platform/$(PLATFORM)
	$(CC) $(KCFLAGS) -include src/kernel/kernel.h -c $< -o $@
$(B)/k/%.o: src/%.S | $(B)/k $(B)/k/arch/$(ARCH)
	$(CC) $(filter-out -include include/types.h,$(KCFLAGS)) -c $< -o $@
$(B)/kernel.elf: $(KOBJ) linker/kernel.ld
	$(LD) -m elf_$(ARCH) -nostdlib -static -z noexecstack $(LDWARN) -T linker/kernel.ld -o $@ $(KOBJ)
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
	$(LD) -m elf_$(ARCH) -pie --no-dynamic-linker -nostdlib -z noexecstack -z norelro -z max-page-size=0x1000 $(LDWARN) $(call stk,sh) -T linker/prog.ld -o $@ $(B)/prog/sh.o $(B)/prog/parser.o $(B)/prog/start.o $(PLIBOBJ)
$(B)/prog/%: $(B)/prog/%.o $(B)/prog/start.o $(PLIBOBJ) linker/prog.ld
	$(LD) -m elf_$(ARCH) -pie --no-dynamic-linker -nostdlib -z noexecstack -z norelro -z max-page-size=0x1000 $(LDWARN) $(call stk,$*) -T linker/prog.ld -o $@ $< $(B)/prog/start.o $(PLIBOBJ)

$(B)/mkimage: tools/mkimage.c include/pebble/slab.h | $(B)
	$(HOSTCC) -O2 -Wall -o $@ $<

$(B)/root: $(PBIN) $(shell find rootfs -type f)
	rm -rf $@ && mkdir -p $@ && cp -r rootfs/. $@/ && mkdir -p $@/os/prog $@/data && cp $(PBIN) $@/os/prog/
	yes 'pebble slab data block' | head -c 1048576 > $@/data/blob.bin
	touch $@

$(B)/pebble.img: $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/mkimage $(B)/root
	$(B)/mkimage $@ $(B)/boot/stage1.bin $(B)/boot/stage2.bin $(B)/kernel.bin $(B)/root

$(B) $(B)/k $(B)/k/kernel $(B)/k/arch/$(ARCH) $(B)/k/arch/$(ARCH)/lib $(B)/k/platform/$(PLATFORM) $(B)/boot $(B)/prog $(B)/lib:
	mkdir -p $@

run: $(B)/pebble.img
	$(QEMU) -drive file=$<,format=raw,if=ide -m 64M -smp 1 $(KVMFLAGS) -serial stdio
run-nox: $(B)/pebble.img
	$(QEMU) -drive file=$<,format=raw,if=ide -m 64M -smp 1 $(KVMFLAGS) -display curses

DISKS := $(B)/sata1.img $(B)/sata2.img $(B)/sata3.img $(B)/sata4.img $(B)/sata5.img $(B)/sata6.img
$(DISKS): | $(B)
	truncate -s 4M $@

run-ahci: $(B)/pebble.img $(DISKS)
	$(QEMU) -drive file=$<,format=raw,if=ide,index=0 \
	  -device ich9-ahci,id=ahci0 \
	  -drive id=sata1,file=$(word 1,$(DISKS)),format=raw,if=none -device ide-hd,drive=sata1,bus=ahci0.0 \
	  -drive id=sata2,file=$(word 2,$(DISKS)),format=raw,if=none -device ide-hd,drive=sata2,bus=ahci0.1 \
	  -drive id=sata3,file=$(word 3,$(DISKS)),format=raw,if=none -device ide-hd,drive=sata3,bus=ahci0.2 \
	  -drive id=sata4,file=$(word 4,$(DISKS)),format=raw,if=none -device ide-hd,drive=sata4,bus=ahci0.3 \
	  -drive id=sata5,file=$(word 5,$(DISKS)),format=raw,if=none -device ide-hd,drive=sata5,bus=ahci0.4 \
	  -drive id=sata6,file=$(word 6,$(DISKS)),format=raw,if=none -device ide-hd,drive=sata6,bus=ahci0.5 \
	  -m 64M -smp 1 $(KVMFLAGS) -serial stdio

clean:
	rm -rf $(B)
.PHONY: all run run-nox run-1m run-1m-nox clean

# Host-side tests: the real scheduler/pipes/ELF loader/SlabFS/shell run in a process (no QEMU needed)
$(B)/host_test: tests/host_test.c tests/rename.h $(wildcard src/kernel/*.c src/kernel/*.h src/arch/$(ARCH)/* src/arch/$(ARCH)/lib/*.c src/platform/$(PLATFORM)/*)
	$(HOSTCC) -std=gnu11 -O1 -g -w -no-pie -fno-pic -mno-red-zone -fno-builtin -DHOSTTEST -include tests/rename.h -Iinclude -Isrc/kernel -o $@ tests/host_test.c src/arch/$(ARCH)/ctx.S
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

format:
	find src include -type f \( -name '*.c' -o -name '*.h' \) -print0 | xargs -0 clang-format -i
	python3 tools/compact.py --width 120 src include

.PHONY: all run run-nox clean image-size prog-size size
