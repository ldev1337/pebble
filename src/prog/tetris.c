#include "ulib.h"
/* Tetris for VGA text mode (coloured cells = 2 spaces with a background colour).
 * Left/Right move, Up rotate, Down soft drop, Space hard drop, P pause, Q quit.  Needs a 22-row pane (Ctrl-B 1). */
#define BW 10
#define BH 20
static const u16 shapes[7][4] = {                  /* 4x4 bitmaps, 4 rotations, bit = row*4+col */
    {0x0F00, 0x2222, 0x00F0, 0x4444},   /* I */
    {0x6600, 0x6600, 0x6600, 0x6600},   /* O */
    {0x4E00, 0x4640, 0x0E40, 0x4C40},   /* T */
    {0x6C00, 0x4620, 0x06C0, 0x8C40},   /* S */
    {0xC600, 0x2640, 0x0C60, 0x4C80},   /* Z */
    {0x8E00, 0x6440, 0x0E20, 0x44C0},   /* J */
    {0x2E00, 0x4460, 0x0E80, 0xC440},   /* L */
};
static const i32 bgc[8] = { 0, 46, 43, 45, 42, 41, 44, 47 };  /* ANSI background per piece (1..7) */
static u8 board[BH][BW];
static i32 px, py, pr, pt, nt, score, lines, level, over, paused;
static u64 rng = 88172645463325252UL;
static i32 rnd(i32 n){ rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (i32)(rng % (u32)n); }
static i32 cell(i32 t, i32 r, i32 row, i32 col){ return (shapes[t][r] >> (15 - (row * 4 + col))) & 1; }
static i32 fits(i32 t, i32 r, i32 x, i32 y){
    for (i32 i = 0; i < 4; i++) for (i32 j = 0; j < 4; j++) if (cell(t, r, i, j)) {
        i32 bx = x + j, by = y + i;
        if (bx < 0 || bx >= BW || by >= BH || (by >= 0 && board[by][bx])) return 0;
    }
    return 1;
}
static void spawn_piece(void){
    pt = nt; nt = rnd(7); pr = 0; px = 3; py = -1;
    if (!fits(pt, pr, px, py)) over = 1;
}
static void draw_cell(i32 row, i32 col, i32 color){          /* board cell -> screen */
    printf(ESC "[%d;%dH" ESC "[%dm  ", row + 2, 5 + col * 2, color ? bgc[color] : 40);
}
static void draw_all(void){
    printf(ESC "[?25l" ESC "[0m" CLS);
    printf(ESC "[1;5H" ESC "[1;33mT E T R I S" ESC "[0m");
    for (i32 r = 0; r < BH; r++) { printf(ESC "[%d;3H" ESC "[100m  " ESC "[0m", r + 2); printf(ESC "[%d;%dH" ESC "[100m  " ESC "[0m", r + 2, 5 + BW * 2); }
    printf(ESC "[%d;3H" ESC "[100m", BH + 2); for (i32 i = 0; i < BW + 2; i++) printf("  "); printf(ESC "[0m");
    printf(ESC "[4;30H" ESC "[1mNEXT" ESC "[0m");
    printf(ESC "[11;30HScore  " ESC "[1;32m%6d" ESC "[0m", score);
    printf(ESC "[12;30HLines  " ESC "[1;32m%6d" ESC "[0m", lines);
    printf(ESC "[13;30HLevel  " ESC "[1;32m%6d" ESC "[0m", level);
    printf(ESC "[16;30H" ESC "[36m< >" ESC "[0m move   " ESC "[36m^" ESC "[0m rotate");
    printf(ESC "[17;30H" ESC "[36mv" ESC "[0m soft    " ESC "[36mspace" ESC "[0m drop");
    printf(ESC "[18;30H" ESC "[36mp" ESC "[0m pause   " ESC "[36mq" ESC "[0m quit");
    for (i32 r = 0; r < BH; r++) for (i32 c = 0; c < BW; c++) draw_cell(r, c, board[r][c]);
    printf(ESC "[0m");
}
static void draw_4x4(i32 t, i32 r, i32 sx, i32 sy, i32 mode){
    for (i32 i = 0; i < 4; i++) for (i32 j = 0; j < 4; j++) {
        i32 on = cell(t, r, i, j);
        if (mode < 0) printf(ESC "[%d;%dH" ESC "[%dm  ", sy + i, sx + j * 2, on ? bgc[t + 1] : 40);
        else if (on && py + i >= 0) draw_cell(py + i, px + j, mode ? board[py + i][px + j] : t + 1);
    }
    printf(ESC "[0m");
}
static void draw_piece(i32 erase){ draw_4x4(pt, pr, 0, 0, erase); }
static void draw_next(void){ draw_4x4(nt, 0, 30, 6, -1); }
static void draw_stats(void){
    printf(ESC "[11;38H" ESC "[1;32m%6d" ESC "[12;38H%6d" ESC "[13;38H%6d" ESC "[0m", score, lines, level);
}
static void lock_piece(void){
    for (i32 i = 0; i < 4; i++) for (i32 j = 0; j < 4; j++) if (cell(pt, pr, i, j)) { i32 by = py + i, bx = px + j; if (by >= 0) board[by][bx] = (u8)(pt + 1); }
    i32 cleared = 0;
    for (i32 r = BH - 1; r >= 0; r--) {
        i32 full = 1; for (i32 c = 0; c < BW; c++) if (!board[r][c]) full = 0;
        if (!full) continue;
        for (i32 y = r; y > 0; y--) memcpy(board[y], board[y - 1], BW);
        memset(board[0], 0, BW); cleared++; r++;
    }
    static const i32 pts[5] = { 0, 100, 300, 500, 800 };
    score += pts[cleared] * (level + 1); lines += cleared; level = lines / 10;
    if (cleared) { for (i32 r = 0; r < BH; r++) for (i32 c = 0; c < BW; c++) draw_cell(r, c, board[r][c]); printf(ESC "[0m"); }
}
static void reset(void){ memset(board, 0, sizeof board); score = lines = level = over = paused = 0; nt = rnd(7); spawn_piece(); draw_all(); draw_next(); }
int main(i32 argc, char **argv){
    (void)argc; (void)argv; i32 w, h; tty_size(&w, &h);
    rng ^= clock_ticks();
    if (h < 22) { printf("tetris needs a 22-row pane (you have %d). Use Ctrl-B 1 (one pane) and run again.\n", h); return 1; }
    reset(); draw_piece(0);
    u64 last = ms();
    for (;;) {
        i32 key = pollkey();
        i32 ow = w, oh = h; tty_size(&w, &h);
        if (w != ow || h != oh) { if (h < 22) { sleep_ms(100); continue; } draw_all(); draw_next(); if (!over) draw_piece(0); }
        if (key == 'q' || key == 'Q') break;
        if (over) {
            printf(ESC "[8;6H" ESC "[41;1;37m  GAME  OVER  " ESC "[0m" ESC "[9;6H" ESC "[1mr = restart, q = quit" ESC "[0m");
            if (key == 'r' || key == 'R') { reset(); draw_piece(0); last = ms(); } else sleep_ms(30);
            continue;
        }
        if (key == 'p' || key == 'P') { paused = !paused; printf(ESC "[8;8H" ESC "[1;33m%s" ESC "[0m", paused ? " PAUSED " : "        "); 
            if (!paused) for (i32 c = 0; c < BW; c++) draw_cell(3, c, board[3][c]); }
        if (paused) { sleep_ms(30); last = ms(); continue; }
        i32 moved = 0, nx = px, nr = pr, ny = py;
        if (key == KEY_LEFT) nx--; else if (key == KEY_RIGHT) nx++;
        else if (key == KEY_UP) nr = (pr + 1) & 3;
        else if (key == KEY_DOWN) { ny++; score++; }
        else if (key == ' ') { while (fits(pt, pr, px, ny + 1)) { ny++; score += 2; } }
        if (key == KEY_UP && !fits(pt, nr, nx, ny)) { if (fits(pt, nr, nx - 1, ny)) nx--; else if (fits(pt, nr, nx + 1, ny)) nx++; }
        if ((nx != px || nr != pr || ny != py) && fits(pt, nr, nx, ny)) { draw_piece(1); px = nx; pr = nr; py = ny; moved = 1; }
        i32 interval = 600 - level * 50; if (interval < 80) interval = 80;
        i32 hard = key == ' ';
        if (hard || ms() - last >= (u64)interval) {
            last = ms();
            if (!hard && fits(pt, pr, px, py + 1)) { draw_piece(1); py++; moved = 1; }
            else if (hard || !fits(pt, pr, px, py + 1)) { draw_piece(0); lock_piece(); spawn_piece(); draw_next(); draw_stats(); if (!over) draw_piece(0); continue; }
        }
        if (moved) { draw_piece(0); draw_stats(); }
        sleep_ms(10);
    }
    printf(ESC "[?25h" ESC "[0m" CLS);
    printf("Thanks for playing! Score %d, lines %d.\n", score, lines);
    return 0;
}
