#include "kernel.h"
void kmain(void){
    con_init();
    arch_init();
    heap_init((void *)HEAP_BASE, HEAP_SIZE);
    con_setcolor(C_LCYAN, C_BLACK);
    kputs("Pebble x86_64 -- single core, VGA text, ATA PIO, SlabFS\n");
    con_setcolor(C_LGRAY, C_BLACK);
    if (ata_init()) { con_setcolor(C_LRED, C_BLACK); kputs("ata: no primary-master disk found\n"); for (;;) __asm__ volatile("hlt"); }
    kprintf("ata0: %s, %u sectors\n", ata_model, ata_sectors);
    int r = vfs_init();
    if (r) { con_setcolor(C_LRED, C_BLACK); kprintf("vfs: SlabFS mount failed (%s)\n", kstrerror(r)); for (;;) __asm__ volatile("hlt"); }
    kputs("vfs: / (slabfs, ro)  /tmp (ramfs)\n\n");
    shell_run();
}
