# Pebble Unix-like mounts and SlabFS tools

This source overlay targets `ldev1337/pebble` `main` as inspected on 2026-12-20.

## Contents

- Complete replacement: `src/kernel/vfs.c`, `src/kernel/slabfs.c`
- New commands: `mount`, `umount`, `mkfs.slabfs`, `fsck.slabfs`
- Shared userland helper: `src/prog/slabutil.h`
- `apply.py`: copies the replacement/new files and applies the smaller integration edits to the existing KAPI, kernel header, I/O, API, procfs, Makefile, image builder, host-test harness, and README.

## Apply

Extract this archive, `cd` to the root of your Pebble checkout, then run:

```sh
python3 /path/to/pebble-unix-mounts/apply.py
make clean
make -j2
make test
```

The script checks each expected source fragment before changing it. If it finds a mismatch, it stops rather than silently making a partial edit. Commit or back up your checkout before applying.

## Semantics

- Dynamic mount table, longest-prefix path routing, and per-mount SlabFS state.
- Supports `slabfs` on `/dev/diskN`; built-in `/`, `/tmp`, `/proc`, and `/dev` mounts cannot be unmounted.
- Mountpoints must already exist and be directories. A mounted device cannot be mounted twice.
- `-o ro` denies writes. Unmount rejects open descriptors, descendant mounts, and processes whose CWD is under the mountpoint.
- `/proc/mounts` reports source, target, filesystem, and ro/rw state.
- `mkfs.slabfs` preserves sectors before the SlabFS name table and writes the superblock last. It refuses mounted devices.
- `fsck.slabfs` is read-only and checks metadata, path/parent validity, extent bounds/overlap, and stored CRCs. It does not repair.

## Scope

This is a focused SlabFS implementation, not a generic Linux VFS port. It does not implement partition parsing, arbitrary filesystem drivers, bind mounts, remounting, permissions, or `mount -a`/fstab. The mount table is fixed-capacity (16 entries). Paths retain Pebble's existing 39-character SlabFS limit.

## Verification status

The archive was assembled from the GitHub `main` source inspected for this task. This environment did not have a resolvable GitHub clone or a local Pebble checkout, so the integrated tree has **not** been compiled or boot-tested here. Run the build and tests above before using it on disk images. Do not run `mkfs.slabfs` against a disk containing data you need; it is destructive to the selected device's SlabFS metadata region and file data layout.
