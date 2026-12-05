# Pebble 0.2 — a tiny preemptive x86_64 OS

Single core · preemptive scheduler · processes + threads · pipes · PIE ELF64 loader · writable log-structured disk
· 3 split-screen terminals · scripting shell · `top` / `bench` / editor / debug tools · Tetris.  ~6k lines, no libc,
build needs only `gcc` + binutils + `make`.

```
make              # build/pebble.img
make run          # QEMU window  (keyboard = PS/2, COM1 mirrored to your terminal)
make run-nox      # shell over the serial console (-nographic); arrows/Home/End work too
make test         # 22 automated checks on the REAL kernel code (no QEMU needed): scheduler, pipes, ELF, SlabFS, shell, editor, tetris
make run-multi    # boot with primary-master root image plus a blank 32 MiB secondary IDE disk
```
Run with ≥ 64 MiB RAM (`-m 128M`). Cross compiler: `make CC=x86_64-elf-gcc LD=x86_64-elf-ld OBJCOPY=x86_64-elf-objcopy`.
Real hardware: `dd if=build/pebble.img of=/dev/sdX` on a legacy-BIOS machine with an IDE/compat-mode disk.

## First five minutes
```
help                        ls /os/prog               tetris          # Left/Right/Up/Down/Space, p pause, q quit
split 2   (or Ctrl-B 2)     F2 → focus pane 2         spin 5 &        # burn CPU in the background
top                         # in the other pane: live per-task CPU%     (q quits)
bench                       edit /home/notes.txt      # Ctrl-S saves to disk — survives reboot
yes hi | head -n 3 | wc     for f in /os/prog/*; do echo $f; done | grep -c e
source /home/demo.sh        crash div0                # program dies with a register dump; system lives
```

## Screen: 1–3 horizontal panes
80×25 is split top→bottom into 1, 2 or 3 panes, each with a 1-row header (pane 1's header is a live status bar:
cpu %, heap, uptime, procs). Heights: 24 / 12+11 / 8+7+7 rows. Every pane is a separate virtual terminal with its own
shell; hidden terminals keep running and keep their screen contents.
`Ctrl-B 1|2|3` layout · `Ctrl-B o` next pane · `F1/F2/F3` focus VT (opens it if hidden) · `Ctrl-B Ctrl-B` literal ^B ·
`split N` builtin. Terminals understand an ANSI subset (cursor moves, `H J K m`, 16 fg/bg colours, `?25h/l`), so programs just
`printf` escape codes. Output of the focused terminal is mirrored to COM1, input comes from PS/2 *and* COM1.

## Processes, threads, scheduling
* **Task** = thread (own stack). **Process** = threads sharing an image, fd table (16), cwd, controlling terminal, pgid.
* 100 Hz timer, round-robin, TSC-exact CPU accounting. **Kernel code runs with interrupts off** — it is never re-entered, so the
  kernel needs *no locks*. **Program code runs with interrupts on** and is preempted; kernel tasks (shells, builtins) are cooperative
  and block on events. Every kernel API call is a short IF=0 critical section (≈40 ns), blocking calls just switch tasks inside it.
* Programs are **position-independent ELF64 (ET_DYN)**: the loader validates headers + every `PT_LOAD`, allocates one image in the heap,
  copies segments, zeroes `.bss`, applies `R_X86_64_RELATIVE` from `PT_DYNAMIC` (anything else is rejected). Many programs coexist.
* API (`include/kapi.h`): `spawn wait kill exit getpid`, `thread_create/join/exit gettid`, `sem_wait/post` (mutex = semaphore of 1),
  `yield sleep_ms ms tsc`, fds `read write open close dup2 pipe`, fs `readdir stat mkdir unlink`, `malloc free realloc`, tty `getkey pollkey tty_size`.
* A fault in a program prints a register dump, appends to `/proc/crash`, kills that process only. `Ctrl-C` kills the foreground job
  (even a busy loop — thanks to preemption). Kernel faults panic with registers.

## Shell (parser = recursive descent → AST, words expanded lazily)
```
a | b | c     a && b     a || b     a ; b     a &     ! a     ( subshell )     { group; }
if … ; then … ; elif … ; else … ; fi        while/until … ; do … ; done        for x in a b *.txt ; do … ; done
> >> < 2> 2>>  2>&1  >&2       $VAR ${V:-default} $? $$ $# $1..      $(cmd)   $((1+2*x))      * ? [a-z] (any path depth)
'single'  "double $x"  \escape  # comment  ~      aliases      multi-line input (> prompt)      scripts: source f / ./x.sh
```
Builtins: `help cd pwd echo ls cat set/export env unset alias unalias history jobs wait kill clear split source test/[ read time type
true false : disk ver reboot halt`. Programs live in `/os/prog`; `time cmd` prints real time and Mcycles.
Line editor: ←/→ Home/End Del, ↑/↓ history, Tab completes commands and paths, Ctrl-A/E/U/L/C. `/etc/profile` runs at start (aliases).

## Monitoring = plain text in /proc (tools are ordinary programs)
`/proc/{tasks,procs,mem,cpu,uptime,mounts,log,crash,irq,version}` generated on open. Programs: `ps [-t]`, `top [-n N]`, `free`, `uptime`;
`dmesg` is an alias for `cat /proc/log`. Add your own tool by parsing a file — no new syscalls needed.

## Benchmark
`bench [cpu mem alloc call ctx pipe disk fs spawn]` — integer throughput, memcpy MiB/s, malloc+free ns, kernel-call ns, **context-switch ns**
(semaphore ping-pong between two threads), pipe MiB/s, ATA PIO read KiB/s, open+close ns, **spawn+wait µs** (ELF read+relocate+run+reap).

## Editor, debug tools, game (all ordinary ELF programs in `src/prog/`)
* `edit FILE` — full-screen: arrows, PgUp/PgDn, Home/End, Ctrl-S save, Ctrl-Q quit, Ctrl-F find, Ctrl-G goto, Ctrl-K/Ctrl-U cut/paste line; redraws on pane resize.
* `peek ADDR [LEN]`, `poke ADDR VAL [size]` (ring 0 memory, first 1 GiB), `crash unmapped|div0|ud2|gp|hang`, `dmesg`, `hexdump`, `ps -t`, `top`.
  Crash reports give `entry+offset` of the faulting `rip` (use `objdump -d build/prog/NAME`).
* `tetris` — colour cells = two spaces with a background colour; needs a 22-row pane (`Ctrl-B 1`).
* Utilities: `wc grep head seq yes sleep cp mv mkdir rm calc fib args hello spin tdemo`.

## Multiple disks and partitions
Four legacy IDE positions are detected independently. `/dev/hd0` through `/dev/hd3` expose disks; partition nodes use names such as `/dev/hd1p1`. `/proc/disks` and `/proc/partitions` provide machine-readable information. `lsblk` displays the hierarchy, `blkid` identifies signatures, and `fdisk 1` manages a secondary disk. `fdisk` refuses the active root disk `hd0`.

## Disk layout: SlabFS (custom, log-structured, writable)
```
LBA 0 stage1 | 1..16 stage2 | 32 superblock | 64.. kernel | 1152.. NAME TABLE (512 × 64-byte slots) | data: contiguous 4 KiB-aligned extents
```
* **Names, not trees.** A file is `{full path, lba, size}` in an open-addressed hash table keyed by FNV-1a of the *whole path*; the table is
  cached in RAM → `open()` is one hash + ~1 probe (≈80 ns). No inodes, indirect blocks or bitmaps.
* **One ATA command per read:** every file is a single contiguous extent; the driver reads straight into the caller's buffer.
* **Writes append.** Saving a file buffers it in RAM; on `close` the new extent is written at the log head, then the superblock log head,
  then the 64-byte name entry (data → head → name, so a crash leaks space but never exposes garbage). Overwrites orphan the old extent;
  delete = tombstone. `free` shows live vs. log usage. Mount points: `/tmp` RAM, `/proc` generated.
* Limits: path ≤ 39 chars, 384 live names at 75% load, no compaction yet (`PEBBLE_IMG_MB=64 make` for a bigger log).

## Memory map
`0x10000` kernel (+32 KiB boot/idle stack) · `0x400000–0x4000000` heap (task stacks, ELF images, buffers) · identity-mapped first 1 GiB, 2 MiB pages.

## Repo map
```
include/{kapi.h,slab.h}
linker/{kernel.ld,prog.ld}
src/boot/x86_64/bios/{stage1.S,stage2.S}
src/arch/x86_64/{entry.S,ctx.S,cpu.c,elf.c,io.h,memory.h,trap.h}
src/platform/pc/{ata_pio.c,pc_input.c,console.c}
src/kernel/{api.c,heap.c,io.c,lib.c,main.c,procfs.c,ramfs.c,sched.c,slabfs.c,term.c,vfs.c,kernel.h}
src/prog/{*.c,start.c,ulib.h,parser.c,parser.h}
tools/mkimage.c   rootfs/   tests/   build/
```

## Design notes / honest limits
* **Zero-bloat choices:** no locks (IF=0 kernel), no syscall ABI (function table), no VM (identity map), no signals (kill + Ctrl-C), text `/proc` instead of new calls,
  names-not-trees filesystem, shell scripting instead of a config language.
* **No memory protection:** programs run in ring 0 in one address space. A wild pointer *inside a program* is caught only if it faults; a stack overflow or bad pointer
  passed to a kernel call can corrupt the kernel. Isolation path: TSS + ring 3 + per-process page tables + `syscall`.
* Single core, polled ATA PIO (primary master), fds 0–2 only redirectable, no job suspension (^Z), pipes capped at 4 KiB buffers, `/tmp` flat.

## Testing status
`make test` runs the real scheduler (asm context switch), pipes, spawn/wait, PIE loader, SlabFS reads **and writes** (including a second "boot" that reads back
earlier writes), VFS, procfs, terminal emulator + 3-pane layout, parser, shell, editor (injected keys), Tetris (VGA screen dump) and the benchmark in a normal process
(ATA = a file, VGA = a buffer). Bootloader encodings, ISR frame layout and image layout were disassembled/checked.
