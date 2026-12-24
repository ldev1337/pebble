#include "kernel.h"
/* Virtual terminals, one visible at a time (row 0 = status bar, rows 1..24 = active VT). */
#define COLS 80
#define ROWS 25
#define VROWS (ROWS - 1)
#define VCELLS (VROWS * COLS)
struct term {
    u16 *cells, q[32];
    u8 row, col, fg, bg, inv, curvis, esc, nargs, priv, qh, qt, lready, sh;
    u16 llen, lpos;
    int args[4], fg_pgid;
    char line[256];
};
static struct term T[NT];
static int focus;
static const u8 a2v[8] = {0, 4, 2, 6, 1, 5, 3, 7};
static inline u16 attr_of(struct term *t) {
    int f = t->fg, b = t->bg;
    if (t->inv) {
        int x = f & 7;
        f = b & 7;
        b = x;
    }
    return (u16)(((b & 15) << 4) | (f & 15)) << 8;
}
static u16 *ensure(struct term *t) {
    if (!t->cells && (t->cells = kmalloc(VCELLS * 2)))
        for (int i = 0; i < VCELLS; i++) t->cells[i] = 0x0700 | ' ';
    return t->cells;
}
static void hwcursor(void) {
    struct term *t = &T[focus];
    console_cursor(t->curvis ? (t->row + 1) * COLS + t->col : 0x7FF);
}
static void blit(struct term *t) {
    if (t == &T[focus] && ensure(t))
        for (int i = 0; i < VCELLS; i++) console_cell(COLS + i, t->cells[i]);
}
static void cell(struct term *t, int r, int c, u16 v) {
    if (!ensure(t)) return;
    t->cells[r * COLS + c] = v;
    if (t == &T[focus]) console_cell((r + 1) * COLS + c, v);
}
static void clear_range(struct term *t, int from, int to) {
    if (!ensure(t)) return;
    u16 v = attr_of(t) | ' ';
    for (int i = from; i < to; i++) {
        t->cells[i] = v;
        if (t == &T[focus]) console_cell(COLS + i, v);
    }
}
static void newline(struct term *t) {
    t->col = 0;
    if (++t->row >= VROWS) {
        t->row = VROWS - 1;
        if (!ensure(t)) return;
        memmove(t->cells, t->cells + COLS, (VROWS - 1) * COLS * 2);
        clear_range(t, (VROWS - 1) * COLS, VCELLS);
        blit(t);
    }
}
static void sgr(struct term *t, int a) {
    if (a == 0) {
        t->fg = 7;
        t->bg = 0;
        t->inv = 0;
    } else if (a == 1) t->fg |= 8;
    else if (a == 22) t->fg &= 7;
    else if (a == 7) t->inv = 1;
    else if (a == 27) t->inv = 0;
    else if (a >= 30 && a <= 37) t->fg = a2v[a - 30] | (t->fg & 8);
    else if (a >= 90 && a <= 97) t->fg = a2v[a - 90] | 8;
    else if (a >= 40 && a <= 47) t->bg = a2v[a - 40];
    else if (a >= 100 && a <= 107) t->bg = a2v[a - 100] | 8;
    else if (a == 39) t->fg = 7;
    else if (a == 49) t->bg = 0;
}
static void csi(struct term *t, int f) {
    int a0 = t->args[0], n = a0 ? a0 : 1;
    switch (f) {
    case 'A': t->row = t->row > n ? (u8)(t->row - n) : 0; break;
    case 'B': t->row = t->row + n >= VROWS ? VROWS - 1 : (u8)(t->row + n); break;
    case 'C': t->col = t->col + n >= COLS ? COLS - 1 : (u8)(t->col + n); break;
    case 'D': t->col = t->col > n ? (u8)(t->col - n) : 0; break;
    case 'H':
    case 'f': {
        int r = (t->nargs > 0 && t->args[0] ? t->args[0] : 1) - 1, c = (t->nargs > 1 && t->args[1] ? t->args[1] : 1) - 1;
        t->row = (u8)(r < 0 ? 0 : r >= VROWS ? VROWS - 1 : r);
        t->col = (u8)(c < 0 ? 0 : c >= COLS ? COLS - 1 : c);
        break;
    }
    case 'G': t->col = (u8)(n > COLS ? COLS - 1 : n - 1); break;
    case 'd': t->row = (u8)(n > VROWS ? VROWS - 1 : n - 1); break;
    case 'J': {
        int p = t->row * COLS + t->col;
        if (a0 == 2) clear_range(t, 0, VCELLS);
        else if (a0 == 1) clear_range(t, 0, p + 1);
        else clear_range(t, p, VCELLS);
        break;
    }
    case 'K': {
        int s = t->row * COLS;
        if (a0 == 2) clear_range(t, s, s + COLS);
        else if (a0 == 1) clear_range(t, s, s + t->col + 1);
        else clear_range(t, s + t->col, s + COLS);
        break;
    }
    case 'm':
        if (!t->nargs) sgr(t, 0);
        for (int i = 0; i < t->nargs; i++) sgr(t, t->args[i]);
        break;
    case 'h':
    case 'l':
        if (t->priv && a0 == 25) t->curvis = (f == 'h');
        break;
    }
}
static void putc_t(struct term *t, u8 c) {
    if (t->esc == 1) {
        if (c == '[') {
            t->esc = 2;
            t->nargs = 0;
            t->priv = 0;
            memset(t->args, 0, sizeof t->args);
        } else t->esc = 0;
        return;
    }
    if (t->esc == 2) {
        if (c == '?') t->priv = 1;
        else if (c >= '0' && c <= '9') {
            if (!t->nargs) t->nargs = 1;
            t->args[t->nargs - 1] = t->args[t->nargs - 1] * 10 + (c - '0');
        } else if (c == ';') {
            if (!t->nargs) t->nargs = 1;
            if (t->nargs < 4) t->nargs++;
        } else {
            t->esc = 0;
            csi(t, c);
        }
        return;
    }
    switch (c) {
    case 27: t->esc = 1; break;
    case '\n': newline(t); break;
    case '\r': t->col = 0; break;
    case '\b':
        if (t->col) t->col--;
        else if (t->row) {
            t->row--;
            t->col = COLS - 1;
        }
        break;
    case '\t': {
        int n = 4 - (t->col & 3);
        while (n--) {
            cell(t, t->row, t->col, attr_of(t) | ' ');
            if (++t->col >= COLS) newline(t);
        }
    } break;
    case 7: break;
    default:
        cell(t, t->row, t->col, attr_of(t) | c);
        if (++t->col >= COLS) newline(t);
    }
}
void term_write(int ti, const char *b, usize n) {
    if ((unsigned)ti >= NT) return;
    struct term *t = &T[ti];
    t->sh = 1;
    for (usize i = 0; i < n; i++) putc_t(t, (u8)b[i]);
    if (ti == focus) { hwcursor(); }
}
void term_size(int ti, int *w, int *h) {
    (void)ti;
    *w = COLS;
    *h = VROWS;
}
void term_set_fg(int ti, int pgid) {
    if ((unsigned)ti < NT) T[ti].fg_pgid = pgid;
}

void term_wait(int ti) { block_on(&T[ti]); }
int term_get_fg(int ti) { return (unsigned)ti < NT ? T[ti].fg_pgid : 0; }
int term_ready(int ti) { return (unsigned)ti < NT && (T[ti].lready || T[ti].qh != T[ti].qt); }

/* ---- status bar / switching ---- */
static void draw_hdr(int i) {
    char b[96];
    usize u, f, bl;
    heap_stats(&u, &f, &bl);
    u64 up = uptime_ms() / 1000, mins = up / 60, hrs = mins / 60;
    int live = 0;
    for (usize k = 0; k < proc_cap; k++)
        if (procs[k] && procs[k]->state == P_RUN) live++;
    int n = ksnprintf(b, sizeof b, " VT%d sh  [F1-F%d]   cpu %3d%%  mem %luK/%luM  up %02lu:%02u:%02u  procs %d ", i + 1, NT, sched_load(), (unsigned long)(u >> 10), (unsigned long)((u + f) >> 20), (unsigned long)hrs, (unsigned)(mins % 60),
                      (unsigned)(up % 60), live);
    for (int c = 0; c < COLS; c++) console_cell(c, 0x1F00 | (u8)(c < n ? b[c] : ' '));
}
void mux_tick(void) { draw_hdr(focus); }
static void term_focus(int ti) {
    if ((unsigned)ti >= NT) return;
    focus = ti;
    if (ti && !T[ti].sh) {
        T[ti].sh = 1;
        char tn[2] = {(char)('0' + ti), 0}, *av[3] = {"sh", tn, 0};
        struct fobj *tty = fo_new(F_TTY);
        tty->term = ti;
        struct spawn sp = {.path = "/os/prog/sh", .name = "sh", .argc = 2, .argv = av, .io = {tty, tty, tty}};
        if (proc_spawn(&sp) < 0) T[ti].sh = 0;
        fo_put(tty);
    }
    blit(&T[ti]);
    draw_hdr(ti);
    hwcursor();
}
void term_init(void) {
    console_init();
    for (int i = 0; i < NT; i++) {
        T[i].fg = 7;
        T[i].curvis = 1;
    }
    term_focus(0);
}

/* ---- input ---- */
void term_push(int ti, int key) {
    if ((unsigned)ti >= NT) return;
    struct term *t = &T[ti];
    if (((t->qt + 1) & 31) == t->qh) return;
    t->q[t->qt] = (u16)key;
    t->qt = (t->qt + 1) & 31;
    wake(t);
}
int term_pop(int ti, int block) {
    if ((unsigned)ti >= NT) return -1;
    struct term *t = &T[ti];
    while (t->qh == t->qt) {
        if (!block) return -1;
        block_on(t);
    }
    int k = t->q[t->qh];
    t->qh = (t->qh + 1) & 31;
    return k;
}
long term_cooked_read(int ti, char *buf, usize n) {
    if ((unsigned)ti >= NT) return E_INVAL;
    struct term *t = &T[ti];
    for (;;) {
        if (t->lready) {
            usize c = t->llen - t->lpos;
            if (c > n) c = n;
            memcpy(buf, t->line + t->lpos, c);
            t->lpos += (u16)c;
            if (t->lpos >= t->llen) t->llen = t->lpos = t->lready = 0;
            return (long)c;
        }
        int k = term_pop(ti, 1);
        if (k == 4) {
            if (!t->llen) return 0;
            t->lready = 1;
        } else if (k == '\n') {
            t->line[t->llen++] = '\n';
            term_write(ti, "\n", 1);
            t->lready = 1;
        } else if (k == '\b') {
            if (t->llen) {
                t->llen--;
                term_write(ti, "\b \b", 3);
            }
        } else if (k >= 32 && k < 127 && t->llen < 255) {
            char c = (char)k;
            t->line[t->llen++] = c;
            term_write(ti, &c, 1);
        }
    }
}
void input_key(int key) {
    if (!key) return;
    if (key >= KEY_F1 && key < KEY_F1 + NT) {
        term_focus(key - KEY_F1);
        return;
    }
    if (key == 3 && T[focus].fg_pgid && lx_interrupt(focus, T[focus].fg_pgid)) return;
    term_push(focus, key);
}
void term_panic(const char *s) {
    console_write(s, strlen(s));
    int row = 0, col = 0;
    for (int i = 0; i < COLS * ROWS; i++) console_cell(i, 0x4F00 | ' ');
    for (; *s && row < ROWS; s++) {
        if (*s == '\n' || col >= COLS) {
            row++;
            col = 0;
            if (*s == '\n') continue;
        }
        console_cell(row * COLS + col++, 0x4F00 | (u8)*s);
    }
}