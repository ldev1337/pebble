#ifndef KERNEL_H
#define KERNEL_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <kapi.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

#define E_NOENT  (-2)
#define E_IO     (-5)
#define E_NOEXEC (-8)
#define E_BADF   (-9)
#define E_NOMEM  (-12)
#define E_EXIST  (-17)
#define E_NOTDIR (-20)
#define E_ISDIR  (-21)
#define E_INVAL  (-22)
#define E_NFILE  (-23)
#define E_NOSPC  (-28)
#define E_ROFS   (-30)
const char *kstrerror(int e);

/* memory map */
#define HEAP_BASE   0x400000UL           /* 4 MiB .. 12 MiB */
#define HEAP_SIZE   (8UL << 20)
#define PROG_BASE   0x1000000UL          /* 16 MiB .. 64 MiB: ELF load window */
#define PROG_LIMIT  0x4000000UL

/* port I/O */
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8   inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void outw(u16 p, u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline u16  inw(u16 p){ u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void insw(u16 p, void *b, size_t n){ __asm__ volatile("rep insw":"+D"(b),"+c"(n):"d"(p):"memory"); }
static inline void outsw(u16 p, const void *b, size_t n){ __asm__ volatile("rep outsw":"+S"(b),"+c"(n):"d"(p)); }
static inline u64 rdtsc(void){ u32 lo,hi; __asm__ volatile("rdtsc":"=a"(lo),"=d"(hi)); return ((u64)hi<<32)|lo; }

/* lib.c */
void  *memcpy(void *d, const void *s, size_t n);
void  *memmove(void *d, const void *s, size_t n);
void  *memset(void *d, int c, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *strchr(const char *s, int c);
size_t strlcpy(char *d, const char *s, size_t n);
int    kvsnprintf(char *b, size_t n, const char *f, va_list ap);
int    ksnprintf(char *b, size_t n, const char *f, ...);
int    kprintf(const char *f, ...);

/* console.c */
enum { C_BLACK, C_BLUE, C_GREEN, C_CYAN, C_RED, C_MAGENTA, C_BROWN, C_LGRAY,
       C_DGRAY, C_LBLUE, C_LGREEN, C_LCYAN, C_LRED, C_LMAGENTA, C_YELLOW, C_WHITE };
extern unsigned con_scrolls;
extern int con_has_serial;
void con_init(void);
void con_clear(void);
void con_setcolor(int fg, int bg);
void con_sync(void);
int  con_getpos(void);
void con_setpos(int pos);
void con_serial_mute(int m);
void kputc(int c);
void kputs(const char *s);
void con_capture_begin(void);
char *con_capture_end(size_t *n);

/* kbd.c */
#define KEY_UP 0x100
#define KEY_DOWN 0x101
#define KEY_LEFT 0x102
#define KEY_RIGHT 0x103
#define KEY_HOME 0x104
#define KEY_END 0x105
#define KEY_DEL 0x106
int kb_getkey(void);

/* cpu.c */
void arch_init(void);
extern volatile int in_program;
extern long prog_env[8];
int  ksetjmp(long *buf) __attribute__((returns_twice));
void klongjmp(long *buf, int v) __attribute__((noreturn));

/* heap.c */
void  heap_init(void *base, size_t size);
void *kmalloc(size_t n);
void *kcalloc(size_t n, size_t m);
void *krealloc(void *p, size_t n);
void  kfree(void *p);
void  heap_stats(size_t *used, size_t *freeb, size_t *blocks);

/* ata.c */
int  ata_init(void);
int  ata_read(u32 lba, u32 count, void *buf);
int  ata_write(u32 lba, u32 count, const void *buf);
extern char ata_model[41];
extern u32  ata_sectors;

/* vfs.c */
struct mount; struct vnode;
struct fsops {
    int  (*lookup)(struct mount *, const char *rel, struct vnode *out);
    long (*read)(struct vnode *, u32 off, void *buf, size_t n);
    long (*write)(struct vnode *, u32 off, const void *buf, size_t n);
    int  (*readdir)(struct mount *, const char *rel, int idx, struct kdirent *d);
    int  (*create)(struct mount *, const char *rel, struct vnode *out);
    int  (*truncate)(struct vnode *);
    int  (*unlink)(struct mount *, const char *rel);
};
struct mount { const char *path; const struct fsops *ops; };
struct vnode { struct mount *mnt; u32 size; u32 lba; int idx; u8 type; };
int  vfs_init(void);
int  vfs_abspath(const char *cwd, const char *p, char *out, size_t n);
int  vfs_stat(const char *abs, struct vnode *vn);
int  vfs_open(const char *abs, int flags);
long vfs_read(int fd, void *buf, size_t n);
long vfs_write(int fd, const void *buf, size_t n);
long vfs_pread(const struct vnode *vn, u32 off, void *buf, size_t n);
void vfs_close(int fd);
int  vfs_readdir(const char *abs, int idx, struct kdirent *d);
int  vfs_unlink(const char *abs);
extern const struct fsops slab_ops, ram_ops;
int  slabfs_mount(struct mount *m);
void slabfs_info(void);
void ramfs_init(void);

/* elf.c */
int elf_exec(const char *abs, int argc, char **argv, int *status);

/* shell.c / parser.c / api.c */
extern char shell_cwd[128];
extern int  shell_status;
const char *env_get(const char *name);
int  env_set(const char *name, const char *val);
void shell_run(void);
extern const struct kapi kapi_table;
#endif
