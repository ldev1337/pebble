#include "kernel.h"
/* Three virtual terminals + a tiny multiplexer.
 *  - Layout 1..3 splits the 80x25 screen horizontally: each pane has a 1-row header, panes stack top->bottom.
 *  - Each terminal keeps its own cell buffer, so hidden terminals keep running.
 *  - ANSI subset: CSI n A B C D, r;c H/f, J, K, m (16 colours + bold + reverse), ?25 h/l.
 *  - Bytes written to the focused terminal are mirrored by the platform console backend.
 *  - Keys: Ctrl-B then 1/2/3 = layout, o = next pane; F1/F2/F3 = focus VT (opens pane if hidden);
 *          Ctrl-C = SIGINT-like kill of the foreground job.                                    */
#define COLS 80
#define ROWS 25
#define NT 3

struct term {
    u16 cells[24 * COLS];
    i32 rows, row, col, top, hdr;
    i32 fg, bg, inv, curvis;
    i32 esc, nargs, args[4], priv;
    u16 q[64]; u32 qh, qt;
    i32 fg_pgid;
    char line[256]; i32 llen, lpos, lready;          /* cooked-mode line (read(0) on a tty) */
};
static struct term T[NT];
static i32 nvis = 1, focus, prefix;
static const u8 a2v[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

static inline u16 attr_of(struct term *t){
    i32 f = t->fg, b = t->bg; if (t->inv) { i32 x = f & 7; f = b & 7; b = x; }
    return (u16)(((b & 15) << 4) | (f & 15)) << 8;
}
static void hwcursor(void){
    struct term *t = &T[focus]; i32 pos = 0x7FF;
    if (t->curvis && t->top >= 0) pos = (t->top + t->row) * COLS + t->col;
    console_cursor(pos);
}
static void blit(struct term *t){
    if (t->top < 0) return;
    for (i32 i = 0; i < t->rows * COLS; i++) console_cell(t->top * COLS + i, t->cells[i]);
}
static void cell(struct term *t, i32 r, i32 c, u16 v){
    t->cells[r * COLS + c] = v;
    if (t->top >= 0) console_cell((t->top + r) * COLS + c, v);
}
static void scroll_buf(struct term *t, i32 n){
    if (n >= t->rows) n = t->rows;
    memmove(t->cells, t->cells + n * COLS, (t->rows - n) * COLS * 2);
    for (i32 i = (t->rows - n) * COLS; i < t->rows * COLS; i++) t->cells[i] = attr_of(t) | ' ';
}
static void newline(struct term *t){
    t->col = 0;
    if (++t->row >= t->rows) { t->row = t->rows - 1; scroll_buf(t, 1); blit(t); }
}
static void clear_range(struct term *t, i32 from, i32 to){            /* cell indexes [from,to) */
    for (i32 i = from; i < to; i++) cell(t, i / COLS, i % COLS, attr_of(t) | ' ');
}
static void sgr(struct term *t, i32 a){
    if (a == 0) { t->fg = 7; t->bg = 0; t->inv = 0; }
    else if (a == 1) t->fg |= 8; else if (a == 22) t->fg &= 7;
    else if (a == 7) t->inv = 1; else if (a == 27) t->inv = 0;
    else if (a >= 30 && a <= 37) t->fg = a2v[a - 30] | (t->fg & 8);
    else if (a >= 90 && a <= 97) t->fg = a2v[a - 90] | 8;
    else if (a >= 40 && a <= 47) t->bg = a2v[a - 40];
    else if (a >= 100 && a <= 107) t->bg = a2v[a - 100] | 8;
    else if (a == 39) t->fg = 7; else if (a == 49) t->bg = 0;
}
static void csi(struct term *t, i32 f){
    i32 a0 = t->args[0], n = a0 ? a0 : 1;
    switch (f) {
    case 'A': t->row -= n; if (t->row < 0) t->row = 0; break;
    case 'B': t->row += n; if (t->row >= t->rows) t->row = t->rows - 1; break;
    case 'C': t->col += n; if (t->col >= COLS) t->col = COLS - 1; break;
    case 'D': t->col -= n; if (t->col < 0) t->col = 0; break;
    case 'H': case 'f': {
        i32 r = (t->nargs > 0 && t->args[0] ? t->args[0] : 1) - 1, c = (t->nargs > 1 && t->args[1] ? t->args[1] : 1) - 1;
        t->row = r >= t->rows ? t->rows - 1 : r; t->col = c >= COLS ? COLS - 1 : c; break; }
    case 'J': { i32 p = t->row * COLS + t->col;
        if (a0 == 2) clear_range(t, 0, t->rows * COLS); else if (a0 == 1) clear_range(t, 0, p + 1);
        else clear_range(t, p, t->rows * COLS); break; }
    case 'K': { i32 s = t->row * COLS;
        if (a0 == 2) clear_range(t, s, s + COLS); else if (a0 == 1) clear_range(t, s, s + t->col + 1);
        else clear_range(t, s + t->col, s + COLS); break; }
    case 'm': if (!t->nargs) sgr(t, 0); for (i32 i = 0; i < t->nargs; i++) sgr(t, t->args[i]); break;
    case 'h': case 'l': if (t->priv && a0 == 25) t->curvis = (f == 'h'); break;
    }
}
static void putc_t(struct term *t, u8 c){
    if (t->esc == 1) { if (c == '[') { t->esc = 2; t->nargs = 0; t->priv = 0; memset(t->args, 0, sizeof t->args); } else t->esc = 0; return; }
    if (t->esc == 2) {
        if (c == '?') t->priv = 1;
        else if (c >= '0' && c <= '9') { if (!t->nargs) t->nargs = 1; t->args[t->nargs - 1] = t->args[t->nargs - 1] * 10 + (c - '0'); }
        else if (c == ';') { if (!t->nargs) t->nargs = 1; if (t->nargs < 4) t->nargs++; }
        else { t->esc = 0; csi(t, c); }
        return;
    }
    switch (c) {
    case 27: t->esc = 1; break;
    case '\n': newline(t); break;
    case '\r': t->col = 0; break;
    case '\b': if (t->col > 0) t->col--; else if (t->row > 0) { t->row--; t->col = COLS - 1; } break;
    case '\t': { i32 n = 4 - t->col % 4; while (n--) { cell(t, t->row, t->col, attr_of(t) | ' '); if (++t->col >= COLS) newline(t); } } break;
    case 7: break;
    default:
        cell(t, t->row, t->col, attr_of(t) | c);
        if (++t->col >= COLS) newline(t);
    }
}
void term_write(i32 ti, const char *b, usize n){
    struct term *t = &T[ti];
    for (usize i = 0; i < n; i++) putc_t(t, (u8)b[i]);
    if (ti == focus) { console_write(b, n); hwcursor(); }
}
void term_size(i32 ti, i32 *w, i32 *h){ *w = COLS; *h = T[ti].rows; }
void term_set_fg(i32 ti, i32 pgid){ T[ti].fg_pgid = pgid; }
/* ---- headers / layout ---- */
static void put_row(i32 row, const char *s, u8 attr){
    i32 i = 0;
    for (; s[i] && i < COLS; i++) console_cell(row * COLS + i, (u16)attr << 8 | (u8)s[i]);
    for (; i < COLS; i++) console_cell(row * COLS + i, (u16)attr << 8 | ' ');
}
static void draw_hdr(i32 i){
    char b[96]; struct term *t = &T[i];
    i32 n = ksnprintf(b, sizeof b, " VT%d sh        ", i + 1);
    if (i == 0 || nvis == 1) {
        usize u, f, bl; heap_stats(&u, &f, &bl);
        u64 up = uptime_ms() / 1000;
        i32 load = sched_load();
        i32 live = 0; for (usize k = 0; k < proc_cap; k++) if (procs[k] && procs[k]->state == P_RUN) live++;
        ksnprintf(b + n, sizeof b - n, " cpu %3d%%  mem %luK/%luM  up %02lu:%02lu:%02lu  procs %d ",
                  load, (u64)(u >> 10), (u64)((u + f) >> 20),
                  (u64)(up / 3600), (u64)(up / 60 % 60), (u64)(up % 60), live);
    } else ksnprintf(b + n, sizeof b - n, " ^B 1/2/3 split  o next  F1-F3 focus");
    put_row(t->hdr, b, i == focus ? 0x1F : 0x70);
}
void mux_tick(void){ draw_hdr(0); }

static void set_rows(struct term *t, i32 h){
    if (t->rows == h) return;
    if (t->row >= h) { i32 s = t->row - h + 1; scroll_buf(t, s); t->row -= s; }
    if (h < t->rows) for (i32 i = h * COLS; i < t->rows * COLS; i++) t->cells[i] = 0x0700 | ' ';
    t->rows = h;
}
void term_layout(i32 n){
    if (n < 1) n = 1; if (n > NT) n = NT;
    nvis = n; i32 avail = ROWS - n, base = avail / n, extra = avail % n, y = 0;
    for (i32 i = 0; i < NT; i++) {
        if (i < n) { i32 h = base + (i < extra); T[i].hdr = y; T[i].top = y + 1; set_rows(&T[i], h); y += h + 1; }
        else T[i].top = -1;
    }
    if (focus >= n) focus = n - 1;
    for (i32 i = 0; i < n; i++) { blit(&T[i]); draw_hdr(i); }
    hwcursor();
    for (i32 i = 0; i < NT; i++) wake(&T[i]);               /* let programs notice new geometry */
}
void term_init(void){
    console_init();
    for (i32 i = 0; i < NT; i++) {
        T[i].rows = 24; T[i].fg = 7; T[i].bg = 0; T[i].curvis = 1;
        for (i32 k = 0; k < 24 * COLS; k++) T[i].cells[k] = 0x0700 | ' ';
    }
    term_layout(1);
}

/* ---- input ---- */
void term_push(i32 ti, i32 key){
    struct term *t = &T[ti];
    if (((t->qt + 1) & 63) == t->qh) return;
    t->q[t->qt] = (u16)key; t->qt = (t->qt + 1) & 63; wake(t);
}
i32 term_pop(i32 ti, i32 block){
    struct term *t = &T[ti];
    while (t->qh == t->qt) { if (!block) return -1; block_on(t); }
    i32 k = t->q[t->qh]; t->qh = (t->qh + 1) & 63; return k;
}
i64 term_cooked_read(i32 ti, char *buf, usize n){
    struct term *t = &T[ti];
    for (;;) {
        if (t->lready) {
            usize c = t->llen - t->lpos; if (c > n) c = n;
            memcpy(buf, t->line + t->lpos, c); t->lpos += c;
            if (t->lpos >= t->llen) t->llen = t->lpos = t->lready = 0;
            return (i64)c;
        }
        i32 k = term_pop(ti, 1);
        if (k == 4) { if (!t->llen) return 0; t->lready = 1; }
        else if (k == '\n') { t->line[t->llen++] = '\n'; term_write(ti, "\n", 1); t->lready = 1; }
        else if (k == '\b') { if (t->llen) { t->llen--; term_write(ti, "\b \b", 3); } }
        else if (k >= 32 && k < 127 && t->llen < 255) { char c = (char)k; t->line[t->llen++] = c; term_write(ti, &c, 1); }
    }
}
void input_key(i32 key){
    if (!key) return;
    if (prefix) {
        prefix = 0;
        if (key >= '1' && key <= '3') term_layout(key - '0');
        else if (key == 'o' || key == '\t') { focus = (focus + 1) % nvis; term_layout(nvis); }
        else if (key == 2) term_push(focus, 2);
        return;
    }
    if (key == 2) { prefix = 1; return; }                    /* Ctrl-B */
    if (key >= KEY_F1 && key <= KEY_F1 + 2) {
        i32 i = key - KEY_F1; if (i >= nvis) term_layout(i + 1);
        focus = i; term_layout(nvis); return;
    }
    if (key == 3 && T[focus].fg_pgid) { proc_kill_pgid(T[focus].fg_pgid, 130); return; }
    term_push(focus, key);
}

void term_panic(const char *s){
    i32 row = 0, col = 0;
    for (i32 i = 0; i < COLS * ROWS; i++) console_cell(i, 0x4F00 | ' ');
    for (; *s && row < ROWS; s++) {
        if (*s == '\n' || col >= COLS) { row++; col = 0; if (*s == '\n') continue; }
        console_cell(row * COLS + col++, 0x4F00 | (u8)*s);
    }
    console_write("\nPANIC\n", 7);
}
