#include "kernel.h"
#include "parser.h"
#include <slab.h>

char shell_cwd[128] = "/";
int  shell_status;

/* ---------------- environment ---------------- */
static struct { char k[16], v[64]; int used; } env[24];
const char *env_get(const char *k){
    if (!strcmp(k, "PWD")) return shell_cwd;
    for (int i = 0; i < 24; i++) if (env[i].used && !strcmp(env[i].k, k)) return env[i].v;
    return 0;
}
int env_set(const char *k, const char *v){
    if (!*k || strlen(k) >= 16) return E_INVAL;
    int free_i = -1;
    for (int i = 0; i < 24; i++) {
        if (env[i].used && !strcmp(env[i].k, k)) { strlcpy(env[i].v, v, 64); return 0; }
        if (!env[i].used && free_i < 0) free_i = i;
    }
    if (free_i < 0) return E_NOSPC;
    env[free_i].used = 1; strlcpy(env[free_i].k, k, 16); strlcpy(env[free_i].v, v, 64); return 0;
}
static void env_unset(const char *k){ for (int i = 0; i < 24; i++) if (env[i].used && !strcmp(env[i].k, k)) env[i].used = 0; }

/* ---------------- helpers ---------------- */
static void err(const char *who, const char *what, int e){ 
    con_setcolor(C_LRED, C_BLACK); kprintf("%s: %s: %s\n", who, what, kstrerror(e)); con_setcolor(C_LGRAY, C_BLACK);
}
static int apath(const char *p, char *out){ return vfs_abspath(shell_cwd, p, out, 128); }

/* ---------------- builtins ---------------- */
typedef int (*bfn)(int, char **);
static int b_help(int, char **);

static int b_echo(int argc, char **argv){
    int i = 1, nl = 1;
    if (argc > 1 && !strcmp(argv[1], "-n")) { nl = 0; i++; }
    for (; i < argc; i++) { kputs(argv[i]); if (i + 1 < argc) kputc(' '); }
    if (nl) kputc('\n');
    return 0;
}
static int b_pwd(int argc, char **argv){ (void)argc; (void)argv; kprintf("%s\n", shell_cwd); return 0; }
static int b_cd(int argc, char **argv){
    char a[128]; const char *t = argc > 1 ? argv[1] : (env_get("HOME") ? env_get("HOME") : "/");
    if (apath(t, a)) return 1;
    struct vnode vn; int r = vfs_stat(a, &vn);
    if (r) { err("cd", t, r); return 1; }
    if (vn.type != KT_DIR) { err("cd", t, E_NOTDIR); return 1; }
    strlcpy(shell_cwd, a, sizeof shell_cwd); return 0;
}
static int b_ls(int argc, char **argv){
    int lflag = 0; const char *path = ".";
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "-l")) lflag = 1; else path = argv[i]; }
    char a[128]; if (apath(path, a)) return 1;
    struct vnode vn; int r = vfs_stat(a, &vn);
    if (r) { err("ls", path, r); return 1; }
    if (vn.type == KT_FILE) { kprintf("%s  %u\n", path, vn.size); return 0; }
    struct kdirent d; int n = 0;
    for (int i = 0; (r = vfs_readdir(a, i, &d)) == 0; i++) {
        if (d.type == KT_DIR) con_setcolor(C_LCYAN, C_BLACK);
        if (lflag) kprintf("%c %8u  %s%s\n", d.type == KT_DIR ? 'd' : '-', d.size, d.name, d.type == KT_DIR ? "/" : "");
        else kprintf("%s%s  ", d.name, d.type == KT_DIR ? "/" : "");
        con_setcolor(C_LGRAY, C_BLACK); n++;
    }
    if (!lflag && n) kputc('\n');
    if (r != E_NOENT) { err("ls", path, r); return 1; }
    return 0;
}
static int b_cat(int argc, char **argv){
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        char a[128]; if (apath(argv[i], a)) { rc = 1; continue; }
        int fd = vfs_open(a, O_RDONLY);
        if (fd < 0) { err("cat", argv[i], fd); rc = 1; continue; }
        char buf[512]; long n;
        while ((n = vfs_read(fd, buf, sizeof buf)) > 0) for (long k = 0; k < n; k++) kputc(buf[k]);
        if (n < 0) { err("cat", argv[i], (int)n); rc = 1; }
        vfs_close(fd);
    }
    return rc;
}
static int b_rm(int argc, char **argv){
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        char a[128]; if (apath(argv[i], a)) { rc = 1; continue; }
        int r = vfs_unlink(a); if (r) { err("rm", argv[i], r); rc = 1; }
    }
    return rc;
}
static int b_set(int argc, char **argv){
    if (argc == 1) {
        for (int i = 0; i < 24; i++) if (env[i].used) kprintf("%s=%s\n", env[i].k, env[i].v);
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (!eq) { kprintf("set: expected NAME=value, got '%s'\n", argv[i]); return 1; }
        *eq = 0; int r = env_set(argv[i], eq + 1); if (r) { err("set", argv[i], r); return 1; }
    }
    return 0;
}
static int b_unset(int argc, char **argv){ for (int i = 1; i < argc; i++) env_unset(argv[i]); return 0; }
static int b_clear(int a, char **v){ (void)a; (void)v; con_clear(); return 0; }
static int b_mem(int a, char **v){
    (void)a; (void)v; size_t u, f, b; heap_stats(&u, &f, &b);
    kprintf("heap  %lu KiB used, %lu KiB free, %lu blocks  (%lx..%lx)\n",
            (unsigned long)u >> 10, (unsigned long)f >> 10, (unsigned long)b, HEAP_BASE, HEAP_BASE + HEAP_SIZE);
    kprintf("progs load window %lx..%lx\n", PROG_BASE, PROG_LIMIT);
    return 0;
}
static int b_disk(int a, char **v){
    (void)a; (void)v;
    kprintf("ata0: %s  %u sectors (%u MiB)\n", ata_model, ata_sectors, ata_sectors >> 11);
    slabfs_info(); return 0;
}
static int b_ver(int a, char **v){ (void)a; (void)v; kputs("Pebble 0.1  x86_64 long mode, single core\n"); return 0; }
static int b_reboot(int a, char **v){ (void)a; (void)v; outb(0x64, 0xFE); for (;;) __asm__ volatile("hlt"); return 0; }
static int b_halt(int a, char **v){ (void)a; (void)v; kputs("halted.\n"); for (;;) __asm__ volatile("cli; hlt"); return 0; }
static int b_hist(int, char **);
static int b_true(int a, char **v){ (void)a; (void)v; return 0; }
static int b_false(int a, char **v){ (void)a; (void)v; return 1; }

static const struct { const char *n, *h; bfn f; } builtins[] = {
    {"help","list builtins / syntax",b_help}, {"ls","ls [-l] [path]",b_ls}, {"cat","cat file...",b_cat},
    {"cd","cd [dir]",b_cd}, {"pwd","print working dir",b_pwd}, {"echo","echo [-n] args",b_echo},
    {"rm","rm file (only in /tmp)",b_rm}, {"set","set [NAME=value...]",b_set}, {"unset","unset NAME",b_unset},
    {"clear","clear screen",b_clear}, {"mem","heap statistics",b_mem}, {"disk","disk + SlabFS info",b_disk},
    {"history","command history",b_hist}, {"ver","version",b_ver}, {"true","exit 0",b_true}, {"false","exit 1",b_false},
    {"reboot","reset the machine",b_reboot}, {"halt","stop the CPU",b_halt},
};
#define NB ((int)(sizeof builtins / sizeof builtins[0]))

static int b_help(int a, char **v){
    (void)a; (void)v;
    con_setcolor(C_YELLOW, C_BLACK); kputs("builtins:\n"); con_setcolor(C_LGRAY, C_BLACK);
    for (int i = 0; i < NB; i++) kprintf("  %-8s %s\n", builtins[i].n, builtins[i].h);
    con_setcolor(C_YELLOW, C_BLACK); kputs("programs:"); con_setcolor(C_LGRAY, C_BLACK);
    kputs(" ELF64 files in /os/prog (type the name), or run any path: /os/prog/hello\n");
    con_setcolor(C_YELLOW, C_BLACK); kputs("syntax:\n"); con_setcolor(C_LGRAY, C_BLACK);
    kputs("  a ; b   a && b   a || b     'single' \"double $VAR ${VAR} $?\"  \\escape  # comment\n"
          "  cmd > file   cmd >> file    (file must be under /tmp)    ~ = $HOME\n"
          "  keys: Up/Down history, Tab completes commands, Ctrl-A/E/U/L/C\n");
    return 0;
}

/* ---------------- history + line editor ---------------- */
#define HN 16
#define LMAX 200
static char hist[HN][LMAX]; static int hist_n;
static void hist_add(const char *l){
    if (!*l || (hist_n && !strcmp(hist[(hist_n - 1) % HN], l))) return;
    strlcpy(hist[hist_n % HN], l, LMAX); hist_n++;
}
static int b_hist(int a, char **v){
    (void)a; (void)v;
    for (int i = hist_n > HN ? hist_n - HN : 0; i < hist_n; i++) kprintf("%3d  %s\n", i + 1, hist[i % HN]);
    return 0;
}

static void prompt(void){
    con_setcolor(shell_status ? C_LRED : C_LGREEN, C_BLACK); kputs("pebble");
    con_setcolor(C_LGRAY, C_BLACK); kputc(':');
    con_setcolor(C_LCYAN, C_BLACK); kputs(shell_cwd);
    con_setcolor(C_YELLOW, C_BLACK); kputs(" $ ");
    con_setcolor(C_LGRAY, C_BLACK);
}

static int start;                                   /* VGA cell where the edit buffer begins */
static void put_tracked(int c){
    unsigned s0 = con_scrolls; kputc(c); start -= (int)(con_scrolls - s0) * 80;
}
static void redraw(const char *buf, int len, int cur, int erase){
    unsigned s0 = con_scrolls;
    con_serial_mute(1); con_setpos(start < 0 ? 0 : start);
    kputs(buf); for (int i = 0; i < erase + 1; i++) kputc(' ');
    start -= (int)(con_scrolls - s0) * 80; if (start < 0) start = 0;
    con_serial_mute(0); con_setpos(start + cur); (void)len;
}

/* tab completion over builtins + /os/prog */
static int complete(char *buf, int *len, int *cur, int max){
    if (*cur != *len) return 0;
    for (int i = 0; i < *len; i++) if (buf[i] == ' ') return 0;
    char cand[64][24]; int n = 0;
    for (int i = 0; i < NB && n < 64; i++) if (!strncmp(builtins[i].n, buf, *len)) strlcpy(cand[n++], builtins[i].n, 24);
    struct kdirent d;
    for (int i = 0; vfs_readdir("/os/prog", i, &d) == 0 && n < 64; i++)
        if (d.type == KT_FILE && !strncmp(d.name, buf, *len)) strlcpy(cand[n++], d.name, 24);
    if (!n) return 0;
    int common = (int)strlen(cand[0]);
    for (int i = 1; i < n; i++) { int k = 0; while (k < common && cand[i][k] == cand[0][k]) k++; common = k; }
    if (n == 1) { if (common + 2 > max) return 0; memcpy(buf, cand[0], common); buf[common++] = ' '; }
    else if (common > *len) memcpy(buf, cand[0], common);
    else {
        kputc('\n'); for (int i = 0; i < n; i++) kprintf("%s  ", cand[i]); kputc('\n');
        prompt(); start = con_getpos(); *len = *cur = *len; return 2;
    }
    buf[common] = 0; *len = *cur = common; return 1;
}

static int readline(char *buf, int max){
    int len = 0, cur = 0, hi = hist_n; buf[0] = 0; start = con_getpos();
    for (;;) {
        int k = kb_getkey();
        if (k == '\n') { kputc('\n'); return len; }
        if (k == 3) { kputs("^C\n"); buf[0] = 0; return 0; }
        else if (k == 12) { con_clear(); prompt(); start = con_getpos(); redraw(buf, len, cur, 0); }
        else if (k == '\b') {
            if (cur > 0) {
                memmove(buf + cur - 1, buf + cur, len - cur + 1); cur--; len--;
                if (cur == len) { unsigned s0 = con_scrolls; kputs("\b \b"); (void)s0; }
                else redraw(buf, len, cur, 0);
            }
        }
        else if (k == KEY_DEL) { if (cur < len) { memmove(buf + cur, buf + cur + 1, len - cur); len--; redraw(buf, len, cur, 0); } }
        else if (k == KEY_LEFT)  { if (cur > 0) { cur--; con_setpos(start + cur); } }
        else if (k == KEY_RIGHT) { if (cur < len) { cur++; con_setpos(start + cur); } }
        else if (k == KEY_HOME || k == 1) { cur = 0; con_setpos(start); }
        else if (k == KEY_END || k == 5)  { cur = len; con_setpos(start + cur); }
        else if (k == 21) { int old = len; len = cur = 0; buf[0] = 0; redraw(buf, len, cur, old); }
        else if (k == KEY_UP || k == KEY_DOWN) {
            int old = len, lo = hist_n > HN ? hist_n - HN : 0;
            if (k == KEY_UP && hi > lo) hi--; else if (k == KEY_DOWN && hi < hist_n) hi++; else continue;
            if (hi == hist_n) buf[0] = 0; else strlcpy(buf, hist[hi % HN], max);
            len = cur = (int)strlen(buf); redraw(buf, len, cur, old > len ? old - len : 0);
        }
        else if (k == '\t') {
            int old = len; int r = complete(buf, &len, &cur, max);
            if (r == 1) redraw(buf, len, cur, old > len ? old - len : 0);
            else if (r == 2) redraw(buf, len, cur, 0);
        }
        else if (k >= 32 && k < 127 && len < max - 1) {
            memmove(buf + cur + 1, buf + cur, len - cur + 1); buf[cur++] = (char)k; len++;
            if (cur == len) put_tracked(k); else redraw(buf, len, cur, 0);
        }
    }
}

/* ---------------- execution ---------------- */
static int run_program(struct cmd *c){
    char path[128]; int st = 0;
    const char *name = c->argv[0];
    if (strchr(name, '/')) {
        if (apath(name, path)) return 126;
        int r = elf_exec(path, c->argc, c->argv, &st);
        if (r == E_NOENT) { kprintf("sh: %s: no such file\n", name); return 127; }
        if (r) { kprintf("sh: %s: %s\n", name, kstrerror(r)); return 126; }
        return st;
    }
    const char *pp = env_get("PATH"); if (!pp) pp = "/os/prog";
    while (*pp) {
        char dir[64]; int l = 0;
        while (*pp && *pp != ':' && l < 63) dir[l++] = *pp++;
        dir[l] = 0; if (*pp == ':') pp++;
        ksnprintf(path, sizeof path, "%s/%s", dir, name);
        int r = elf_exec(path, c->argc, c->argv, &st);
        if (r == E_NOENT) continue;
        if (r) { kprintf("sh: %s: %s\n", name, kstrerror(r)); return 126; }
        return st;
    }
    con_setcolor(C_LRED, C_BLACK); kprintf("sh: %s: command not found\n", name); con_setcolor(C_LGRAY, C_BLACK);
    return 127;
}
static int run_cmd(struct cmd *c){
    if (c->argc == 0) return 0;
    if (c->redir) con_capture_begin();
    int rc = -1;
    for (int i = 0; i < NB; i++) if (!strcmp(builtins[i].n, c->argv[0])) { rc = builtins[i].f(c->argc, c->argv); break; }
    if (rc < 0) rc = run_program(c);
    if (c->redir) {
        size_t n; char *out = con_capture_end(&n);
        char a[128]; int fd = apath(c->redir, a) ? E_INVAL : vfs_open(a, O_WRONLY | O_CREAT | (c->append ? O_APPEND : O_TRUNC));
        if (fd < 0) { err("sh", c->redir, fd); rc = 1; }
        else { long w = n ? vfs_write(fd, out, n) : 0; if (w < 0) { err("sh", c->redir, (int)w); rc = 1; } vfs_close(fd); }
        kfree(out);
    }
    return rc;
}
static int exec_line(const char *line){
    struct seg segs[MAX_SEGS]; const char *e = 0;
    int n = parse_split(line, segs, MAX_SEGS, &e);
    if (n < 0) { kprintf("sh: %s\n", e); return shell_status = 2; }
    int prev = CN_SEQ;
    for (int i = 0; i < n; i++) {
        int go = prev == CN_SEQ || (prev == CN_AND && shell_status == 0) || (prev == CN_OR && shell_status != 0);
        if (go) {
            struct cmd c;
            if (parse_expand(&segs[i], &c, &e) < 0) { kprintf("sh: %s\n", e); shell_status = 2; }
            else shell_status = run_cmd(&c);
        }
        prev = segs[i].conn;
    }
    return shell_status;
}

void shell_run(void){
    env_set("PATH", "/os/prog"); env_set("HOME", "/home"); env_set("USER", "root");
    int fd = vfs_open("/etc/motd", O_RDONLY);
    if (fd >= 0) { char b[256]; long n; con_setcolor(C_YELLOW, C_BLACK);
        while ((n = vfs_read(fd, b, sizeof b)) > 0) for (long i = 0; i < n; i++) kputc(b[i]);
        con_setcolor(C_LGRAY, C_BLACK); vfs_close(fd); }
    static char line[LMAX];
    for (;;) {
        prompt();
        int n = readline(line, LMAX);
        if (!n) continue;
        hist_add(line);
        exec_line(line);
    }
}
