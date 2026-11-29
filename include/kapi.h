/* Kernel API table handed to every ELF program as its 3rd argument.
 * Programs run in ring 0 (single address space) -- see README. */
#ifndef KAPI_H
#define KAPI_H
#include <stdint.h>
#include <stddef.h>

#define KAPI_VERSION 1
#define O_RDONLY 0
#define O_WRONLY 1
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_APPEND 0x400
#define KT_FILE  1
#define KT_DIR   2

struct kdirent { char name[40]; uint32_t size; uint8_t type; };

struct kapi {
    uint32_t version;
    void   (*putc)(int c);
    void   (*puts)(const char *s);
    int    (*printf)(const char *fmt, ...);
    void  *(*malloc)(size_t n);
    void   (*free)(void *p);
    int    (*open)(const char *path, int flags);      /* relative to shell cwd */
    long   (*read)(int fd, void *buf, size_t n);
    long   (*write)(int fd, const void *buf, size_t n);
    void   (*close)(int fd);
    int    (*readdir)(const char *path, int idx, struct kdirent *d);
    int    (*abspath)(const char *p, char *out, size_t n);
    int    (*getkey)(void);                           /* blocking */
    uint64_t (*ticks)(void);                          /* rdtsc */
    const char *(*getenv)(const char *name);
};
#endif
