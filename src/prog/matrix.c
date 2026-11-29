#include "ulib.h"

#define WIDTH  72
#define HEIGHT 22

static unsigned int rng_state = 0x5EED1234u;

static unsigned int xorshift32(void) {
    unsigned int x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

static int str_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static int parse_int(const char *s, int fallback) {
    if (!s || !*s) return fallback;
    int val = 0;
    while (*s >= '0' && *s <= '9') {
        val = val * 10 + (*s - '0');
        s++;
    }
    return val > 0 ? val : fallback;
}

static void spin_delay(unsigned int ticks) {
    for (volatile unsigned int i = 0; i < ticks * 120000u; i++) {
        __asm__ volatile("nop");
    }
}

/* Glyph pool for the rain stream */
static char random_glyph(void) {
    static const char charset[] =
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ@#$%&*+-=<>?/\\[]{}~";
    return charset[xorshift32() % (sizeof(charset) - 1)];
}

int main(int argc, char **argv) {
    int frames = 60;
    int speed  = 12;

    /* Parse optional CLI flags: matrix [frames] [speed] or --help */
    for (int i = 1; i < argc; i++) {
        if (str_eq(argv[i], "-h") || str_eq(argv[i], "--help")) {
            printf("Usage: %s [frames] [delay_ticks]\n", argc > 0 ? argv[0] : "matrix");
            printf("  frames      Number of animation frames (default: 60)\n");
            printf("  delay_ticks Frame delay multiplier (default: 12)\n");
            return 0;
        }
    }
    if (argc >= 2) frames = parse_int(argv[1], 60);
    if (argc >= 3) speed  = parse_int(argv[2], 12);

    const char *user = k->getenv("USER") ? k->getenv("USER") : "guest";
    const char *pwd  = k->getenv("PWD")  ? k->getenv("PWD")  : "/";

    /* Seed PRNG using stack address + user string for run-to-run variety */
    rng_state ^= (unsigned int)(unsigned long)&frames;
    for (const char *p = user; *p; p++) {
        rng_state = (rng_state * 31u) ^ (unsigned char)(*p);
    }

    int drops[WIDTH];
    int lengths[WIDTH];
    char grid[HEIGHT][WIDTH];

    for (int x = 0; x < WIDTH; x++) {
        drops[x]   = -(int)(xorshift32() % HEIGHT);
        lengths[x] = 4 + (int)(xorshift32() % 10);
        for (int y = 0; y < HEIGHT; y++) {
            grid[y][x] = ' ';
        }
    }

    /* Hide cursor and clear screen */
    printf("\033[?25l\033[2J");

    for (int f = 0; f < frames; f++) {
        /* Update drop physics */
        for (int x = 0; x < WIDTH; x++) {
            int head = drops[x];
            if (head >= 0 && head < HEIGHT) {
                grid[head][x] = random_glyph();
            }
            /* Mutate a random active character for shimmer effect */
            int mut_y = (int)(xorshift32() % HEIGHT);
            if (grid[mut_y][x] != ' ') {
                grid[mut_y][x] = random_glyph();
            }
            int tail = head - lengths[x];
            if (tail >= 0 && tail < HEIGHT) {
                grid[tail][x] = ' ';
            }
            drops[x]++;
            if (drops[x] - lengths[x] > HEIGHT) {
                drops[x]   = -(int)(xorshift32() % 8);
                lengths[x] = 4 + (int)(xorshift32() % 11);
            }
        }

        /* Render frame at cursor home (1,1) */
        printf("\033[H");
        printf("\033[1;36m+-[ PEBBLE OS // KAPI MATRIX ]-----------------------------------------+\033[0m\n");

        for (int y = 0; y < HEIGHT; y++) {
            printf("\033[1;36m|\033[0m");
            for (int x = 0; x < WIDTH; x++) {
                char ch = grid[y][x];
                if (ch == ' ') {
                    putchar(' ');
                } else if (y == drops[x] - 1) {
                    /* Bright white-green leading edge */
                    printf("\033[1;97m%c\033[0m", ch);
                } else if (y >= drops[x] - 4) {
                    /* Bright emerald trail */
                    printf("\033[1;32m%c\033[0m", ch);
                } else {
                    /* Dim forest tail */
                    printf("\033[2;32m%c\033[0m", ch);
                }
            }
            printf("\033[1;36m|\033[0m\n");
        }

        printf("\033[1;36m+----------------------------------------------------------------------+\033[0m\n");
        printf("\033[1;33m USER:\033[0m %-10s \033[1;33mPWD:\033[0m %-24s \033[1;35mFRAME:\033[0m %03d/%03d\n",
               user, pwd, f + 1, frames);

        spin_delay((unsigned int)speed);
    }

    /* Restore cursor and clean exit status */
    printf("\033[?25h\033[1;32m[OK] Pebble OS KAPI session complete.\033[0m\n");
    return 0;
}