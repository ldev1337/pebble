/* Kernel API table handed to every ELF program as its 3rd argument (_start(argc, argv, api)).
 * Programs are position-independent ELF64 (ET_DYN). Calls run the kernel with interrupts
 * masked (a tiny critical section); program code itself is preemptible.                  */
#ifndef KAPI_H
#define KAPI_H
#include "../types.h"
#include <stddef.h>

#define KAPI_VERSION 9
#define KPATH_MAX 256

enum {
    E_NOENT = -2,   E_SRCH = -3,    E_IO = -5,      E_NOEXEC = -8,   E_BADF = -9,          E_NOMEM = -12,
    E_BUSY = -16,   E_EXIST = -17,  E_EXDEV = -18,  E_NOTDIR = -20,  E_ISDIR = -21,        E_INVAL = -22,
    E_NFILE = -23,  E_NOSPC = -28,  E_ROFS = -30,   E_PIPE = -32,    E_NAMETOOLONG = -36,  E_NOTEMPTY = -39,
    E_LOOP = -40
};
enum {
    O_RDONLY = 0,     O_WRONLY = 1,      O_RDWR = 2,   O_CREAT = 0x40,  O_EXCL = 0x80,  O_NOFOLLOW = 0x100,
    O_TRUNC = 0x200,  O_APPEND = 0x400,  KT_FILE = 1,  KT_DIR = 2,      KT_LINK = 3
};
enum {
    KEY_UP = 0x100,   KEY_DOWN = 0x101,  KEY_LEFT = 0x102,  KEY_RIGHT = 0x103,  KEY_HOME = 0x104,  KEY_END = 0x105,
    KEY_DEL = 0x106,  KEY_PGUP = 0x107,  KEY_PGDN = 0x108,  KEY_INS = 0x109,    KEY_F1 = 0x110
};

enum {
    MNT_RDONLY = 1,  KSEEK_SET = 0,  KSEEK_CUR = 1,  KSEEK_END = 2
};

struct kdirent {
    char name[128];
    u32 size;
    u8 type;
};
struct kstat {
    u64 size;
    u64 mtime;
    u64 ctime;
    u32 ino;
    u32 mode;
    u8 type;
};
struct kapi {
    u32 version;
    /* stdio (fd 1) */
    void (*putc)(int c);
    void (*puts)(const char *s);
    int (*printf)(const char *fmt, ...);
    /* file descriptors */
    long (*read)(int fd, void *buf, usize n);
    long (*write)(int fd, const void *buf, usize n);
    int (*open)(const char *path, int flags); /* relative to cwd; <0 = -errno */
    int (*close)(int fd);
    int (*dup2)(int oldfd, int newfd);
    int (*pipe)(int fds[2]);
    /* filesystem */
    int (*readdir)(const char *path, int idx, struct kdirent *d);
    int (*stat)(const char *path, struct kstat *st);
    int (*mkdir)(const char *path);
    int (*unlink)(const char *path);
    int (*abspath)(const char *p, char *out, usize n);
    const char *(*getenv)(const char *name);
    /* memory */
    void *(*malloc)(usize n);
    void (*free)(void *p);
    void *(*realloc)(void *p, usize n);
    /* terminal */
    int (*getkey)(void);  /* blocking raw key */
    int (*pollkey)(void); /* -1 if none */
    void (*tty_size)(int *w, int *h);
    /* time */
    u64 (*ms)(void); /* since boot */
    u64 (*clock_ticks)(void);
    u64 (*clock_khz)(void);
    void (*sleep_ns)(u64 ns); /* wake latency = timer period (1 ms) */
    void (*yield)(void);
    /* processes */
    int (*getpid)(void);
    int (*gettid)(void);
    int (*spawn)(const char *path, char **argv, int fd0, int fd1, int fd2); /* -1 = inherit */
    int (*wait)(int pid, int *status);
    int (*waitpid)(int pid, int *status, int flags);
    int (*kill)(int pid);
    void (*exit)(int code);
    /* threads + sync */
    int (*thread_create)(void (*fn)(void *), void *arg);
    int (*thread_join)(int tid);
    void (*thread_exit)(void);
    void (*sem_wait)(volatile int *s);
    void (*sem_post)(volatile int *s);
    const char *(*strerror)(int e);
    int (*chdir)(const char *path);
    void (*set_foreground)(int pid);
    long (*seek)(int fd, long offset, int whence);
    int (*mount)(const char *source, const char *target, const char *type, int flags);
    int (*umount)(const char *target);
    /* KAPI v8 additions (POSIX basics) */
    int (*fstat)(int fd, struct kstat *st);
    int (*lstat)(const char *path, struct kstat *st);
    int (*rename)(const char *oldpath, const char *newpath);
    int (*chmod)(const char *path, u32 mode);
    int (*symlink)(const char *target, const char *linkpath);
    long (*readlink)(const char *path, char *buf, usize n);
    int (*ftruncate)(int fd, u64 size);
    int (*fsync)(int fd);
    u64 (*time)(void);     /* Unix epoch seconds */
    int (*isatty)(int fd); /* 1 = terminal, 0 = otherwise */
};
#endif
