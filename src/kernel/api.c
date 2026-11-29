#include "kernel.h"
static int a_open(const char *p, int fl){
    char a[128]; if (vfs_abspath(shell_cwd, p, a, sizeof a)) return E_INVAL;
    return vfs_open(a, fl);
}
static int a_readdir(const char *p, int i, struct kdirent *d){
    char a[128]; if (vfs_abspath(shell_cwd, p, a, sizeof a)) return E_INVAL;
    return vfs_readdir(a, i, d);
}
static int a_abspath(const char *p, char *o, size_t n){ return vfs_abspath(shell_cwd, p, o, n); }
static u64 a_ticks(void){ return rdtsc(); }
const struct kapi kapi_table = {
    KAPI_VERSION, kputc, kputs, kprintf, kmalloc, kfree,
    a_open, vfs_read, vfs_write, vfs_close, a_readdir, a_abspath,
    kb_getkey, a_ticks, env_get
};
