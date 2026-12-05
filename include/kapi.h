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

struct kdirent { char name[40]; u32 size; u8 type; };
struct kstat   { u32 size; u8 type; };

struct kapi {
    u32 version;
    /* stdio (fd 1) */
    void   (*putc)(i32 c);
    void   (*puts)(const char *s);
    i32    (*printf)(const char *fmt, ...);
    /* file descriptors */
    i64   (*read)(i32 fd, void *buf, usize n);
    i64   (*write)(i32 fd, const void *buf, usize n);
    i32    (*open)(const char *path, i32 flags);          /* relative to cwd; <0 = -errno */
    i32    (*close)(i32 fd);
    i32    (*dup2)(i32 oldfd, i32 newfd);
    i32    (*pipe)(i32 fds[2]);
    /* filesystem */
    i32    (*readdir)(const char *path, i32 idx, struct kdirent *d);
    i32    (*stat)(const char *path, struct kstat *st);
    i32    (*mkdir)(const char *path);
    i32    (*unlink)(const char *path);
    i32    (*abspath)(const char *p, char *out, usize n);
    const char *(*getenv)(const char *name);
    /* memory */
    void  *(*malloc)(usize n);
    void   (*free)(void *p);
    void  *(*realloc)(void *p, usize n);
    /* terminal */
    i32    (*getkey)(void);                               /* blocking raw key */
    i32    (*pollkey)(void);                              /* -1 if none */
    void   (*tty_size)(i32 *w, i32 *h);
    /* time */
    u64 (*ms)(void);                                 /* since boot */
    u64 (*clock_ticks)(void);
    u64 (*clock_khz)(void);
    void   (*sleep_ms)(u32 ms);
    void   (*yield)(void);
    /* processes */
    i32    (*getpid)(void);
    i32    (*gettid)(void);
    i32    (*spawn)(const char *path, char **argv, i32 fd0, i32 fd1, i32 fd2); /* -1 = inherit */
    i32    (*wait)(i32 pid, i32 *status);
    i32    (*kill)(i32 pid);
    void   (*exit)(i32 code);
    /* threads + sync */
    i32    (*thread_create)(void (*fn)(void *), void *arg);
    i32    (*thread_join)(i32 tid);
    void   (*thread_exit)(void);
    void   (*sem_wait)(volatile i32 *s);
    void   (*sem_post)(volatile i32 *s);
    const char *(*strerror)(i32 e);
    i32    (*chdir)(const char *path);
    void   (*set_foreground)(i32 pid);
    /* process model: fork returns child pid in parent, 0 in child; exec replaces this image */
    i32    (*fork)(void);
    i32    (*exec)(const char *path, char **argv);
    i32    (*waitpid)(i32 pid, i32 *status, i32 options); /* pid=-1: any; 0: current group; <-1: group; WNOHANG */
    i32    (*getppid)(void);
    i32    (*getpgrp)(void);
    i32    (*setpgid)(i32 pid, i32 pgid);
    i32    (*isatty)(i32 fd);
    i32    (*getcwd)(char *buf, usize n);
    i32    (*dup)(i32 fd);
    i64   (*lseek)(i32 fd, i64 off, i32 whence);
};
#endif
