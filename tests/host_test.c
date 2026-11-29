/* Host-side harness: runs the REAL shell/parser/VFS/SlabFS/ramfs/heap/ELF-loader code
 * against build/pebble.img. ATA is mocked by a file, the console by stdout, and the
 * 16 MiB program window by mmap(MAP_FIXED). Reads command lines from stdin.        */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#undef memcpy
#include "../src/kernel/kernel.h"
#include "../src/kernel/lib.c"
#include "../src/kernel/heap.c"
#include "../src/kernel/parser.c"
#include "../src/kernel/vfs.c"
#include "../src/kernel/slabfs.c"
#include "../src/kernel/ramfs.c"
#include "../src/kernel/elf.c"
#include "../src/kernel/api.c"

volatile int in_program; long prog_env[8];
char ata_model[41] = "FILE"; u32 ata_sectors;
static FILE *img; static char *cap; static size_t capn, capc; static int capturing;
int ata_init(void){ return 0; }
int ata_read(u32 lba, u32 n, void *b){ fseek(img, (long)lba * 512, SEEK_SET); return fread(b, 512, n, img) == n ? 0 : -1; }
int ata_write(u32 l, u32 n, const void *b){ (void)l; (void)n; (void)b; return -1; }
unsigned con_scrolls; int con_has_serial;
void con_init(void){} void con_clear(void){} void con_setcolor(int f, int b){ (void)f; (void)b; }
void con_sync(void){} int con_getpos(void){ return 0; } void con_setpos(int p){ (void)p; } void con_serial_mute(int m){ (void)m; }
void kputc(int c){ if (capturing) { if (capn + 1 >= capc) { capc = capc ? capc * 2 : 64; cap = realloc(cap, capc); } cap[capn++] = c; } else putchar(c); }
void kputs(const char *s){ while (*s) kputc(*s++); }
void con_capture_begin(void){ capn = 0; capturing = 1; }
char *con_capture_end(size_t *n){ capturing = 0; *n = capn; char *r = kmalloc(capn + 1); memcpy(r, cap, capn); return r; }
int kb_getkey(void){ return -1; }

#define main shell_main_unused
#include "../src/kernel/shell.c"
#undef main

int main(int argc, char **argv){
    (void)argc;
    img = fopen(argv[1], "rb"); if (!img) { perror("img"); return 1; }
    void *w = mmap((void *)PROG_BASE, PROG_LIMIT - PROG_BASE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_FIXED | MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (w == MAP_FAILED) { perror("mmap 16MiB window"); return 1; }
    heap_init(malloc(8 << 20), 8 << 20);
    int r = vfs_init(); if (r) { printf("vfs_init failed %d\n", r); return 1; }
    env_set("PATH", "/os/prog"); env_set("HOME", "/home"); env_set("USER", "root");
    char line[256];
    while (fgets(line, sizeof line, stdin)) {
        line[strlen(line) - 1] = 0;
        printf("$ %s\n", line); exec_line(line);
        printf("[status %d]\n", shell_status);
    }
    return 0;
}
