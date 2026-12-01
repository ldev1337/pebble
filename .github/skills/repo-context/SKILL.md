---
name: repo-context
description: Use this skill BEFORE searching files or running terminal commands in this repository. Contains the exact file map, architecture rules, and verified commands.
---

# Pebble Repository Context

## Strict Anti-Waste Rules
- Read this skill before repository searches or commands. Use named paths and Makefile targets; never guess commands.
- Do not run broad `find`/`grep` searches. Prefer `rg --files` with explicit exclusions or targeted `rg` paths.
- Ignore generated `build/`, cache `.cache/`, and Git internals `.git/`; do not inspect their contents unless the task specifically concerns generated output.
- No vendor/dependency tree exists. Do not search for package-manager conventions: this is a freestanding C/assembly OS, not a Node/Python/Rust app.
- `.github/skills/repo-context/SKILL.md`: repository map, architecture notes, and verified commands.

## Exact File & Folder Map
- `Makefile`: gcc/binutils build, QEMU run targets, host test harness.
- `README.md`: features, shell usage, architecture, disk layout, test coverage.
- `compile_commands.json`: compile database.
- `include/kapi.h`: stable kernel-to-PIE-program API table and shared ABI structs/constants.
- `include/slab.h`: SlabFS on-disk structures shared with image tooling.
- `linker/kernel.ld`, `linker/prog.ld`: kernel and PIE program linker scripts.
- `src/boot/x86_64/bios/{stage1,stage2}.S`: x86_64 BIOS boot stages.
- `src/arch/x86_64/{entry.S,ctx.S,cpu.c,elf.c,io.h,memory.h,trap.h}`: x86_64 entry, context switch, CPU/interrupt setup, ELF64 loader, heap placement, and private CPU interfaces.
- `src/platform/pc/{ata_pio,pc_input,console}.c`: legacy PC ATA PIO, PS/2/COM1 input, and VGA/COM1 console implementations; reusable driver contracts/logic belong under `src/drivers`.
- `src/kernel/main.c`: core initialization and shell startup.
- `src/kernel/kernel.h`: internal types, constants, prototypes, subsystem contracts.
- `src/kernel/{api,heap,io,lib,main,parser,procfs,ramfs,sched,shell,slabfs,term,vfs}.c`: core API, process, memory, I/O, shell, filesystems, and terminal subsystems. `parser.h` defines shell AST.
- `src/prog/start.c`, `ulib.h`: freestanding program entry point and user helper/API macros.
- `src/prog/*.c`: individual command-line programs; Makefile `PROGS` is the build list.
- `tools/mkimage.c`: constructs bootable disk image.
- `rootfs/etc/{motd,profile}`, `rootfs/home/{demo.sh,notes.txt}`: initial disk image files.
- `tests/host_test.c`: host harness compiling real kernel sources with mocked block, console, CPU, and hardware services.
- `tests/commands{,2,3,4}.txt`: sequential shell scenarios (boot, persistence, editor/panes, Tetris).
- `tests/check.sh`: assertions over logs from full `make test`; `tests/rename.h` remaps symbols for host build.
- No web UI, HTTP routes/controllers, database models, external package manifests, or separate lint/typecheck config.

## Verified Commands
- Dependencies/install: no package manager or install target; install system `gcc`, binutils (`as`, `ld`, `objcopy`), and `make`. QEMU is optional for running.
- Build (verified in this environment): `make -j2` (also `make`; output image is `build/pebble.img`).
- Dev/run: `make run-nox` for serial console; `make run` for QEMU window. Requires `qemu-system-x86_64`.
- Full tests: `make test` (builds image + host harness; runs all four command fixtures and checks output).
- One fixture/scenario: `make build/pebble.img build/host_test && cp build/pebble.img build/test.img && timeout 120 build/host_test build/test.img < tests/commands.txt`. This runs one fixture; the full assertion script is only run by `make test`.
- Lint/typecheck: no dedicated targets or tools are configured. The freestanding build's compiler warnings are the available compile diagnostics.
- Cross compiler override: `make CC=x86_64-elf-gcc LD=x86_64-elf-ld OBJCOPY=x86_64-elf-objcopy`.

## Architecture & Coding Rules
- C11/GNU extensions and x86_64 assembly; kernel is freestanding, no libc, no dynamic runtime. Build flags and source lists live in `Makefile`.
- Portability goal: retain the core while enabling ARM, RISC-V, ESP32, Raspberry Pi, and TV-box targets. This is not yet supported; only idle/halt/reboot have narrow x86_64 hooks. TSC/IRQ operations, VGA/serial, PS/2, ATA, and BIOS boot remain platform-specific.
- Use lowercase `snake_case` for functions/variables/files; `struct` tags and enum constants follow existing subsystem style, macros/constants are uppercase.
- Kernel `.c` files include local `"kernel.h"`; private kernel declarations belong in `src/kernel/kernel.h` (shell parser declarations in `parser.h`). Shared program ABI belongs in `include/kapi.h`; user programs include `"ulib.h"` and call through global `k` (`struct kapi`).
- Programs implement `int main(int argc, char **argv)` and are linked as PIE `ET_DYN`; use `k->` API calls and helpers from `src/prog/ulib.h`. Avoid libc assumptions: only the tiny helpers explicitly provided there are available.
- Kernel API wrappers in `api.c` mask interrupts around kernel calls; kernel code assumes it is not re-entered. Blocking wrappers may context-switch. Keep hardware access behind subsystem routines and preserve `HOSTTEST` compatibility where applicable.
- Filesystem access flows through VFS (`vfs.c`) and mounted ops: root SlabFS, `/tmp` ramfs, `/proc` generated procfs. SlabFS is flat full-path naming, not a directory-tree implementation.
- Tests exercise the actual kernel in a host process. Add/adjust `commands*.txt` scenarios and `tests/check.sh` expectations; test fixtures use a writable copied disk image, so never point test runs at user data.
- Build targets generate only under `build/`; boot stages enforce exact size limits. Image/program layout changes must respect linker scripts and `tools/mkimage.c` assumptions.