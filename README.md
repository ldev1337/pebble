# Pebble — a minimal x86_64 OS quick start

Single core · VGA text · custom BIOS bootloader · ATA PIO · **SlabFS** (custom disk layout) ·
tiny VFS · heap allocator · real ELF64 loader · line-editing shell with a proper parser.
~2k lines of C/asm, no external dependencies besides `gcc` + `binutils` + `make`.

```
make            # -> build/pebble.img
make run        # QEMU window (keyboard = PS/2).  Serial also mirrored to your terminal
make run-nox    # no window: shell over the serial console (-nographic)
make test       # host-side tests of shell/parser/VFS/SlabFS/ELF loader (no QEMU needed)
```
Requires: `gcc`, `binutils` (`as ld objcopy`), `make`; `qemu-system-x86_64` to run.
Cross compiler? `make CC=x86_64-elf-gcc LD=x86_64-elf-ld OBJCOPY=x86_64-elf-objcopy`.
Real hardware: `dd if=build/pebble.img of=/dev/sdX` on a **legacy-BIOS** machine with an IDE/compat-mode disk (ATA PIO on 0x1F0).

## Try it
```
pebble:/ $ help
pebble:/ $ ls -l /os/prog
pebble:/ $ calc "(2+3)*0x10 - 7 % 4"
pebble:/ $ fib 30 > /tmp/f ; cat /tmp/f
pebble:/ $ set N=12 ; fib $N && echo ok || echo failed
pebble:/ $ hexdump /etc/motd 64
pebble:/ $ args "two words" 'no $expand' $USER
pebble:/ $ sysinfo
pebble:/ $ disk          # SlabFS superblock/table stats
```

## Repo map
```
Makefile
include/slab.h     on-disk format, shared by bootloader/kernel/mkimage
include/kapi.h     kernel API table given to programs
src/boot/          stage1.S (MBR) + stage2.S (real -> protected -> long mode)
src/kernel/        entry.S setjmp.S cpu.c console.c kbd.c heap.c ata.c vfs.c slabfs.c ramfs.c
                   elf.c parser.c shell.c api.c lib.c main.c
src/prog/          user programs (hello args fib calc hexdump sysinfo) + start.c (crt0)
linker/            kernel.ld (flat @0x10000), prog.ld (ELF64 @16 MiB)
tools/mkimage.c    host tool: packs bootloader + kernel + rootfs/ into the image
rootfs/            files copied into the image (/etc /home /tmp placeholder)
tests/             host-side harness + command script
```

## Boot flow
1. BIOS loads **stage1** (LBA 0) → reads stage2 (LBA 1–16) with INT 13h extensions.
2. **stage2** reads the SlabFS superblock (LBA 32), loads the kernel (LBA 64+, ≤448 KiB) to `0x10000`,
   enables A20, builds an identity map of the first 1 GiB (2 MiB pages), enters long mode, jumps to the kernel.
3. Kernel: GDT/IDT → heap → ATA identify → mount SlabFS at `/`, ramfs at `/tmp` → shell.

Memory map: `0x10000` kernel (+64 KiB stack in .bss) · `0x400000–0xC00000` heap · `0x1000000–0x4000000` ELF programs. Run QEMU with ≥ 64 MiB.

## Disk layout: SlabFS (custom, not ext/FAT-like)
```
LBA 0        stage1 / MBR
LBA 1..16    stage2
LBA 32       superblock   {magic "SLAB", kernel_lba/sectors, table_lba/slots, data_lba, ...}
LBA 64..     kernel image (flat binary)
LBA 1088..   NAME TABLE: open-addressed hash table, 64-byte entries, key = FNV-1a(full path)
data_lba..   FILE DATA: each file = ONE contiguous extent, 4 KiB aligned
```
* **No directory tree, inodes, indirect blocks or allocation bitmaps.** A file is `{path, lba, size}`; the *full path*
  is hashed, so `open("/os/prog/hello")` is one hash + ~1 probe in a table that was read into RAM at mount.
* **One ATA command per read:** extents are contiguous and aligned; the driver reads straight into the caller's buffer
  (only the unaligned head/tail go through a 512-byte bounce buffer).
* Directories are just entries of type DIR; `ls` filters entries whose parent path matches.
* Limits: paths ≤ 39 chars, read-only on disk (the image is built by `tools/mkimage`). Writable scratch space is `/tmp` (RAM).

## Shell
Editing: ←/→ Home/End, Backspace/Del, ↑/↓ history (16), Tab completes commands, Ctrl-A/E/U/L/C.
Parser (`src/kernel/parser.c`), two stages — split then lazy expand, so `set X=1 ; echo $X` works on one line:
`;` `&&` `||` · `'single'` `"double with $VAR ${VAR} $?"` · `\escapes` · `# comments` · `~` · `> file` `>> file`
(file under `/tmp`) · clear errors (`unterminated quote`, `syntax error near '&&'`, …). `$?` is the last status.
Not implemented on purpose: pipes, `<`, background jobs (the parser rejects them with a message).

Command dispatch: builtin → else `PATH` (default `/os/prog`) → else a path containing `/` is run directly.
Exit codes: 127 not found, 126 not executable, 139 program faulted (the shell survives, see below).

## ELF64 programs
`src/kernel/elf.c` validates `\x7fELF`, class 64, little-endian, `ET_EXEC`, `EM_X86_64`, header sizes, every `PT_LOAD`
(filesz ≤ memsz, inside the 16–64 MiB window, inside the file, entry inside a segment) **before** touching memory,
then copies each segment to its `p_vaddr`, zeroes `.bss`, and calls `entry(argc, argv, &kapi)`.

Add a program: create `src/prog/foo.c` with `int main(int argc, char **argv)`, add `foo` to `PROGS` in the Makefile, `make`.
It appears as `/os/prog/foo`. Services come from `k->` (see `include/kapi.h`): `printf puts putc malloc free open read write
close readdir abspath getkey ticks getenv`. Programs are static, freestanding, no libc.

**Design limits:** programs run in **ring 0** in the kernel's address space (no paging protection, no syscalls).
A CPU exception inside a program is caught, reported, and the shell resumes (`setjmp`/`longjmp`); a wild write can still
corrupt the kernel. Next steps if you want isolation: add a TSS + user GDT entries, map programs with U/S pages, replace the
function-pointer table with `syscall`/`sysret`.

## Hacking notes
* Drivers are fully polled; interrupts stay disabled (PICs masked). Serial (COM1) mirrors the console and is also an input source.
* `kprintf` supports `%c %s %d %i %u %x %X %p`, `l/ll/z`, width, `0`, `-`, `.prec`.
* Heap: first-fit, address-ordered free list with split + two-way coalesce (`src/kernel/heap.c`).
* Kernel must stay under 448 KiB (`mkimage` checks); raise it by moving the load address in `stage2.S` and `kernel.ld`.

## Testing status
Verified in a container without QEMU: everything builds warning-free; the disk image layout is checked byte-for-byte;
`make test` runs the real parser/shell/VFS/SlabFS/ramfs/heap/ELF-loader code against the built image (programs executed
for real via the 16 MiB window); bootloader instruction encodings were disassembled and checked. **The BIOS boot path,
ATA PIO driver, VGA/keyboard drivers and exception stubs have not been booted on QEMU/hardware here** — if something
misbehaves at boot, start with `make run-nox` and the stage2/ATA code.
# pebble
