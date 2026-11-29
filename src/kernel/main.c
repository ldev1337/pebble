#include "kernel.h"
static void spawn_shell(int t){
    char tn[2] = { (char)('0' + t), 0 }; char *av[3] = { "sh", tn, 0 };
    struct fobj *tty = fo_new(F_TTY); tty->term = t;
    struct spawn sp; memset(&sp, 0, sizeof sp);
    extern int shell_kmain(int, char **);
    sp.kfn = shell_kmain; sp.name = "sh"; sp.argc = 2; sp.argv = av;
    sp.io[0] = sp.io[1] = sp.io[2] = tty;
    int pid = proc_spawn(&sp); fo_put(tty);
    if (pid < 0) klog("cannot start shell %d: %s\n", t, kstrerror(pid));
}
void kmain(void){
    arch_init();
    heap_init((void *)HEAP_BASE, HEAP_SIZE);
    sched_init();
    tsc_calibrate();
    term_init();
    io_init();
    klog("Pebble 0.2 x86_64  tsc %lu MHz\n", (unsigned long)(tsc_khz / 1000));
    if (ata_init()) { klog("ata: no primary-master disk found\n"); panic("no disk", 0); }
    klog("ata0: %s, %u sectors\n", ata_model, ata_sectors);
    int r = vfs_init();
    if (r) { klog("vfs: SlabFS mount failed (%s)\n", kstrerror(r)); panic("mount failed", 0); }
    klog("vfs: / slabfs(rw)  /tmp ramfs  /proc procfs\n");
    input_hw_init();
    for (int t = 0; t < 3; t++) spawn_shell(t);
    term_layout(1);
    sti();
    for (;;) __asm__ volatile("hlt");                    /* idle task: runs whenever nothing else can */
}
