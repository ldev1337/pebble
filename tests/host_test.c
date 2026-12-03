/* Host harness: the REAL scheduler (asm context switch), pipes, spawn/wait, PIE ELF loader, SlabFS (with writes),
 * VFS, procfs, terminal emulator, parser and shell run in a normal process. Mocked: ATA (a file), UART (stdout),
 * PIT/IRQs (no preemption: switches happen when tasks block/exit), heap arena = mmap(RWX).                     */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sys/mman.h>
#undef memcpy
#include "../src/kernel/kernel.h"
#include "../src/kernel/lib.c"
#include "../src/arch/x86_64/lib/mem.c"
#include "../src/arch/x86_64/lib/str.c"
#include "../src/kernel/heap.c"
#include "../src/kernel/term.c"
#include "../src/kernel/sched.c"
#include "../src/kernel/io.c"
#include "../src/kernel/vfs.c"
#include "../src/kernel/slabfs.c"
#include "../src/kernel/ramfs.c"
#include "../src/kernel/procfs.c"
#include "../src/arch/x86_64/elf.c"
#include "../src/kernel/api.c"

u64 irq_count, tick_count;
u64 irq_save(void){ return 0; }
void irq_restore(u64 flags){ (void)flags; }
void interrupts_enable(void){}
void interrupts_disable(void){}
void irq_window(void){}
u64 clock_counter(void){ return __builtin_ia32_rdtsc(); }
void arch_cpu_identify(char vendor[13], char brand[49]){ strlcpy(vendor, "host", 13); strlcpy(brand, "host test", 49); }
u16 hostvga[80 * 25];
void console_init(void){}
void console_cell(int index, u16 value){ hostvga[index] = value; }
void console_cursor(int position){ (void)position; }
char block_model[41] = "FILE"; u32 block_sectors;
static FILE *img;
int block_init(void){ return 0; }
int block_read(u32 lba, u32 n, void *b){ fseek(img, (long)lba * 512, SEEK_SET); return fread(b, 512, n, img) == n ? 0 : -1; }
int block_write(u32 lba, u32 n, const void *b){ fseek(img, (long)lba * 512, SEEK_SET); int r = fwrite(b, 512, n, img) == n ? 0 : -1; fflush(img); return r; }
void arch_halt(void){}
void arch_reboot(void){}
void panic(const char *m){ fprintf(stderr, "PANIC: %s\n", m); exit(99); }
static int muted;
void console_write(const char *b, size_t n){          /* strip ANSI CSI for readable logs */
    static int esc; if (muted) return;
    for (size_t i = 0; i < n; i++) {
        char c = b[i];
        if (esc == 0 && c == 27) { esc = 1; continue; }
        if (esc == 1) { esc = (c == '[') ? 2 : 0; continue; }
        if (esc == 2) { if ((c >= '@' && c <= '~')) esc = 0; continue; }
        putchar(c);
    }
}
static volatile int done;
extern u16 hostvga[80 * 25];
static int test_mem_primitives(void){
    unsigned char src[] = {0x00, 0x7f, 0x80, 0xff};
    unsigned char dst[sizeof src];
    if (memcpy(dst, src, sizeof src) != dst || memcmp(dst, src, sizeof src)) return 0;
    memset(dst, 0x5a, sizeof dst);
    for (size_t i = 0; i < sizeof dst; i++) if (dst[i] != 0x5a) return 0;
    if (memcmp(src + 2, src + 1, 1) <= 0) return 0;
    unsigned char overlap[] = "abcdefg";
    memmove(overlap + 1, overlap, 7);
    if (memcmp(overlap, "aabcdefg", 8)) return 0;
    memmove(overlap, overlap + 1, 7);
    if (memcmp(overlap, "abcdefg", 7)) return 0;
    return 1;
}
static void feed_or_screen(const char *c){
    if (!strncmp(c, "screen", 6)) {
        int colors = c[6] == 'c';
        printf("+--------------------------------------------------------------------------------+\n");
        for (int r = 0; r < 25; r++) { char b[81]; int n = 80; for (int i = 0; i < 80; i++) { char ch = hostvga[r * 80 + i] & 0xFF; int bg = (hostvga[r * 80 + i] >> 12) & 15; b[i] = (colors && (ch == ' ' || !ch) && bg && bg != 7) ? '#' : (ch ? ch : ' '); } while (n && b[n - 1] == ' ') n--; b[n] = 0; printf("|%s\n", b); }
        printf("+--------------------------------------------------------------------------------+\n"); return;
    }
    if (!strncmp(c, "keys ", 5)) {
        c += 5;
        while (*c) {
            if (*c == '<') { const char *e = strchr(c, '>'); if (!e) break; int len = (int)(e - c) - 1; const char *n = c + 1; int k = 0;
                if (!strncmp(n, "UP", len)) k = KEY_UP; else if (!strncmp(n, "DOWN", len)) k = KEY_DOWN; else if (!strncmp(n, "LEFT", len)) k = KEY_LEFT;
                else if (!strncmp(n, "RIGHT", len)) k = KEY_RIGHT; else if (!strncmp(n, "HOME", len)) k = KEY_HOME; else if (!strncmp(n, "END", len)) k = KEY_END;
                else if (!strncmp(n, "DEL", len)) k = KEY_DEL; else if (!strncmp(n, "BS", len)) k = '\b'; else if (!strncmp(n, "ENTER", len)) k = '\n'; else if (!strncmp(n, "SP", len)) k = ' ';
                if (k) term_push(0, k); c = e + 1; }
            else if (*c == '^' && c[1]) { term_push(0, c[1] & 0x1F); c += 2; }
            else term_push(0, *c++);
        }
        u64 until = clock_counter() + 20 * clock_khz;
        while (clock_counter() < until) schedule();
        return;
    }
    if (!strncmp(c, "mute", 4)) { muted = 1; return; }
    if (!strncmp(c, "unmute", 6)) { muted = 0; return; }
    if (!strncmp(c, "layout ", 7)) term_layout(c[7] - '0');
}
static int driver(int argc, char **argv){
    (void)argc; (void)argv;
    char *av[] = { "sh", "0", 0 };
    struct spawn sp = { .path = "/os/prog/sh", .name = "sh", .argc = 2, .argv = av };
    int shell = proc_spawn(&sp);
    if (shell < 0) { printf("spawn shell: %d\n", shell); return 1; }
    char line[512];
    while (fgets(line, sizeof line, stdin)) {
        size_t n = strlen(line); if (n && line[n - 1] == '\n') line[--n] = 0;
        if (!n) continue;
        if (line[0] == '@') { feed_or_screen(line + 1); continue; }
        printf("$ %s\n", line); fflush(stdout);
        for (size_t i = 0; i < n; i++) {
            term_push(0, (unsigned char)line[i]);
            if ((i & 31) == 31) schedule();
        }
        term_push(0, '\n');
        u64 until = clock_counter() + 150 * clock_khz;
        while (clock_counter() < until) schedule();
        fflush(stdout);
    }
    u64 until = clock_counter() + 500 * clock_khz;
    while (clock_counter() < until) schedule();
    done = 1; return 0;
}
int main(int argc, char **argv){
    (void)argc;
    if (!test_mem_primitives()) { fprintf(stderr, "memory primitive test failed\n"); return 1; }
    img = fopen(argv[1], "r+b"); if (!img) { perror("img"); return 1; }
    size_t hs = HEAP_SIZE;
    void *arena = mmap(0, hs, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (arena == MAP_FAILED) { perror("mmap"); return 1; }
    heap_init(arena, hs);
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); u64 t0 = clock_counter(); nanosleep(&(struct timespec){0, 50000000}, 0);
    clock_gettime(CLOCK_MONOTONIC, &b); u64 t1 = clock_counter();
    sched_init(); clock_khz = (t1 - t0) / (((b.tv_sec - a.tv_sec) * 1000000000L + (b.tv_nsec - a.tv_nsec)) / 1000000L);
    term_init(); io_init();
    int r = vfs_init(); if (r) { printf("vfs_init failed %d\n", r); return 1; }
    struct spawn sp; memset(&sp, 0, sizeof sp); char *av[] = { "driver", 0 };
    sp.kfn = driver; sp.name = "driver"; sp.argc = 1; sp.argv = av;
    int pid = proc_spawn(&sp); if (pid < 0) { printf("spawn driver: %d\n", pid); return 1; }
    while (!done) schedule();                         /* boot task == idle */
    return 0;
}
