#include "ulib.h"
/* Conway's Game of Life for VGA text mode (coloured cells = 2 spaces with
 * background colour). Arrows move cursor, Space toggle cell, P play/pause, N
 * step, +/- speed, 1-3 presets, R random, C clear, Q quit. */
#define BW 26
#define BH 20

static unsigned char board[BH][BW];
static unsigned char next_b[BH][BW];
static int cx, cy, gen, alive, paused, delay_ms;
static unsigned long rng = 88172645463325252UL;

static int rnd(int n) {
  rng ^= rng << 13;
  rng ^= rng >> 7;
  rng ^= rng << 17;
  return (int)(rng % (unsigned)n);
}

static void draw_cell(int r, int c) {
  int cur = (r == cy && c == cx);
  int v = board[r][c];
  int bg = cur ? (v ? 46 : 43) : (v ? 42 : 40);
  printf(ESC "[%d;%dH" ESC "[%dm  ", r + 2, 5 + c * 2, bg);
}

static void draw_board(void) {
  for (int r = 0; r < BH; r++)
    for (int c = 0; c < BW; c++)
      draw_cell(r, c);
  printf(ESC "[0m");
}

static void draw_stats(void) {
  int sx = 5 + BW * 2 + 4;
  printf(ESC "[5;%dH" ESC "[1;32m%6d" ESC "[6;%dH%6d" ESC "[7;%dH%4dms" ESC
             "[0m",
         sx + 7, gen, sx + 7, alive, sx + 7, delay_ms);
  printf(ESC "[9;%dH" ESC "[1;%dm%-8s" ESC "[0m", sx, paused ? 33 : 32,
         paused ? "PAUSED" : "RUNNING");
}

static void draw_all(void) {
  int sx = 5 + BW * 2 + 4;
  printf(ESC "[?25l" ESC "[0m" CLS);
  printf(ESC "[1;5H" ESC "[1;32mG A M E   O F   L I F E" ESC "[0m");
  for (int r = 0; r < BH; r++) {
    printf(ESC "[%d;3H" ESC "[100m  " ESC "[0m", r + 2);
    printf(ESC "[%d;%dH" ESC "[100m  " ESC "[0m", r + 2, 5 + BW * 2);
  }
  printf(ESC "[%d;3H" ESC "[100m", BH + 2);
  for (int i = 0; i < BW + 2; i++)
    printf("  ");
  printf(ESC "[0m");

  printf(ESC "[3;%dH" ESC "[1mSTATUS" ESC "[0m", sx);
  printf(ESC "[5;%dHGen    " ESC "[1;32m%6d" ESC "[0m", sx, gen);
  printf(ESC "[6;%dHAlive  " ESC "[1;32m%6d" ESC "[0m", sx, alive);
  printf(ESC "[7;%dHSpeed  " ESC "[1;32m%4dms" ESC "[0m", sx, delay_ms);

  printf(ESC "[11;%dH" ESC "[36mArrows" ESC "[0m move", sx);
  printf(ESC "[12;%dH" ESC "[36mSpace" ESC "[0m  toggle", sx);
  printf(ESC "[13;%dH" ESC "[36mP" ESC "[0m play/pause", sx);
  printf(ESC "[14;%dH" ESC "[36mN" ESC "[0m step 1 gen", sx);
  printf(ESC "[15;%dH" ESC "[36m+/-" ESC "[0m speed", sx);
  printf(ESC "[16;%dH" ESC "[36m1-3" ESC "[0m presets", sx);
  printf(ESC "[17;%dH" ESC "[36mR" ESC "[0m rand  " ESC "[36mC" ESC "[0m clr",
         sx);
  printf(ESC "[18;%dH" ESC "[36mQ" ESC "[0m quit", sx);

  draw_board();
  draw_stats();
}

static void recount(void) {
  alive = 0;
  for (int r = 0; r < BH; r++)
    for (int c = 0; c < BW; c++)
      alive += board[r][c];
}

static void put_pat(int ox, int oy, const char **rows, int n) {
  memset(board, 0, sizeof board);
  for (int r = 0; r < n; r++) {
    for (int c = 0; rows[r][c]; c++) {
      if (rows[r][c] == 'O' || rows[r][c] == '#' || rows[r][c] == '*') {
        board[(oy + r + BH) % BH][(ox + c + BW) % BW] = 1;
      }
    }
  }
  gen = 0;
  recount();
}

static void load_preset(int id) {
  static const char *glider[] = {".O.", "..O", "OOO"};
  static const char *pulsar[] = {
      "..OOO...OOO..", ".............", "O....O.O....O", "O....O.O....O",
      "O....O.O....O", "..OOO...OOO..", ".............", "..OOO...OOO..",
      "O....O.O....O", "O....O.O....O", "O....O.O....O", ".............",
      "..OOO...OOO.."};
  static const char *rpent[] = {".OO", "OO.", ".O."};
  if (id == 1)
    put_pat(2, 2, glider, 3);
  else if (id == 2)
    put_pat(BW / 2 - 6, BH / 2 - 6, pulsar, 13);
  else
    put_pat(BW / 2 - 1, BH / 2 - 1, rpent, 3);
}

static void randomize(void) {
  for (int r = 0; r < BH; r++)
    for (int c = 0; c < BW; c++)
      board[r][c] = (unsigned char)(rnd(4) == 0);
  gen = 0;
  recount();
}

static int load_file(const char *path) {
  char *buf = u_slurp(path, 0);
  if (!buf)
    return 0;
  memset(board, 0, sizeof board);
  char *cur = buf, *line;
  int r = 1;
  while ((line = u_nextline(&cur)) != 0 && r < BH - 1) {
    if (line[0] == '!')
      continue;
    for (int c = 0; line[c] && c + 1 < BW; c++) {
      if (line[c] == 'O' || line[c] == '#' || line[c] == '1')
        board[r][c + 1] = 1;
    }
    r++;
  }
  k->free(buf);
  gen = 0;
  recount();
  return 1;
}

static void step_life(void) {
  alive = 0;
  for (int r = 0; r < BH; r++) {
    for (int c = 0; c < BW; c++) {
      int n = 0;
      for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
          if (!dx && !dy)
            continue;
          n += board[(r + dy + BH) % BH][(c + dx + BW) % BW];
        }
      }
      unsigned char v = board[r][c] ? (n == 2 || n == 3) : (n == 3);
      next_b[r][c] = v;
      alive += v;
    }
  }
  memcpy(board, next_b, sizeof board);
  gen++;
}

int main(int argc, char **argv) {
  int w, h;
  k->tty_size(&w, &h);
  rng ^= k->clock_ticks();
  if (h < 22 || w < 74) {
    printf("life needs at least a 74x22 pane (you have %dx%d). Use Ctrl-B 1 "
           "and run again.\n",
           w, h);
    return 1;
  }

  cx = BW / 2;
  cy = BH / 2;
  paused = 0;
  delay_ms = 150;

  if (argc >= 2) {
    if (!load_file(argv[1])) {
      printf("life: cannot open %s\n", argv);
      return 1;
    }
    paused = 1;
  } else {
    load_preset(3); /* R-Pentomino starts lively right away */
  }

  draw_all();
  unsigned long last = k->ms();

  for (;;) {
    int key = k->pollkey();
    int ow = w, oh = h;
    k->tty_size(&w, &h);
    if (w != ow || h != oh) {
      if (h < 22 || w < 74) {
        k->sleep_ms(100);
        continue;
      }
      draw_all();
    }

    if (key == 'q' || key == 'Q')
      break;

    if (key == 'p' || key == 'P') {
      paused = !paused;
      draw_stats();
      last = k->ms();
    } else if (key == '+' || key == '=') {
      if (delay_ms > 30)
        delay_ms -= 20;
      draw_stats();
    } else if (key == '-' || key == '_') {
      if (delay_ms < 800)
        delay_ms += 20;
      draw_stats();
    } else if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP ||
               key == KEY_DOWN) {
      int ox = cx, oy = cy;
      if (key == KEY_LEFT)
        cx = (cx - 1 + BW) % BW;
      if (key == KEY_RIGHT)
        cx = (cx + 1) % BW;
      if (key == KEY_UP)
        cy = (cy - 1 + BH) % BH;
      if (key == KEY_DOWN)
        cy = (cy + 1) % BH;
      draw_cell(oy, ox);
      draw_cell(cy, cx);
      printf(ESC "[0m");
    } else if (key == ' ') {
      board[cy][cx] ^= 1;
      alive += board[cy][cx] ? 1 : -1;
      draw_cell(cy, cx);
      printf(ESC "[0m");
      draw_stats();
    } else if (key == 'n' || key == 'N') {
      paused = 1;
      step_life();
      draw_board();
      draw_stats();
    } else if (key == '1' || key == '2' || key == '3') {
      load_preset(key - '0');
      draw_board();
      draw_stats();
      last = k->ms();
    } else if (key == 'r' || key == 'R') {
      randomize();
      draw_board();
      draw_stats();
      last = k->ms();
    } else if (key == 'c' || key == 'C') {
      memset(board, 0, sizeof board);
      gen = 0;
      alive = 0;
      paused = 1;
      draw_board();
      draw_stats();
    }

    if (!paused && k->ms() - last >= (unsigned long)delay_ms) {
      last = k->ms();
      step_life();
      draw_board();
      draw_stats();
    }

    k->sleep_ms(10);
  }

  printf(ESC "[?25h" ESC "[0m" CLS);
  printf("Thanks for playing! Generations: %d, alive: %d.\n", gen, alive);
  return 0;
}
