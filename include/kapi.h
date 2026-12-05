/* Kernel API table handed to every ELF program as its 3rd argument (_start(argc, argv, api)).
 * Programs are position-independent ELF64 (ET_DYN). Calls run the kernel with interrupts
 * masked (a tiny critical section); program code itself is preemptible.                  */
#ifndef KAPI_H
#define KAPI_H
#include <stdint.h>
#include <stddef.h>

#define KAPI_VERSION 5
#define K_NFD 16
#define WNOHANG 1

#define E_NOENT    (-2)
#define E_SRCH     (-3)
#define E_IO       (-5)
#define E_NOEXEC   (-8)
#define E_BADF     (-9)
#define E_CHILD    (-10)
#define E_BUSY     (-16)
#define E_NOMEM    (-12)
#define E_EXIST    (-17)
#define E_NOTDIR   (-20)
#define E_ISDIR    (-21)
#define E_INVAL    (-22)
#define E_NFILE    (-23)
#define E_NOSPC    (-28)
#define E_ROFS     (-30)
#define E_SPIPE    (-29)
#define E_PIPE     (-32)
#define E_NOTEMPTY (-39)

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_APPEND 0x400
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define KT_FILE  1
#define KT_DIR   2

#define KEY_UP 0x100
#define KEY_DOWN 0x101
#define KEY_LEFT 0x102
#define KEY_RIGHT 0x103
#define KEY_HOME 0x104
#define KEY_END 0x105
#define KEY_DEL 0x106
#define KEY_PGUP 0x107
#define KEY_PGDN 0x108
#define KEY_INS 0x109
#define KEY_F1 0x110              /* F1..F10 = 0x110..0x119 */

struct kdirent { char name[40]; uint32_t size; uint8_t type; };
struct kstat   { uint32_t size; uint8_t type; };

struct kapi {
    uint32_t version;
    /* stdio (fd 1) */
    void   (*putc)(int c);
    void   (*puts)(const char *s);
    int    (*printf)(const char *fmt, ...);
    /* file descriptors */
    long   (*read)(int fd, void *buf, size_t n);
    long   (*write)(int fd, const void *buf, size_t n);
    int    (*open)(const char *path, int flags);          /* relative to cwd; <0 = -errno */
    int    (*close)(int fd);
    int    (*dup2)(int oldfd, int newfd);
    int    (*pipe)(int fds[2]);
    /* filesystem */
    int    (*readdir)(const char *path, int idx, struct kdirent *d);
    int    (*stat)(const char *path, struct kstat *st);
    int    (*mkdir)(const char *path);
    int    (*unlink)(const char *path);
    int    (*abspath)(const char *p, char *out, size_t n);
    const char *(*getenv)(const char *name);
    /* memory */
    void  *(*malloc)(size_t n);
    void   (*free)(void *p);
    void  *(*realloc)(void *p, size_t n);
    /* terminal */
    int    (*getkey)(void);                               /* blocking raw key */
    int    (*pollkey)(void);                              /* -1 if none */
    void   (*tty_size)(int *w, int *h);
    /* time */
    uint64_t (*ms)(void);                                 /* since boot */
    uint64_t (*clock_ticks)(void);
    uint64_t (*clock_khz)(void);
    void   (*sleep_ms)(unsigned ms);
    void   (*yield)(void);
    /* processes */
    int    (*getpid)(void);
    int    (*gettid)(void);
    int    (*spawn)(const char *path, char **argv, int fd0, int fd1, int fd2); /* -1 = inherit */
    int    (*wait)(int pid, int *status);
    int    (*kill)(int pid);
    void   (*exit)(int code);
    /* threads + sync */
    int    (*thread_create)(void (*fn)(void *), void *arg);
    int    (*thread_join)(int tid);
    void   (*thread_exit)(void);
    void   (*sem_wait)(volatile int *s);
    void   (*sem_post)(volatile int *s);
    const char *(*strerror)(int e);
    int    (*chdir)(const char *path);
    void   (*set_foreground)(int pid);
    /* process model: fork returns child pid in parent, 0 in child; exec replaces this image */
    int    (*fork)(void);
    int    (*exec)(const char *path, char **argv);
    int    (*waitpid)(int pid, int *status, int options); /* pid=-1: any; 0: current group; <-1: group; WNOHANG */
    int    (*getppid)(void);
    int    (*getpgrp)(void);
    int    (*setpgid)(int pid, int pgid);
    int    (*isatty)(int fd);
    int    (*getcwd)(char *buf, size_t n);
    int    (*dup)(int fd);
    long   (*lseek)(int fd, long off, int whence);
};
#endif
