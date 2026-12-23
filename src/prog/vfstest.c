#include "ulib.h"

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

#ifndef KPATH_MAX
#define KPATH_MAX 256
#endif

static int passed;
static int failed;

static void report_fail(const char *name, const char *detail, int got, int exp) {
    failed++;
    printf("[FAIL] %s: %s (got=%d [%s], exp=%d [%s])\n", name, detail, got, got < 0 ? strerror(got) : "ok", exp, exp < 0 ? strerror(exp) : "ok");
}

#define CHECK(name, cond, detail)                                                                                                                                                                                                                             \
    do {                                                                                                                                                                                                                                                      \
        if (cond) {                                                                                                                                                                                                                                           \
            passed++;                                                                                                                                                                                                                                         \
        } else {                                                                                                                                                                                                                                              \
            report_fail((name), (detail), 0, 1);                                                                                                                                                                                                              \
        }                                                                                                                                                                                                                                                     \
    } while (0)

#define CHECK_EQ(name, got, exp, detail)                                                                                                                                                                                                                      \
    do {                                                                                                                                                                                                                                                      \
        int _g = (int)(got);                                                                                                                                                                                                                                  \
        int _e = (int)(exp);                                                                                                                                                                                                                                  \
        if (_g == _e) {                                                                                                                                                                                                                                       \
            passed++;                                                                                                                                                                                                                                         \
        } else {                                                                                                                                                                                                                                              \
            report_fail((name), (detail), _g, _e);                                                                                                                                                                                                            \
        }                                                                                                                                                                                                                                                     \
    } while (0)

static void rm_rf(const char *path) {
    struct kstat st;
    if (lstat(path, &st) < 0) return;
    if (st.type == KT_DIR) {
        struct kdirent d;
        int idx = 0;
        while (readdir(path, idx, &d) == 0) {
            if (!strcmp(d.name, ".") || !strcmp(d.name, "..")) {
                idx++;
                continue;
            }
            char child[KPATH_MAX];
            if (path_join(child, sizeof child, path, d.name) < 0) break;
            rm_rf(child);
        }
    }
    unlink(path);
}

static int write_file(const char *path, int flags, const void *data, usize len) {
    int fd = open(path, flags);
    if (fd < 0) return fd;
    long r = writeall(fd, data, len);
    int cr = close(fd);
    return r < 0 ? (int)r : cr;
}

static long read_file(const char *path, char *buf, usize cap) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return fd;
    usize off = 0;
    while (off + 1 < cap) {
        long r = read(fd, buf + off, cap - 1 - off);
        if (r < 0) {
            close(fd);
            return r;
        }
        if (r == 0) break;
        off += (usize)r;
    }
    buf[off] = 0;
    close(fd);
    return (long)off;
}

static void test_path_resolution(void) {
    char out[KPATH_MAX];

    CHECK_EQ("path.norm", abspath("///tmp//vfstest/./a/../b//c", out, sizeof out), 0, "normalize slashes and dots");
    CHECK("path.norm_str", !strcmp(out, "/tmp/vfstest/b/c"), "normalized output mismatch");

    CHECK_EQ("path.root_clamp", abspath("/../../../../tmp", out, sizeof out), 0, "clamp .. at root");
    CHECK("path.root_clamp_str", !strcmp(out, "/tmp"), "root clamp output mismatch");

    CHECK_EQ("path.chdir", chdir("/tmp/vfstest"), 0, "chdir to /tmp/vfstest");
    CHECK_EQ("path.rel", abspath("sub/../rel.txt", out, sizeof out), 0, "resolve relative path from cwd");
    CHECK("path.rel_str", !strcmp(out, "/tmp/vfstest/rel.txt"), "relative path mismatch");

    char tiny[8];
    CHECK_EQ("path.nametoolong", abspath("/tmp/vfstest/exceeds_buffer", tiny, sizeof tiny), E_NAMETOOLONG, "reject oversized path");
}

static void test_file_io_and_flags(void) {
    const char *f1 = "/tmp/vfstest/io.txt";
    char buf[128];

    CHECK_EQ("io.creat_excl", write_file(f1, O_CREAT | O_EXCL | O_WRONLY, "hello", 5), 0, "create new file with O_EXCL");
    CHECK_EQ("io.excl_exist", open(f1, O_CREAT | O_EXCL | O_WRONLY), E_EXIST, "O_CREAT|O_EXCL fails when file exists");

    int fd = open(f1, O_RDWR);
    CHECK("io.open_rdwr", fd >= 0, "open O_RDWR");
    if (fd >= 0) {
        CHECK_EQ("io.lseek_end", (int)lseek(fd, 0, SEEK_END), 5, "seek to EOF");
        CHECK_EQ("io.write_tail", (int)write(fd, " world", 6), 6, "write at EOF");
        CHECK_EQ("io.lseek_set", (int)lseek(fd, 6, SEEK_SET), 6, "seek to offset 6");
        long n = read(fd, buf, 5);
        buf[n > 0 ? n : 0] = 0;
        CHECK("io.pread_check", n == 5 && !strcmp(buf, "world"), "read after seek");
        CHECK_EQ("io.fsync", fsync(fd), 0, "fsync file");
        CHECK_EQ("io.ftruncate", ftruncate(fd, 5), 0, "ftruncate shrink to 5");
        struct kstat st;
        CHECK_EQ("io.fstat", fstat(fd, &st), 0, "fstat open fd");
        CHECK_EQ("io.fstat_size", (int)st.size, 5, "size reflects ftruncate");
        close(fd);
    }

    int afd = open(f1, O_WRONLY | O_APPEND);
    CHECK("io.open_append", afd >= 0, "open O_APPEND");
    if (afd >= 0) {
        CHECK_EQ("io.append_seek0", (int)lseek(afd, 0, SEEK_SET), 0, "seek 0 on O_APPEND fd");
        CHECK_EQ("io.append_write", (int)write(afd, "!", 1), 1, "write with O_APPEND");
        close(afd);
    }
    long rn = read_file(f1, buf, sizeof buf);
    CHECK("io.append_verify", rn == 6 && !strcmp(buf, "hello!"), "O_APPEND appended at EOF despite seek");

    CHECK_EQ("io.trunc", write_file(f1, O_WRONLY | O_TRUNC, "reset", 5), 0, "O_TRUNC overwrites file");
    rn = read_file(f1, buf, sizeof buf);
    CHECK("io.trunc_verify", rn == 5 && !strcmp(buf, "reset"), "O_TRUNC content verified");

    CHECK_EQ("io.chmod", chmod(f1, 0755), 0, "chmod 0755");
    struct kstat st;
    CHECK_EQ("io.stat_mode", stat(f1, &st), 0, "stat after chmod");
    CHECK_EQ("io.mode_bits", (int)(st.mode & 0777), 0755, "mode bits updated");
    CHECK_EQ("io.type_file", st.type, KT_FILE, "vnode type is KT_FILE");

    CHECK_EQ("io.open_dir_wr", open("/tmp/vfstest", O_WRONLY), E_ISDIR, "opening directory for write returns E_ISDIR");
}

static void test_slabfs_commit_semantics(void) {
    const char *sf = "/vfstest_slab/commit.txt";
    char buf[128];

    CHECK_EQ("slab.mkdir", mkdir("/vfstest_slab"), 0, "mkdir on root slabfs");
    CHECK_EQ("slab.creat", write_file(sf, O_CREAT | O_WRONLY, "alpha-", 6), 0, "initial commit write");
    CHECK_EQ("slab.append", write_file(sf, O_WRONLY | O_APPEND, "beta", 4), 0, "preload and append commit write");

    long n = read_file(sf, buf, sizeof buf);
    CHECK("slab.append_verify", n == 10 && !strcmp(buf, "alpha-beta"), "slabfs commit preserved and appended data");

    CHECK_EQ("slab.trunc", write_file(sf, O_WRONLY | O_TRUNC, "fresh", 5), 0, "O_TRUNC commit write");
    n = read_file(sf, buf, sizeof buf);
    CHECK("slab.trunc_verify", n == 5 && !strcmp(buf, "fresh"), "slabfs O_TRUNC replaced content");

    CHECK_EQ("slab.missing_parent", open("/vfstest_slab/no_such_dir/x", O_CREAT | O_WRONLY), E_NOENT, "reject O_CREAT under missing parent");
}

static void test_symlinks(void) {
    const char *dir = "/tmp/vfstest/sym";
    const char *tgt = "/tmp/vfstest/sym/target.txt";
    const char *l3 = "/tmp/vfstest/sym/l3";
    const char *l2 = "/tmp/vfstest/sym/l2";
    const char *l1 = "/tmp/vfstest/sym/l1";
    char buf[KPATH_MAX];
    struct kstat st;

    CHECK_EQ("sym.mkdir", mkdir(dir), 0, "mkdir sym test dir");
    CHECK_EQ("sym.target", write_file(tgt, O_CREAT | O_WRONLY, "chained-payload", 15), 0, "write symlink target");
    CHECK_EQ("sym.mk_l3", symlink("target.txt", l3), 0, "create relative symlink l3 -> target.txt");
    CHECK_EQ("sym.mk_l2", symlink("l3", l2), 0, "create relative symlink l2 -> l3");
    CHECK_EQ("sym.mk_l1", symlink("/tmp/vfstest/sym/l2", l1), 0, "create absolute symlink l1 -> l2");

    long rl = readlink(l1, buf, sizeof buf - 1);
    if (rl >= 0) buf[rl] = 0;
    CHECK("sym.readlink", rl == (long)strlen("/tmp/vfstest/sym/l2") && !strcmp(buf, "/tmp/vfstest/sym/l2"), "readlink returns raw target");
    CHECK_EQ("sym.readlink_reg", (int)readlink(tgt, buf, sizeof buf), E_INVAL, "readlink on regular file fails with E_INVAL");

    CHECK_EQ("sym.lstat", lstat(l1, &st), 0, "lstat symlink");
    CHECK_EQ("sym.lstat_type", st.type, KT_LINK, "lstat reports KT_LINK");

    CHECK_EQ("sym.stat_chain", stat(l1, &st), 0, "stat follows multi-hop symlink chain");
    CHECK_EQ("sym.stat_type", st.type, KT_FILE, "stat reports target KT_FILE");
    CHECK_EQ("sym.stat_size", (int)st.size, 15, "stat reports target file size");

    long n = read_file(l1, buf, sizeof buf);
    CHECK("sym.open_chain", n == 15 && !strcmp(buf, "chained-payload"), "open follows symlink chain");
    CHECK_EQ("sym.nofollow", open(l1, O_RDONLY | O_NOFOLLOW), E_LOOP, "O_NOFOLLOW rejects symlink with E_LOOP");

    int rfd = open(tgt, O_RDONLY | O_NOFOLLOW);
    CHECK("sym.nofollow_reg", rfd >= 0, "O_NOFOLLOW succeeds on regular file");
    if (rfd >= 0) close(rfd);

    /* Symlink loop detection */
    const char *la = "/tmp/vfstest/sym/loop_a";
    const char *lb = "/tmp/vfstest/sym/loop_b";
    CHECK_EQ("sym.loop_a", symlink("loop_b", la), 0, "create loop_a -> loop_b");
    CHECK_EQ("sym.loop_b", symlink("loop_a", lb), 0, "create loop_b -> loop_a");
    CHECK_EQ("sym.loop_stat", stat(la, &st), E_LOOP, "stat detects symlink cycle with E_LOOP");
    CHECK_EQ("sym.loop_open", open(la, O_RDONLY), E_LOOP, "open detects symlink cycle with E_LOOP");
    CHECK_EQ("sym.loop_lstat", lstat(la, &st), 0, "lstat succeeds on cyclic symlink");

    /* Dangling symlink + O_CREAT */
    const char *dang = "/tmp/vfstest/sym/dangling";
    const char *ghost = "/tmp/vfstest/sym/ghost.txt";
    CHECK_EQ("sym.dangling_mk", symlink("ghost.txt", dang), 0, "create dangling symlink");
    CHECK_EQ("sym.dangling_lstat", lstat(dang, &st), 0, "lstat succeeds on dangling symlink");
    CHECK_EQ("sym.dangling_stat", stat(dang, &st), E_NOENT, "stat fails with E_NOENT on dangling symlink");
    CHECK_EQ("sym.dangling_creat", write_file(dang, O_CREAT | O_WRONLY, "via-link", 8), 0, "O_CREAT through dangling symlink creates target");
    n = read_file(ghost, buf, sizeof buf);
    CHECK("sym.dangling_verify", n == 8 && !strcmp(buf, "via-link"), "target file created via dangling symlink");

    /* Cross-mount symlink (/tmp -> /proc) */
    const char *xlnk = "/tmp/vfstest/sym/proc_ver";
    CHECK_EQ("sym.xmount_mk", symlink("/proc/version", xlnk), 0, "create cross-mount symlink to /proc/version");
    n = read_file(xlnk, buf, sizeof buf);
    CHECK("sym.xmount_read", n > 0, "read through cross-mount symlink");
    CHECK_EQ("sym.xmount_ro", open(xlnk, O_WRONLY), E_ROFS, "cross-mount symlink enforces destination MNT_RDONLY");
}

static void test_dirs_rename_and_exdev(void) {
    const char *d = "/tmp/vfstest/dir";
    const char *a = "/tmp/vfstest/dir/a.txt";
    const char *b = "/tmp/vfstest/dir/b.txt";
    char buf[64];

    CHECK_EQ("dir.mkdir", mkdir(d), 0, "create directory");
    CHECK_EQ("dir.mkdir_exist", mkdir(d), E_EXIST, "duplicate mkdir returns E_EXIST");
    CHECK_EQ("dir.file_a", write_file(a, O_CREAT | O_WRONLY, "first", 5), 0, "create a.txt");
    CHECK_EQ("dir.file_b", write_file(b, O_CREAT | O_WRONLY, "second", 6), 0, "create b.txt");

    int saw_a = 0, saw_b = 0;
    struct kdirent ent;
    for (int i = 0; readdir(d, i, &ent) == 0; i++) {
        if (!strcmp(ent.name, "a.txt")) saw_a = 1;
        if (!strcmp(ent.name, "b.txt")) saw_b = 1;
    }
    CHECK("dir.readdir", saw_a && saw_b, "readdir enumerated both directory entries");

    CHECK_EQ("dir.rename_atomic", rename(a, b), 0, "atomic rename overwrite within same mount");
    struct kstat st;
    CHECK_EQ("dir.rename_gone", stat(a, &st), E_NOENT, "old path removed after rename");
    long n = read_file(b, buf, sizeof buf);
    CHECK("dir.rename_content", n == 5 && !strcmp(buf, "first"), "destination replaced with source content");

    CHECK_EQ("dir.exdev", rename(b, "/vfstest_slab/moved.txt"), E_EXDEV, "cross-mount rename returns E_EXDEV");
    CHECK_EQ("dir.unlink", unlink(b), 0, "unlink regular file");
    CHECK_EQ("dir.rmdir", unlink(d), 0, "unlink empty directory");
}

static void test_proc_and_devfs(void) {
    char buf[512];
    long n = read_file("/proc/mounts", buf, sizeof buf);
    CHECK("proc.mounts_read", n > 0, "read /proc/mounts snapshot");
    CHECK("proc.has_root", strstr(buf, " / slabfs ") != 0, "/proc/mounts lists root slabfs");
    CHECK("proc.has_tmp", strstr(buf, " /tmp ramfs ") != 0, "/proc/mounts lists /tmp ramfs");
    CHECK("proc.has_proc", strstr(buf, " /proc procfs ro ") != 0, "/proc/mounts lists /proc procfs ro");
    CHECK("proc.has_dev", strstr(buf, " /dev devfs ") != 0, "/proc/mounts lists /dev devfs");

    CHECK_EQ("proc.ro_open", open("/proc/mounts", O_WRONLY), E_ROFS, "reject write open on /proc");
    CHECK_EQ("proc.ro_creat", open("/proc/newfile", O_CREAT | O_WRONLY), E_ROFS, "reject O_CREAT on /proc");
    CHECK_EQ("proc.ro_unlink", unlink("/proc/mounts"), E_ROFS, "reject unlink on /proc");
    CHECK_EQ("proc.ro_mkdir", mkdir("/proc/sub"), E_ROFS, "reject mkdir on /proc");
    CHECK_EQ("proc.ro_chmod", chmod("/proc/mounts", 0644), E_ROFS, "reject chmod on /proc");
    CHECK_EQ("proc.ro_symlink", symlink("x", "/proc/lnk"), E_ROFS, "reject symlink on /proc");

    struct kstat st;
    CHECK_EQ("dev.stat", stat("/dev", &st), 0, "stat /dev mountpoint");
    CHECK_EQ("dev.is_dir", st.type, KT_DIR, "/dev is KT_DIR");
}

static void test_mounts(const char *disk_dev) {
    const char *mnt = "/tmp/vfstest/mnt";
    const char *reg = "/tmp/vfstest/notadir";
    CHECK_EQ("mnt.mkdir", mkdir(mnt), 0, "create mountpoint directory");
    CHECK_EQ("mnt.reg", write_file(reg, O_CREAT | O_WRONLY, "x", 1), 0, "create regular file");

    CHECK_EQ("mnt.rel_target", mountfs("/dev/disk0", "rel/mnt", "slabfs", 0), E_INVAL, "reject relative mount target");
    CHECK_EQ("mnt.bad_fs", mountfs("/dev/disk0", mnt, "ext2", 0), E_INVAL, "reject unsupported filesystem type");
    CHECK_EQ("mnt.bad_flags", mountfs("/dev/disk0", mnt, "slabfs", 0x100), E_INVAL, "reject unsupported mount flags");
    CHECK_EQ("mnt.root_busy", mountfs("/dev/disk0", "/", "slabfs", 0), E_BUSY, "reject mounting over /");
    CHECK_EQ("mnt.bad_dev", mountfs("/dev/sda1", mnt, "slabfs", 0), E_INVAL, "reject non-/dev/diskN source");
    CHECK_EQ("mnt.no_dev", mountfs("/dev/disk999", mnt, "slabfs", 0), E_NOENT, "reject out-of-range disk number");
    CHECK_EQ("mnt.notdir", mountfs("/dev/disk0", reg, "slabfs", 0), E_NOTDIR, "reject non-directory mount target");

    CHECK_EQ("umnt.builtin_tmp", umountfs("/tmp"), E_BUSY, "reject unmounting builtin /tmp");
    CHECK_EQ("umnt.builtin_root", umountfs("/"), E_BUSY, "reject unmounting builtin /");
    CHECK_EQ("umnt.noent", umountfs("/tmp/vfstest/no_such_mnt"), E_NOENT, "reject unmounting nonexistent mount");

    if (disk_dev && *disk_dev) {
        int r = mountfs(disk_dev, mnt, "slabfs", 0);
        CHECK_EQ("mnt.live_mount", r, 0, "mount live slabfs block device");
        if (r == 0) {
            CHECK_EQ("mnt.dup_target", mountfs(disk_dev, mnt, "slabfs", 0), E_BUSY, "reject duplicate mount target/device");

            int fd = open("/tmp/vfstest/mnt/hold.txt", O_CREAT | O_RDWR);
            CHECK("mnt.live_open", fd >= 0, "create file on mounted slabfs");
            if (fd >= 0) {
                CHECK_EQ("umnt.busy_fd", umountfs(mnt), E_BUSY, "reject umount while file descriptor is open");
                close(fd);
            }

            CHECK_EQ("mnt.chdir_in", chdir(mnt), 0, "chdir into mounted filesystem");
            CHECK_EQ("umnt.busy_cwd", umountfs(mnt), E_BUSY, "reject umount while process cwd is inside mount");
            chdir("/tmp/vfstest");

            CHECK_EQ("umnt.live_ok", umountfs(mnt), 0, "umount idle slabfs mount");

            if (mountfs(disk_dev, mnt, "slabfs", MNT_RDONLY) == 0) {
                CHECK_EQ("mnt.ro_write", open("/tmp/vfstest/mnt/ro.txt", O_CREAT | O_WRONLY), E_ROFS, "MNT_RDONLY rejects file creation");
                CHECK_EQ("umnt.ro_ok", umountfs(mnt), 0, "umount read-only slabfs mount");
            }
        }
    }
}

int main(int argc, char **argv) {
    char orig_cwd[KPATH_MAX];
    if (abspath(".", orig_cwd, sizeof orig_cwd) < 0) strlcpy(orig_cwd, "/", sizeof orig_cwd);

    rm_rf("/tmp/vfstest");
    rm_rf("/vfstest_slab");

    if (mkdir("/tmp/vfstest") < 0) {
        printf("vfstest: failed to create /tmp/vfstest\n");
        return 1;
    }

    puts("=== Pebble VFS Self-Test ===");
    test_path_resolution();
    test_file_io_and_flags();
    test_slabfs_commit_semantics();
    test_symlinks();
    test_dirs_rename_and_exdev();
    test_proc_and_devfs();
    test_mounts(argc > 1 ? argv[1] : 0);

    chdir(orig_cwd);
    rm_rf("/tmp/vfstest");
    rm_rf("/vfstest_slab");

    printf("=== Result: %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}