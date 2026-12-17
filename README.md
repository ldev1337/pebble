# Pebble 0.2

A compact, preemptive x86_64 operating system built from scratch with zero external libraries. Featuring multitasking, a custom writable filesystem, split-screen terminals, and a scripting shell in roughly 5,100 lines of code.

---

## Highlights & Scale

- **Minimal Footprint:** 5,000+ total lines of code (~2,435 kernel-only), making the Linux source tree roughly 6,000× larger overall and 12,700× larger than the core kernel.
- **Ultra-Low Memory Requirement:** Boots and runs up to **7 concurrent interactive shells** in as little as **1 MiB of total RAM** (`-m 1M` in QEMU), using ~132 KiB of heap at idle while dynamically scaling up when more memory is installed.
- **Lockless Kernel:** Runs single-core with a 100 Hz timer; kernel space executes with interrupts disabled (`IF=0`), avoiding lock overhead while preempting user tasks.
- **Dynamic Userland:** Loads relocatable ELF64 binaries (`ET_DYN`) via a direct function-table interface rather than traditional software interrupts.
- **Custom Storage:** Uses a flat, log-structured disk format with an in-memory FNV-1a hash table for single-read contiguous file access.
- **Multiplexed Console:** Supports up to three horizontal virtual terminals on an 80×25 screen with ANSI color codes and serial console mirroring.

---

## Quick Start

### Build & Run
Requires `gcc`, `binutils`, and `make` (or an `x86_64-elf` cross-toolchain).

```bash
make             # Build bootable disk image (build/pebble.img)
make run         # Boot in QEMU with VGA display and serial mirror
make run-nox     # Boot headless over serial console (-nographic)
make test        # Run 22 host-side integration tests without QEMU
```

For real hardware, write `build/pebble.img` directly to an internal drive on a legacy-BIOS system configured for IDE compatibility mode (`dd if=build/pebble.img of=/dev/sdX`). In QEMU, Pebble requires a minimum of **1 MiB of RAM** (`-m 1M`).

### First Commands to Try
```sh
help                       # List available shell builtins
ls /os/prog                # Browse bundled userland binaries
spin 5 &                   # Launch background CPU workload
top                        # Monitor live per-task CPU usage
edit /home/notes.txt       # Create a persistent file (Ctrl-S saves to disk)
tetris                     # Launch terminal Tetris (requires full 1-pane height)
source /home/tests/run.sh  # Test the shell engine
```

---

## System Architecture

- **Memory Map:** Identity-maps the first 1 GiB using 2 MiB pages. The kernel sits at `0x10000` with a 4 KiB boot stack, while the dynamic heap (task stacks, ELF images, and buffers) begins immediately after `__kernel_end`—allowing Pebble to run entirely inside conventional low memory under **1 MiB** (`-m 1M`) or expand dynamically when more RAM is available.
- **Execution Model:** All code runs in ring 0 within a shared address space. User faults dump CPU registers to `/proc/crash` and terminate only the offending process, whereas kernel faults trigger a full panic.
- **Filesystem Layout:** Disk sectors hold a two-stage bootloader, superblock, kernel image, a 512-entry name table, and 4 KiB-aligned file extents. Writes append to the log head and update metadata atomically; `/tmp` is RAM-backed and `/proc` generates live system metrics on read.
- **Shell & Tooling:** A recursive-descent parser supports pipelines, background jobs, conditionals, loops, variables, and command/path tab-completion.

---

## Repository Layout

- `include/` — Kernel API definitions and filesystem structures
- `linker/` — Linker scripts for kernel and userland ELF binaries
- `src/boot/` — Legacy BIOS stage 1 and stage 2 assembly bootloaders
- `src/arch/` — x86_64 entry points, context switching, CPU setup, and ELF loader
- `src/platform/` — PC hardware drivers (ATA PIO, PS/2 input, VGA/serial console)
- `src/kernel/` — Scheduler, heap, VFS, SlabFS, RamFS, ProcFS, and terminal emulator
- `src/prog/` — Shell parser, C runtime startup, and userland utilities
- `rootfs/` & `tools/` — Initial filesystem assets and disk image builder
- `tests/` — Host-compiled test suite verifying kernel subsystems directly

---

## Known Limitations

- Single-core execution with polled ATA PIO disk access.
- Flat ring-0 address space without per-process memory isolation or hardware page protection.
- Filesystem paths are capped at 39 characters (384 max live files) without background log compaction yet.
