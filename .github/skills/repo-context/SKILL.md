---
name: repo-context
description: "Use this skill before searching or running commands in this Pebble repository. Contains the exact file map, architecture rules, verified build and test commands, and minimal-work conventions."
---

# Pebble Repository Context

## Anti-Waste Rules
- Read this skill before repository searches or commands. Use the named paths and Makefile targets below; do not guess commands.
- Do the least work that meets the need. Make no unrelated cleanup or refactor, and change only files directly required by the request.
- Prefer targeted reads and exact paths. Do not run broad `find` or `grep` searches.
- Ignore generated `build/`, cache `.cache/`, and Git internals `.git/`; do not inspect them unless the task concerns generated output.
- This is a freestanding C/assembly OS, not a package-based application. There is no dependency tree or package-manager convention to search.

## Exact File and Folder Map
- `Makefile`: GCC/binutils build, QEMU targets, and host test harness.
- `README.md`: features, shell usage, architecture, disk layout, and test coverage.
- `compile_commands.json`: compile database.
- `include/kapi.h`: kernel-to-user API table, ABI structs, constants, and syscall-style wrappers.
- `include/slab.h`: SlabFS on-disk structures shared with image tooling.
- `linker/kernel.ld`: kernel ELF layout.
- `linker/prog.ld`: PIE user-program layout.
- `src/boot/x86_64/bios/{stage1,stage2}.S`: BIOS boot stages.
- `src/arch/x86_64/{entry,ctx,cpu,elf,io,memory,trap}.S/.c/.h`: entry, context switching, CPU and interrupt setup, ELF64 loader, memory interfaces, and private x86_64 types.
- `src/platform/pc/{ata_pio,pc_input,console}.c`: ATA PIO, PS/2/COM1 input, and VGA/COM1 console implementations.
- `src/kernel/{api,heap,io,lib,main,procfs,ramfs,sched,slabfs,term,vfs}.c`: core API, memory, process scheduling, I/O, filesystems, terminal, and initialization.
- `src/kernel/kernel.h`: private kernel types, constants, and subsystem declarations.
- `src/prog/{start.c,ulib.h,parser.c,parser.h}`: user entry point, user helpers and API macros, and shell parser implementation.
- `src/prog/*.c`: individual PIE command-line programs; `Makefile` `PROGS` is the build list.
- `tools/mkimage.c`: constructs the bootable disk image.
- `rootfs/etc/{motd,profile}` and `rootfs/home/{demo.sh,notes.txt}`: initial disk image files.
- `tests/host_test.c`: host harness for kernel scheduler, pipes, ELF loader, SlabFS, and shell.
- `tests/commands{,2,3,4}.txt`: boot, persistence, editor/panes, and Tetris scenarios.
- `tests/check.sh`: assertions over full `make test` logs.
- `tests/rename.h`: symbol remapping for the host build.
- No web UI, HTTP routes/controllers, database models, external package manifests, or separate lint/typecheck configuration.

## Verified Commands
- Build: `make -j2` or `make`; output is `build/pebble.img`.
- Serial console: `make run-nox`; graphical window: `make run`. Both require QEMU.
- Full tests: `make test`.
- One fixture: `make build/pebble.img build/host_test && cp build/pebble.img build/test.img && timeout 120 build/host_test build/test.img < tests/commands.txt`
- Lint/typecheck: no dedicated target exists. Use compiler warnings from the freestanding build.
- Clean: `make clean`.
- Cross compiler override: `make CC=x86_64-elf-gcc LD=x86_64-elf-ld OBJCOPY=x86_64-elf-objcopy`.

## Architecture and Coding Rules
- C11/GNU extensions and x86_64 assembly; no libc or dynamic runtime.
- Build flags and source lists live in `Makefile`.
- Use lowercase `snake_case` for functions, variables, and files. Follow existing style for struct tags, enum constants, macros, and constants.
- Use `/* ... */` for comments; do not add `//` comments.
- Kernel `.c` files include local `"kernel.h"`; private declarations belong in `src/kernel/kernel.h`.
- Shared ABI belongs in `include/kapi.h`; user programs include `"ulib.h"` and call through global `k` (`struct kapi`).
- User programs use `int main(int argc, char **argv)` and remain freestanding PIE `ET_DYN` binaries.
- Kernel API wrappers in `api.c` mask interrupts around kernel calls. Blocking wrappers may context-switch; hardware access belongs behind subsystem routines and preserve `HOSTTEST` compatibility.
- VFS (`vfs.c`) mounts root SlabFS, `/tmp` ramfs, and `/proc` procfs.
- SlabFS uses flat full-path names rather than a directory-tree implementation.
- Tests use a writable copy of `build/pebble.img`; never run test fixtures against user data.
- Image, boot, program, and linker-layout changes must respect `linker/*.ld`, `tools/mkimage.c`, and boot-stage size limits.