#include "ulib.h"
#define BW 26
#define BH 20

static unsigned char B[BH][BW], N[BH][BW];
static int cx = BW / 2, cy = BH / 2, gen, alive, paused, delay_ms = 150;
static unsigned long rng = 88172645463325252UL;

static int rnd(int n) {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return (int)(rng % (unsigned)n);
}

static void draw_cell(int r, int c) {
    int bg = (r == cy && c == cx) ? (B[r][c] ? 46 : 43) : (B[r][c] ? 42 : 40);
    printf(ESC "[%d;%dH" ESC "[%dm  ", r + 2, 5 + c * 2, bg);
}

static void draw_stats(void) {
    int sx = 9 + BW * 2;
    printf(ESC "[5;%dH" ESC "[1;32m%6d" ESC "[6;%dH%6d" ESC "[7;%dH%4dms" ESC "[9;%dH" ESC "[1;%dm%-8s" ESC "[0m",
           sx + 7, gen, sx + 7, alive, sx + 7, delay_ms, sx, paused ? 33 : 32, paused ? "PAUSED" : "RUNNING");
}

static void draw(int full) {
    int sx = 9 + BW * 2;
    if (full) {
        printf(ESC "[?25l" ESC "[0m" CLS ESC "[1;5H" ESC "[1;32mG A M E   O F   L I F E" ESC "[0m");
        for (int r = 0; r < BH; r++)
            printf(ESC "[%d;3H" ESC "[100m  " ESC "[%d;%dH  " ESC "[0m", r + 2, r + 2, 5 + BW * 2);
        printf(ESC "[%d;3H" ESC "[100m%*s" ESC "[0m", BH + 2, (BW + 2) * 2, "");
        const char *ui[] = {"\033[3;%dH\033[1mSTATUS\033[0m",
                            "\033[5;%dHGen",
                            "\033[6;%dHAlive",
                            "\033[7;%dHSpeed",
                            "\033[11;%dH\033[36mArrows\033[0m move",
                            "\033[12;%dH\033[36mSpace\033[0m  toggle",
                            "\033[13;%dH\033[36mP\033[0m play/pause",
                            "\033[14;%dH\033[36mN\033[0m step 1 gen",
                            "\033[15;%dH\033[36m+/-\033[0m speed",
                            "\033[16;%dH\033[36m1-3\033[0m presets",
                            "\033[17;%dH\033[36mR\033[0m rand  \033[36mC\033[0m clr",
                            "\033[18;%dH\033[36mQ\033[0m quit"};
        for (int i = 0; i < 12; i++) printf(ui[i], sx);
    }
    for (int r = 0; r < BH; r++)
        for (int c = 0; c < BW; c++) draw_cell(r, c);
    printf(ESC "[0m");
    draw_stats();
}

static void reset_stats(void) {
    gen = alive = 0;
    for (int r = 0; r < BH; r++)
        for (int c = 0; c < BW; c++) alive += B[r][c];
}

static void load_preset(int id) {
    static const char *P[] = {".O./..O/OOO",
                              "..OOO...OOO../............./O....O.O....O/O....O.O....O/O....O.O....O/..OOO...OOO../"
                              "............./..OOO...OOO../O....O.O....O/O....O.O....O/O....O.O....O/............./"
                              "..OOO...OOO..",
                              ".OO/OO./.O."};
    int ox = id == 1 ? 2 : BW / 2 - (id == 2 ? 6 : 1);
    int oy = id == 1 ? 2 : BH / 2 - (id == 2 ? 6 : 1), r = 0, c = 0;
    memset(B, 0, sizeof B);
    for (const char *s = P[id - 1]; *s; s++) {
        if (*s == '/') {
            r++;
            c = 0;
            continue;
        }
        if (*s == 'O') B[(oy + r + BH) % BH][(ox + c + BW) % BW] = 1;
        c++;
    }
    reset_stats();
}

static int load_file(const char *path) {
    char *buf = slurp(path, 0), *cur = buf, *line;
    if (!buf) return 0;
    memset(B, 0, sizeof B);
    for (int r = 1; (line = nextline(&cur)) && r < BH - 1;) {
        if (line[0] == '!') continue;
        for (int c = 0; line[c] && c + 1 < BW; c++) B[r][c + 1] = (line[c] == 'O' || line[c] == '#' || line[c] == '1');
        r++;
    }
    free(buf);
    reset_stats();
    return 1;
}

static void step(void) {
    alive = 0;
    for (int r = 0; r < BH; r++)
        for (int c = 0; c < BW; c++) {
            int n = -B[r][c];
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) n += B[(r + dy + BH) % BH][(c + dx + BW) % BW];
            alive += (N[r][c] = B[r][c] ? (n == 2 || n == 3) : (n == 3));
        }
    memcpy(B, N, sizeof B);
    gen++;
}

int main(int argc, char **argv) {
    int w, h;
    tty_size(&w, &h);
    rng ^= clock_ticks();
    if (h < 22 || w < 74)
        return printf("life needs at least a 74x22 pane (you have %dx%d). Use Ctrl-B 1 and run "
                      "again.\n",
                      w, h),
               1;
    if (argc >= 2) {
        if (!load_file(argv[1])) return printf("life: cannot open %s\n", argv[1]), 1;
        paused = 1;
    } else load_preset(3);

    draw(1);
    for (unsigned long last = clock_ms();;) {
        int key = pollkey(), ow = w, oh = h;
        tty_size(&w, &h);
        if (w != ow || h != oh) {
            if (h < 22 || w < 74) {
                nanosleep(MSEC(100), 0);
                continue;
            }
            draw(1);
        }
        if (key == 'q' || key == 'Q') break;
        if (key == 'p' || key == 'P') {
            paused = !paused;
            draw_stats();
            last = clock_ms();
        } else if (key == '+' || key == '=') {
            if (delay_ms > 30) delay_ms -= 20;
            draw_stats();
        } else if (key == '-' || key == '_') {
            if (delay_ms < 800) delay_ms += 20;
            draw_stats();
        } else if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN) {
            int ox = cx, oy = cy;
            cx = (cx + (key == KEY_RIGHT) - (key == KEY_LEFT) + BW) % BW;
            cy = (cy + (key == KEY_DOWN) - (key == KEY_UP) + BH) % BH;
            draw_cell(oy, ox);
            draw_cell(cy, cx);
            printf(ESC "[0m");
        } else if (key == ' ') {
            alive += (B[cy][cx] ^= 1) ? 1 : -1;
            draw_cell(cy, cx);
            printf(ESC "[0m");
            draw_stats();
        } else if (key == 'n' || key == 'N') {
            paused = 1;
            step();
            draw(0);
        } else if (key >= '1' && key <= '3') {
            load_preset(key - '0');
            draw(0);
            last = clock_ms();
        } else if (key == 'r' || key == 'R') {
            for (int r = 0; r < BH; r++)
                for (int c = 0; c < BW; c++) B[r][c] = rnd(4) == 0;
            reset_stats();
            draw(0);
            last = clock_ms();
        } else if (key == 'c' || key == 'C') {
            memset(B, 0, sizeof B);
            gen = alive = 0;
            paused = 1;
            draw(0);
        }

        if (!paused && clock_ms() - last >= (unsigned long)delay_ms) {
            last = clock_ms();
            step();
            draw(0);
        }
        nanosleep(MSEC(10), 0);
    }
    printf(ESC "[?25h" ESC "[0m" CLS "Thanks for playing! Generations: %d, alive: %d.\n", gen, alive);
    return 0;
}
