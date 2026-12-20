#include "ulib.h"
/* edit FILE -- small full-screen editor.  Arrows/Home/End/PgUp/PgDn move, Del/Backspace delete, Tab
 * = 4 spaces. Ctrl-S save   Ctrl-Q quit (twice if unsaved)   Ctrl-F find next   Ctrl-K cut line
 * Ctrl-U paste line   Ctrl-G goto line */
struct line {
    char *s;
    int len, cap;
};
static struct line *L;
static int nl, capl;
static int cy, cx, ty, tx, dirty, W = 80, H = 24, want_x;
static char fname[128], msg[80], clip[256];
static int clipn;

static void ensure_lines(int n) {
    if (n <= capl) return;
    int nc = capl ? capl * 2 : 64;
    while (nc < n) nc *= 2;
    L = realloc(L, nc * sizeof *L);
    for (int i = capl; i < nc; i++) {
        L[i].s = 0;
        L[i].len = L[i].cap = 0;
    }
    capl = nc;
}
static void line_set(struct line *l, const char *s, int n) {
    if (n + 1 > l->cap) {
        l->cap = n + 32;
        l->s = realloc(l->s, l->cap);
    }
    memcpy(l->s, s, n);
    l->len = n;
    l->s[n] = 0;
}
static void line_ins(struct line *l, int at, char c) {
    if (l->len + 2 > l->cap) {
        l->cap = l->cap ? l->cap * 2 : 32;
        l->s = realloc(l->s, l->cap);
    }
    for (int i = l->len; i >= at; i--) l->s[i + 1] = l->s[i];
    l->s[at] = c;
    l->len++;
}
static void new_line_at(int at, const char *s, int n) {
    ensure_lines(nl + 1);
    for (int i = nl; i > at; i--) L[i] = L[i - 1];
    L[at].s = 0;
    L[at].len = L[at].cap = 0;
    line_set(&L[at], s, n);
    nl++;
}
static void del_line(int at) {
    free(L[at].s);
    for (int i = at; i < nl - 1; i++) L[i] = L[i + 1];
    nl--;
    L[nl].s = 0;
    L[nl].len = L[nl].cap = 0;
    if (nl == 0) new_line_at(0, "", 0);
}
static void load(const char *f) {
    usize n = 0;
    char *b = slurp(f, &n);
    if (!b) {
        new_line_at(0, "", 0);
        return;
    }
    char *p = b, *l;
    while ((l = nextline(&p))) new_line_at(nl, l, (int)strlen(l));
    if (!nl) new_line_at(0, "", 0);
    free(b);
}
static int save(void) {
    int fd = open(fname, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return fd;
    long bytes = 0;
    for (int i = 0; i < nl; i++) {
        if (write(fd, L[i].s, L[i].len) < 0 || write(fd, "\n", 1) < 0) {
            close(fd);
            return -5;
        }
        bytes += L[i].len + 1;
    }
    int cr = close(fd);
    if (cr < 0) return cr;
    dirty = 0;
    return (int)bytes;
}
static void say(const char *m) {
    int i = 0;
    while (m[i] && i < 78) {
        msg[i] = m[i];
        i++;
    }
    msg[i] = 0;
}
static void render(void) {
    tty_size(&W, &H);
    int rows = H - 1;
    if (cy < ty) ty = cy;
    if (cy >= ty + rows) ty = cy - rows + 1;
    int vcx = 0;
    for (int i = 0; i < cx && i < L[cy].len; i++) vcx++;
    if (vcx < tx) tx = vcx;
    if (vcx >= tx + W) tx = vcx - W + 1;
    printf(ESC "[?25l" ESC "[H");
    for (int r = 0; r < rows; r++) {
        int li = ty + r;
        if (li < nl) {
            struct line *l = &L[li];
            for (int c = tx; c < l->len && c < tx + W; c++) putchar(l->s[c] < 32 ? '?' : l->s[c]);
        } else printf(ESC "[34m~" ESC "[0m");
        printf(ESC "[K\n");
    }
    char st[160];
    int n = 0;
    const char *p = fname[0] ? fname : "[new]";
    while (*p && n < 40) st[n++] = *p++;
    if (dirty) {
        st[n++] = ' ';
        st[n++] = '[';
        st[n++] = '+';
        st[n++] = ']';
    }
    st[n] = 0;
    printf(ESC "[7m %s  Ln %d/%d Col %d  %s%s" ESC "[K" ESC "[0m", st, cy + 1, nl, cx + 1,
           msg[0] ? "| " : "^S save ^Q quit ^F find ^K/^U cut/paste", msg);
    printf(ESC "[%d;%dH" ESC "[?25h", cy - ty + 1, cx - tx + 1);
}
static int getkey_rs(void) {
    int w0 = W, h0 = H;
    for (;;) {
        int key = pollkey();
        if (key >= 0) return key;
        int w, h;
        tty_size(&w, &h);
        if (w != w0 || h != h0) return -2;
        nanosleep(MSEC(15), 0);
    }
}
static int prompt_line(const char *q, char *out, int max) {
    int n = 0;
    out[0] = 0;
    for (;;) {
        printf(ESC "[%d;1H" ESC "[7m %s%s" ESC "[K" ESC "[0m", H, q, out);
        int key = getkey_rs();
        if (key == -2) {
            tty_size(&W, &H);
            continue;
        }
        if (key == '\n') return n;
        if (key == 27 || key == 3) return -1;
        if (key == '\b' && n) out[--n] = 0;
        else if (key >= 32 && key < 127 && n < max - 1) {
            out[n++] = (char)key;
            out[n] = 0;
        }
    }
}
static void clamp_x(void) {
    if (cx > L[cy].len) cx = L[cy].len;
}
static int quit_armed;
int main(int argc, char **argv) {
    if (argc > 1) {
        int i = 0;
        while (argv[1][i] && i < 127) {
            fname[i] = argv[1][i];
            i++;
        }
        fname[i] = 0;
        load(fname);
    } else new_line_at(0, "", 0);
    if (fname[0]) {
        struct kstat st;
        if (stat(fname, &st) < 0) say("new file");
    }
    printf(CLS);
    for (;;) {
        clamp_x();
        render();
        int key = getkey_rs();
        if (key == -2) {
            printf(CLS);
            continue;
        }
        if (key != 17) quit_armed = 0;
        msg[0] = 0;
        struct line *l = &L[cy];
        switch (key) {
        case KEY_UP:
            if (cy > 0) {
                cy--;
                cx = want_x > L[cy].len ? L[cy].len : want_x;
            }
            continue;
        case KEY_DOWN:
            if (cy < nl - 1) {
                cy++;
                cx = want_x > L[cy].len ? L[cy].len : want_x;
            }
            continue;
        case KEY_LEFT:
            if (cx > 0) cx--;
            else if (cy > 0) {
                cy--;
                cx = L[cy].len;
            }
            want_x = cx;
            continue;
        case KEY_RIGHT:
            if (cx < l->len) cx++;
            else if (cy < nl - 1) {
                cy++;
                cx = 0;
            }
            want_x = cx;
            continue;
        case KEY_HOME: cx = want_x = 0; continue;
        case KEY_END: cx = want_x = l->len; continue;
        case KEY_PGUP:
            cy -= H - 2;
            if (cy < 0) cy = 0;
            continue;
        case KEY_PGDN:
            cy += H - 2;
            if (cy >= nl) cy = nl - 1;
            continue;
        case KEY_DEL:
            if (cx < l->len) {
                for (int i = cx; i < l->len; i++) l->s[i] = l->s[i + 1];
                l->len--;
                dirty = 1;
            } else if (cy < nl - 1) {
                struct line *nx = &L[cy + 1];
                for (int i = 0; i < nx->len; i++) line_ins(l, l->len, nx->s[i]);
                del_line(cy + 1);
                dirty = 1;
            }
            continue;
        case '\b':
            if (cx > 0) {
                for (int i = cx - 1; i < l->len; i++) l->s[i] = l->s[i + 1];
                l->len--;
                cx--;
                dirty = 1;
            } else if (cy > 0) {
                struct line *pv = &L[cy - 1];
                int at = pv->len;
                for (int i = 0; i < l->len; i++) line_ins(pv, pv->len, l->s[i]);
                del_line(cy);
                cy--;
                cx = at;
                dirty = 1;
            }
            want_x = cx;
            continue;
        case '\n': {
            new_line_at(cy + 1, l->s + cx, l->len - cx);
            l = &L[cy];
            l->len = cx;
            l->s[cx] = 0;
            cy++;
            cx = want_x = 0;
            dirty = 1;
            continue;
        }
        case '\t':
            for (int i = 0; i < 4; i++) {
                line_ins(l, cx, ' ');
                cx++;
            }
            dirty = 1;
            want_x = cx;
            continue;
        case 19: {
            int r = save();
            if (r < 0) say("save failed");
            else say("saved");
            continue;
        }
        case 17:
            if (dirty && !quit_armed) {
                say("unsaved changes! Ctrl-Q again to discard");
                quit_armed = 1;
                continue;
            }
            goto done;
        case 11: {
            clipn = l->len < 255 ? l->len : 255;
            memcpy(clip, l->s, clipn);
            clip[clipn] = 0;
            del_line(cy);
            if (cy >= nl) cy = nl - 1;
            cx = want_x = 0;
            dirty = 1;
            say("line cut");
            continue;
        }
        case 21:
            new_line_at(cy, clip, clipn);
            cx = want_x = 0;
            dirty = 1;
            continue;
        case 6: {
            char q[64];
            if (prompt_line("find: ", q, sizeof q) <= 0) continue;
            for (int k2 = 0; k2 < nl; k2++) {
                int li = (cy + k2) % nl;
                const char *from = L[li].s + (k2 == 0 ? (cx + 1 <= L[li].len ? cx + 1 : L[li].len) : 0);
                const char *f = strstr(from, q);
                if (f) {
                    cy = li;
                    cx = want_x = (int)(f - L[li].s);
                    say("found");
                    goto found;
                }
            }
            say("not found");
        found:
            continue;
        }
        case 7: {
            char q[16];
            if (prompt_line("goto line: ", q, sizeof q) > 0) {
                int n = atoi(q);
                if (n < 1) n = 1;
                if (n > nl) n = nl;
                cy = n - 1;
                cx = want_x = 0;
            }
            continue;
        }
        default:
            if (key >= 32 && key < 127) {
                line_ins(l, cx, (char)key);
                cx++;
                want_x = cx;
                dirty = 1;
            }
        }
    }
done:
    printf(ESC "[0m" CLS);
    for (int i = 0; i < nl; i++) free(L[i].s);
    free(L);
    return 0;
}
