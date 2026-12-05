#include "kernel.h"
static void spawn_shell(i32 t){
    char tn[2] = { (char)('0' + t), 0 }; char *av[3] = { "sh", tn, 0 };
    struct fobj *tty = fo_new(F_TTY); tty->u.term = t;
    struct spawn sp; memset(&sp, 0, sizeof sp);
    sp.path = "/os/prog/sh"; sp.name = "sh"; sp.argc = 2; sp.argv = av;
    sp.io[0] = sp.io[1] = sp.io[2] = tty;
    i32 pid = proc_spawn(&sp); fo_put(tty);
    if (pid < 0) klog("cannot start shell %d: %s\n", t, kstrerror(pid));
}
void kmain(void){
    arch_init();
    arch_heap_init();
    sched_init();
    term_init();
    io_init();
    klog("Pebble 0.2\n");
    if (block_init()) { klog("storage: no device found\n"); panic("no disk"); }
    klog("storage: %s, %u sectors\n", block_devs[0].model, block_sectors);
    i32 r = vfs_init();
    if (r) { klog("vfs: SlabFS mount failed (%s)\n", kstrerror(r)); panic("mount failed"); }
    klog("vfs: / slabfs(rw)  /tmp ramfs  /proc procfs\n");
    input_init();
    for (i32 t = 0; t < 3; t++) spawn_shell(t);
    term_layout(1);
    interrupts_enable();
    for (;;) arch_idle();                                 /* idle task: runs whenever nothing else can */
}
