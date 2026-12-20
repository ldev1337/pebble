#include "kernel.h"
void kbench(void *arg);
static void spawn_shell(int t) {
    char tn[2] = {(char)('0' + t), 0};
    char *av[3] = {"sh", tn, 0};
    struct fobj *tty = fo_new(F_TTY);
    tty->term = t;
    struct spawn sp;
    memset(&sp, 0, sizeof sp);
    sp.path = "/os/prog/sh";
    sp.name = "sh";
    sp.argc = 2;
    sp.argv = av;
    sp.io[0] = sp.io[1] = sp.io[2] = tty;
    int pid = proc_spawn(&sp);
    fo_put(tty);
    if (pid < 0) klog("cannot start shell %d: %s\n", t, kstrerror(pid));
}
void kmain(void) {
    arch_init();
    arch_heap_init();
    sched_init();
    term_init();
    io_init();
    klog("Pebble 0.2\n");
    if (block_init()) {
        klog("storage: no device found\n");
        panic("no disk");
    }
    for (int i = 0; i < block_ndevs; i++)
        klog("storage: disk%d: %s, %u sectors\n", i, block_devs[i].model, (u32)block_devs[i].sectors);
    int r = vfs_init();
    if (r) {
        klog("vfs: SlabFS mount failed (%s)\n", kstrerror(r));
        panic("mount failed");
    }
    klog("vfs: / slabfs(rw) /tmp ramfs /proc procfs(ro) /dev devfs\n");
    input_init();
    interrupts_disable();
    /* thread_create(kbench, 0); */
    schedule();
    spawn_shell(0);
    interrupts_enable();
    for (;;) arch_idle();
}