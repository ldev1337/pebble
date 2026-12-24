#include "ulib.h"
#define MAX_COLS 160
#define MAX_ROWS 60
typedef struct {
    char ch;
    unsigned char bold;
} Cell;
typedef struct { int head, len, period, wait; } Stream;
static Cell cells[MAX_ROWS][MAX_COLS];
static Stream streams[MAX_COLS];
static unsigned int rng_state = 0x5EED1234u;
static const char glyphs[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:;,.\"'`^~!@#$%&*+-=<>?/\\[]{}|";
static const char *normal[8] = {"\033[31m", "\033[32m", "\033[33m", "\033[34m", "\033[35m", "\033[36m", "\033[37m", "\033[30m"};
static const char *bold[8] = {"\033[1;31m", "\033[1;32m", "\033[1;33m", "\033[1;34m", "\033[1;35m", "\033[1;36m", "\033[1;37m", "\033[1;30m"};
static const char *bright[8] = {"\033[1;91m", "\033[1;92m", "\033[1;93m", "\033[1;94m", "\033[1;95m", "\033[1;96m", "\033[1;97m", "\033[1;90m"};
static unsigned int rnd(void) {
    unsigned int x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rng_state = x;
}
static int randn(int n) { return n > 1 ? (int)(rnd() % (unsigned int)n) : 0; }
static char random_glyph(void) { return glyphs[randn((int)sizeof(glyphs) - 1)]; }
static int parse_delay(const char *s, int *out) {
    int n = 0;
    if (!s || !*s) return 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return 0;
        n = n * 10 + *s - '0';
        if (n > 9) return 0;
    }
    *out = n;
    return 1;
}
static int parse_color(const char *s) {
    static const char *names[] = {"red", "green", "yellow", "blue", "magenta", "cyan", "white", "black"};
    for (int i = 0; i < 8; i++)
        if (!strcmp(s, names[i])) return i;
    return -1;
}
static void emit(char *out, int *n, const char *s) {
    while (*s) out[(*n)++] = *s++;
}
static void emit_num(char *out, int *n, unsigned int v) {
    char tmp[12];
    int i = 0;
    do {
        tmp[i++] = '0' + v % 10;
        v /= 10;
    } while (v);
    while (i) out[(*n)++] = tmp[--i];
}
static void init_streams(int w, int h, int async) {
    int span = h / 2;
    if (span < 4) span = 4;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) cells[y][x] = (Cell){' ', 0};
    for (int x = 0; x < w; x++) {
        Stream *s = &streams[x];
        s->len = 4 + randn(span);
        s->head = randn(h);
        s->period = 1 + randn(4);
        s->wait = async ? randn(s->period) : 0;
        for (int y = s->head - s->len + 1; y <= s->head; y++) {
            if (y < 0) continue;
            cells[y][x] = (Cell){random_glyph(), (unsigned char)(randn(4) == 0)};
        }
    }
}
static void advance(int w, int h, int async) {
    for (int x = 0; x < w; x++) {
        Stream *s = &streams[x];
        if (async && s->wait) {
            s->wait--;
            continue;
        }
        s->head++;
        if (s->head >= 0 && s->head < h) cells[s->head][x] = (Cell){random_glyph(), (unsigned char)(randn(4) == 0)};
        int tail = s->head - s->len;
        if (tail >= 0 && tail < h) cells[tail][x].ch = ' ';
        if (s->head > h + s->len) {
            s->len = 4 + randn(h / 2 > 4 ? h / 2 : 4);
            s->head = -s->len;
            s->wait = randn(32);
            s->period = 1 + randn(4);
            continue;
        }
        if (async) s->wait = s->period - 1;
        if (s->head >= 0 && s->head < h && randn(3) == 0) {
            int y = s->head - randn(s->len);
            if (y >= 0 && y < h && cells[y][x].ch != ' ') cells[y][x].ch = random_glyph();
        }
    }
}
static void render(int w, int h, int color, int rainbow, int boldmode, unsigned long frame) {
    char out[MAX_COLS * 12 + 32];
    for (int y = 0; y < h; y++) {
        int n = 0, style = -1, last_color = -1;
        out[n++] = 27;
        out[n++] = '[';
        emit_num(out, &n, (unsigned int)y + 1);
        out[n++] = ';';
        out[n++] = '1';
        out[n++] = 'H';
        for (int x = 0; x < w; x++) {
            Cell *c = &cells[y][x];
            int col = rainbow ? (x + (int)(frame >> 3)) % 7 : color;
            int next = 0;
            if (c->ch != ' ') {
                int dist = streams[x].head - y;
                if (dist == 0) next = 3;
                else if (boldmode == 2 || (boldmode == 1 && c->bold)) next = 2;
                else next = 1;
            }
            if (next != style || (next && col != last_color)) {
                if (next == 0) emit(out, &n, "\033[0m");
                else if (next == 1) emit(out, &n, normal[col]);
                else if (next == 2) emit(out, &n, bold[col]);
                else emit(out, &n, bright[col]);
                style = next;
                last_color = col;
            }
            out[n++] = c->ch;
        }
        emit(out, &n, "\033[0m");
        writeall(1, out, (usize)n);
    }
}
static void usage(const char *name) {
    printf("Usage: %s [-abBnr s] [-u delay] [-C color]\n", name);
    puts("  -a       Asynchronous streams");
    puts("  -b       Random bold characters");
    puts("  -B       All characters bold");
    puts("  -n       No bold characters");
    puts("  -r       Rainbow mode");
    puts("  -s       Screensaver mode (exit on any key)");
    puts("  -u N     Update delay: 0-9 (default 4)");
    puts("  -C color red/green/yellow/blue/magenta/cyan/white/black");
    puts("  -h       Show this help");
    puts("Keys: q quit, a async, b/B/n bold, 0-9 speed, !@#$%^&) colors");
}
int main(int argc, char **argv) {
    int async = 0, boldmode = 0, rainbow = 0, saver = 0;
    int delay = 4, color = 1, quit = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help") || !strcmp(argv[i], "-?")) {
            usage(argv[0]);
            return 0;
        } else if (!strcmp(argv[i], "-a")) async = 1;
        else if (!strcmp(argv[i], "-b")) boldmode = 1;
        else if (!strcmp(argv[i], "-B")) boldmode = 2;
        else if (!strcmp(argv[i], "-n")) boldmode = 0;
        else if (!strcmp(argv[i], "-r")) rainbow = 1;
        else if (!strcmp(argv[i], "-s")) saver = 1;
        else if (!strcmp(argv[i], "-u")) {
            if (++i >= argc || !parse_delay(argv[i], &delay)) {
                puts("matrix: invalid delay (expected 0-9)");
                return 1;
            }
        } else if (!strcmp(argv[i], "-C")) {
            if (++i >= argc || (color = parse_color(argv[i])) < 0) {
                puts("matrix: invalid color");
                return 1;
            }
        } else {
            printf("matrix: unknown option: %s\n", argv[i]);
            usage(argv[0]);
            return 1;
        }
    }
    rng_state ^= (unsigned int)clock_ms();
    rng_state ^= (unsigned int)getpid() * 0x9E3779B9u;
    rng_state ^= (unsigned int)(unsigned long)&rng_state;
    if (!rng_state) rng_state = 1;
    int w, h;
    tty_size(&w, &h);
    if (w < 1) w = 80;
    if (h < 1) h = 25;
    if (w > MAX_COLS) w = MAX_COLS;
    if (h > MAX_ROWS) h = MAX_ROWS;
    init_streams(w, h, async);
    printf("\033[?25l\033[2J\033[H");
    unsigned long frame = 0;
    while (!quit) {
        int key = pollkey();
        if (key >= 0) {
            if (saver || key == 'q' || key == 3) break;
            if (key == 'a') {
                async = !async;
                for (int x = 0; x < w; x++) streams[x].wait = async ? randn(streams[x].period) : 0;
            } else if (key == 'b') boldmode = boldmode == 1 ? 0 : 1;
            else if (key == 'B') boldmode = 2;
            else if (key == 'n') boldmode = 0;
            else if (key >= '0' && key <= '9') delay = key - '0';
            else if (key == '!') {
                color = 0;
                rainbow = 0;
            } else if (key == '@') {
                color = 1;
                rainbow = 0;
            } else if (key == '#') {
                color = 2;
                rainbow = 0;
            } else if (key == '$') {
                color = 3;
                rainbow = 0;
            } else if (key == '%') {
                color = 4;
                rainbow = 0;
            } else if (key == '^') {
                color = 5;
                rainbow = 0;
            } else if (key == '&') {
                color = 6;
                rainbow = 0;
            } else if (key == ')') {
                color = 7;
                rainbow = 0;
            }
        }
        int nw, nh;
        tty_size(&nw, &nh);
        if (nw < 1) nw = 80;
        if (nh < 1) nh = 25;
        if (nw > MAX_COLS) nw = MAX_COLS;
        if (nh > MAX_ROWS) nh = MAX_ROWS;
        if (nw != w || nh != h) {
            w = nw;
            h = nh;
            init_streams(w, h, async);
            printf("\033[2J");
        }
        advance(w, h, async);
        render(w, h, color, rainbow, boldmode, frame++);
        k->sleep_ns((u64)(10 + delay * 10) * 1000000ULL);
    }
    printf("\033[0m\033[?25h\033[2J\033[H");
    return 0;
}