# Pebble

A tiny freestanding x86_64 OS in C and assembly: BIOS boot, preemptive single-core kernel, Unix-like shell and utilities.

**No memory protection:** programs run in ring 0 in one shared address space. Many faults only kill the offending program, but a buggy program can corrupt the system.

## Build and run

Needs GCC, binutils, make and a host C compiler. QEMU is optional.

```sh
make            # build/pebble.img
make run        # QEMU, IDE disk, serial on stdio
make run-nox    # curses display
make run-ahci   # SATA/AHCI
make run-nvme   # NVMe
make run-mixed  # several NVMe, SATA and IDE disks
make clean
```

Run targets boot a copy at `/dev/shm/pebble/pebble.img`. Guest writes go to that copy, which is overwritten after the image is rebuilt and removed by `make clean`.

## First boot

The shell's `PATH` is `/bin`, but programs ship in `/os/prog`. Install them once:

```sh
source /home/setup.sh
```

## Features

- **Kernel:** processes, threads, semaphores, pipes, preemptive round-robin scheduling.
- **Terminals:** 7 full-screen virtual terminals, switched with F1-F7 (PS/2 keyboard). There are no split panes.
- **Input/output:** VGA text, PS/2 keyboard, COM1.
- **Storage:** ATA (PIO/DMA), AHCI, NVMe.
- **Programs:** position-independent ELF64, calling the kernel through a function table (`include/pebble/kapi.h`, v8).

## Shell

- `|`, `&&`, `||`, `;`, `&`, `!`, `( )`, `{ }`
- `if`, `while`, `until`, `for`
- Redirection of fds 0-2, including `2>&1`
- Variables, `${VAR:-default}`, `$(cmd)`, backticks, `$((expr))`, globs, `~`
- Aliases, history, tab completion, job listing, `source`
- No functions, `case`, `break`/`continue`, here-documents or `exit`

Run `help` for builtins. `/etc/profile` runs when a shell starts.

## Programs

- **Files and text:** `cp mv mkdir rm touch head tail wc grep sort uniq tr tee printf hexdump edit`
- **System:** `ps top free uptime mount umount mkfs.slabfs fsck.slabfs peb`
- **Demos and tests:** `hello args fib seq yes sleep calc tdemo spin bench crash vfstest tetris life bad`
- **Raw memory:** `peek poke`

## Filesystems

| Mount | Type | Notes |
|---|---|---|
| `/` | SlabFS v3 | persistent; one contiguous extent per file |
| `/tmp` | ramfs | volatile; 128 entries, 4 MiB per file |
| `/proc` | procfs | read-only |
| `/dev` | devfs | includes raw disks `/dev/diskN` |

- SlabFS paths are limited to 207 characters. Symlinks are supported.
- `mount` accepts only SlabFS on `/dev/diskN`, with `ro` or `rw`.
- `mkfs.slabfs` **destroys** the filesystem on the target disk.

## Layout

```
src/boot      BIOS stages
src/arch      x86_64 code
src/platform  PC drivers
src/kernel    scheduler, memory, VFS, terminals
src/prog      shell and programs
include       shared ABI and on-disk format
linker        linker scripts
rootfs        initial disk contents
tools         image builder, formatter
tests         command fixtures and checks
```

## Testing

The Makefile has no `test` target. Inside Pebble, after first boot:

```sh
vfstest
source /home/tests/run.sh
```