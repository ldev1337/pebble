#include "ulib.h"
#define TW 80
#define TH 48
#define TROWS 24
#define MIX_SHIFT 19
typedef struct {
    u16 f, s;
    u8 n;
} Cell;
typedef struct {
    i8 dx, dy;
} MV;
struct input {
    int fd, error;
    usize pos, len;
    u8 buf[4096];
};
static Cell st_cells[32768], sp_cells[2048], run_cells[1024], intra_cells[2048];
static Cell cells32[64], cells16[128], flagcell, intra_cell, mv_eq_cells[4];
static Cell mvx_z_cells[2], mvy_z_cells[2], mvx_sign_cell, mvy_sign_cell;
static Cell mvx_mag_cells[64], mvy_mag_cells[64];
static i16 stretch_lut[4096];
static u16 squash_lut[4097];
#include "bad.h"
static i32 mix_w[16][3];
static u32 ar_lo = 0, ar_hi = 0xffffffffu, ar_code = 0;
static struct input bitin;
static u8 render_pix[TH][TW];
static char render_out[4 + TROWS * (TW + 8)];
static int W, H, sb_cols, sb_rows, mb_cols, mb_rows;
static int get_byte(void) {
    if (bitin.pos == bitin.len) {
        long n = read(bitin.fd, bitin.buf, sizeof bitin.buf);
        if (n < 0) {
            bitin.error = (int)n;
            return 0;
        }
        if (!n) return 0;
        bitin.pos = 0;
        bitin.len = (usize)n;
    }
    return bitin.buf[bitin.pos++];
}
static int read_exact(int fd, u8 *p, usize n) {
    usize done = 0;
    while (done < n) {
        long r = read(fd, p + done, n - done);
        if (r < 0) return (int)r;
        if (!r) return 0;
        done += (usize)r;
    }
    return 1;
}
static u16 rd16(const u8 *p) { return (u16)((u16)p[0] | ((u16)p[1] << 8)); }
static u32 rd32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static void dec_init(void) { ar_code = ((u32)get_byte() << 24) | ((u32)get_byte() << 16) | ((u32)get_byte() << 8) | (u32)get_byte(); }
static inline int dec_bit_prob(u32 p) {
    u32 mid = ar_lo + (u32)(((u64)(ar_hi - ar_lo) * p) >> 16);
    int bit;
    if (ar_code <= mid) {
        bit = 1;
        ar_hi = mid;
    } else {
        bit = 0;
        ar_lo = mid + 1;
    }
    while (((ar_lo ^ ar_hi) & 0xff000000u) == 0) {
        ar_lo <<= 8;
        ar_hi = (ar_hi << 8) | 255u;
        ar_code = (ar_code << 8) | (u32)get_byte();
    }
    return bit;
}
static inline u32 cell_p(const Cell *c) {
    u32 p = ((u32)c->f + c->s + 1) >> 1;
    if (p < 2) p = 2;
    if (p > 65534) p = 65534;
    return p;
}
static inline void cell_update(Cell *c, int bit) {
    if (c->n < 16) {
        i32 d = (i32)c->n + 2;
        if (bit) {
            i32 diff = 65536 - (i32)c->f;
            c->f = (u16)(c->f + (diff + (d >> 1)) / d);
        } else {
            i32 diff = (i32)c->f;
            c->f = (u16)(c->f - (diff + (d >> 1)) / d);
        }
        c->s = c->f;
        c->n++;
    } else if (bit) {
        c->f += (65535 - c->f + 15) >> 4;
        c->s += (65535 - c->s + 127) >> 7;
    } else {
        c->f -= (c->f + 15) >> 4;
        c->s -= (c->s + 127) >> 7;
    }
}
static inline int dec_bit(Cell *c) {
    int b = dec_bit_prob(cell_p(c));
    cell_update(c, b);
    return b;
}
static void init_tables(void) {
    int v = -2307;
    stretch_lut[0] = (i16)v;
    v += 282;
    stretch_lut[1] = (i16)v;
    for (int i = 2; i < 4095; i++) {
        v += bad4_stretch_delta[i - 2];
        stretch_lut[i] = (i16)v;
    }
    v += 282;
    stretch_lut[4095] = (i16)v;
    v = 22;
    squash_lut[0] = (u16)v;
    for (int i = 1; i <= 4096; i++) {
        v += bad4_squash_delta[i - 1];
        squash_lut[i] = (u16)v;
    }
}
static void reset_cell(Cell *c) {
    c->f = 32768;
    c->s = 32768;
    c->n = 0;
}
static void reset_models(void) {
    for (int i = 0; i < 32768; i++) reset_cell(&st_cells[i]);
    for (int i = 0; i < 2048; i++) {
        reset_cell(&sp_cells[i]);
        reset_cell(&intra_cells[i]);
    }
    for (int i = 0; i < 1024; i++) reset_cell(&run_cells[i]);
    for (int i = 0; i < 64; i++) reset_cell(&cells32[i]);
    for (int i = 0; i < 128; i++) reset_cell(&cells16[i]);
    for (int i = 0; i < 4; i++) reset_cell(&mv_eq_cells[i]);
    for (int i = 0; i < 2; i++) {
        reset_cell(&mvx_z_cells[i]);
        reset_cell(&mvy_z_cells[i]);
    }
    for (int i = 0; i < 64; i++) {
        reset_cell(&mvx_mag_cells[i]);
        reset_cell(&mvy_mag_cells[i]);
    }
    reset_cell(&flagcell);
    reset_cell(&intra_cell);
    reset_cell(&mvx_sign_cell);
    reset_cell(&mvy_sign_cell);
    for (int i = 0; i < 16; i++) {
        mix_w[i][0] = 2458;
        mix_w[i][1] = 1229;
        mix_w[i][2] = 819;
    }
}
static inline int G_cur(const u8 *b, int x, int y) {
    if (x < 0 || y < 0 || x >= W || y >= H) return 0;
    return b[(usize)y * W + x];
}
static inline int G_ref(const u8 *b, int x, int y) {
    if (x < 0) x = 0;
    else if (x >= W) x = W - 1;
    if (y < 0) y = 0;
    else if (y >= H) y = H - 1;
    return b[(usize)y * W + x];
}
static inline int context_intra(const u8 *c, int x, int y, int r) {
    int raw = G_cur(c, x - 2, y) | (G_cur(c, x - 3, y) << 1) | (G_cur(c, x - 2, y - 1) << 2) | (G_cur(c, x - 1, y - 1) << 3) | (G_cur(c, x, y - 1) << 4) | (G_cur(c, x + 1, y - 1) << 5) | (G_cur(c, x + 2, y - 1) << 6) | (G_cur(c, x - 1, y - 2) << 7) |
              (G_cur(c, x, y - 2) << 8) | (G_cur(c, x + 1, y - 2) << 9) | (G_cur(c, x, y - 3) << 10);
    return raw ^ (r ? 0x7ff : 0);
}
static inline int context_st(const u8 *c, const u8 *p1, int x, int y, int dx, int dy, int r) {
    int sx = x - dx, sy = y - dy;
    int raw = G_cur(c, x - 1, y) | (G_cur(c, x - 2, y) << 1) | (G_cur(c, x, y - 1) << 2) | (G_cur(c, x - 1, y - 1) << 3) | (G_cur(c, x + 1, y - 1) << 4) | (G_cur(c, x, y - 2) << 5) | (G_ref(p1, sx - 1, sy) << 6) | (G_ref(p1, sx + 1, sy) << 7) |
              (G_ref(p1, sx, sy - 1) << 8) | (G_ref(p1, sx, sy + 1) << 9) | (G_ref(p1, sx - 1, sy - 1) << 10) | (G_ref(p1, sx + 1, sy - 1) << 11) | (G_ref(p1, sx - 1, sy + 1) << 12) | (G_ref(p1, sx + 1, sy + 1) << 13) | (G_cur(c, x + 2, y - 1) << 14);
    return raw ^ (r ? 0x7fff : 0);
}
static inline int h_run_bucket(const u8 *c, int x, int y) {
    if (x <= 0) return 0;
    u8 v = c[(usize)y * W + x - 1];
    int len = 1;
    while (len < 7 && x - 1 - len >= 0 && c[(usize)y * W + x - 1 - len] == v) len++;
    return len;
}
static inline int v_run_bucket(const u8 *c, int x, int y) {
    if (y <= 0) return 0;
    u8 v = c[(usize)(y - 1) * W + x];
    int len = 1;
    while (len < 7 && y - 1 - len >= 0 && c[(usize)(y - 1 - len) * W + x] == v) len++;
    return len;
}
static inline int decode_pixel_mixed(u8 *cur, const u8 *p1, int x, int y, int dx, int dy) {
    int r = G_ref(p1, x - dx, y - dy);
    int st_c = context_st(cur, p1, x, y, dx, dy, r);
    u32 p_st = cell_p(&st_cells[st_c]);
    int r_sp = (x > 0) ? G_cur(cur, x - 1, y) : G_cur(cur, x, y - 1);
    int sp_c = context_intra(cur, x, y, r_sp);
    u32 p_sp_raw = cell_p(&sp_cells[sp_c]);
    u32 p_sp = (r == r_sp) ? p_sp_raw : (65536u - p_sp_raw);
    int hrun = h_run_bucket(cur, x, y), vrun = v_run_bucket(cur, x, y);
    int m_l = (G_cur(cur, x - 1, y) == G_ref(p1, x - 1 - dx, y - dy));
    int m_t = (G_cur(cur, x, y - 1) == G_ref(p1, x - dx, y - 1 - dy));
    int m_tl = (G_cur(cur, x - 1, y - 1) == G_ref(p1, x - 1 - dx, y - 1 - dy));
    int agr = (r == G_cur(cur, x - 1, y));
    int run_c = hrun | (vrun << 3) | (m_l << 6) | (m_t << 7) | (m_tl << 8) | (agr << 9);
    u32 p_run = cell_p(&run_cells[run_c]);
    int mctx = m_l | (m_t << 1) | (agr << 2) | ((dx != 0 || dy != 0) << 3);
    i32 *w = mix_w[mctx];
    i32 l1 = stretch_lut[p_st >> 4], l2 = stretch_lut[p_sp >> 4], l3 = stretch_lut[p_run >> 4];
    i32 sum = (i32)(((i64)w[0] * l1 + (i64)w[1] * l2 + (i64)w[2] * l3 + 2048) >> 12);
    if (sum < -2048) sum = -2048;
    if (sum > 2048) sum = 2048;
    u32 pmix = squash_lut[sum + 2048];
    int diff = dec_bit_prob(pmix);
    cell_update(&st_cells[st_c], diff);
    cell_update(&sp_cells[sp_c], diff ^ r ^ r_sp);
    cell_update(&run_cells[run_c], diff);
    i32 err = (diff << 16) - (i32)pmix;
    w[0] += (i32)(((i64)err * l1) >> MIX_SHIFT);
    w[1] += (i32)(((i64)err * l2) >> MIX_SHIFT);
    w[2] += (i32)(((i64)err * l3) >> MIX_SHIFT);
    for (int i = 0; i < 3; i++) {
        if (w[i] < -4096) w[i] = -4096;
        if (w[i] > 16384) w[i] = 16384;
    }
    int bit = diff ^ r;
    cur[(usize)y * W + x] = (u8)bit;
    return bit;
}
static inline int med3(int a, int b, int c) {
    if (a > b) {
        int t = a;
        a = b;
        b = t;
    }
    if (b > c) b = c;
    if (a > b) b = a;
    return b;
}
static inline MV predict_mv(const MV *cur_mv, int mbx, int mby) {
    MV l = (mbx > 0) ? cur_mv[mby * mb_cols + mbx - 1] : (MV){0, 0};
    MV t = (mby > 0) ? cur_mv[(mby - 1) * mb_cols + mbx] : (MV){0, 0};
    MV tr = {0, 0};
    if (mby > 0) {
        if (mbx + 1 < mb_cols) tr = cur_mv[(mby - 1) * mb_cols + mbx + 1];
        else if (mbx > 0) tr = cur_mv[(mby - 1) * mb_cols + mbx - 1];
    }
    MV p;
    p.dx = (i8)med3(l.dx, t.dx, tr.dx);
    p.dy = (i8)med3(l.dy, t.dy, tr.dy);
    return p;
}
static int decode_mv_res(Cell *z_cell, Cell *sign_cell, Cell mag_cells[64]) {
    if (dec_bit(z_cell)) return 0;
    int sign = dec_bit(sign_cell), mag = 0, ctx = 1;
    for (int b = 5; b >= 0; b--) {
        int bit = dec_bit(&mag_cells[ctx]);
        mag |= bit << b;
        ctx = (ctx << 1) | bit;
    }
    return sign ? -(mag + 1) : (mag + 1);
}
static inline int rect_uniform(const u8 *b, int x0, int y0, int x1, int y1) {
    u8 v = b[(usize)y0 * W + x0];
    for (int y = y0; y < y1; y++) {
        const u8 *row = b + (usize)y * W + x0;
        for (int x = 0; x < x1 - x0; x++)
            if (row[x] != v) return 0;
    }
    return 1;
}
static inline int ctx32(const u8 *u32, const u8 *pu32, const u8 *p1, int mbx, int mby) {
    int l = mbx > 0 ? u32[mby * mb_cols + mbx - 1] : 1, t = mby > 0 ? u32[(mby - 1) * mb_cols + mbx] : 1, tl = (mbx > 0 && mby > 0) ? u32[(mby - 1) * mb_cols + mbx - 1] : 1, tr = (mbx + 1 < mb_cols && mby > 0) ? u32[(mby - 1) * mb_cols + mbx + 1] : 1,
        pv = pu32[mby * mb_cols + mbx];
    int bx = mbx << 5, by = mby << 5, ex = bx + 32 < W ? bx + 32 : W, ey = by + 32 < H ? by + 32 : H;
    return l | (t << 1) | (tl << 2) | (tr << 3) | (pv << 4) | (rect_uniform(p1, bx, by, ex, ey) << 5);
}
static inline int ctx16(const u8 *u16, const u8 *pu16, const u8 *p1_mc, int sbx, int sby) {
    int l = sbx > 0 ? u16[sby * sb_cols + sbx - 1] : 1, t = sby > 0 ? u16[(sby - 1) * sb_cols + sbx] : 1, tl = (sbx > 0 && sby > 0) ? u16[(sby - 1) * sb_cols + sbx - 1] : 1, pos = (sbx & 1) | ((sby & 1) << 1), pv = pu16[sby * sb_cols + sbx];
    int sx = sbx << 4, sy = sby << 4, ex = sx + 16 < W ? sx + 16 : W, ey = sy + 16 < H ? sy + 16 : H;
    return l | (t << 1) | (tl << 2) | (pos << 3) | (pv << 5) | (rect_uniform(p1_mc, sx, sy, ex, ey) << 6);
}
static inline int is_forced_split(const u8 *u16, int sbx, int sby, int dx, int dy) {
    if (dx != 0 || dy != 0) return 0;
    int sx = sbx & ~1, sy = sby & ~1, maxx = sx + 1 < sb_cols ? sx + 1 : sb_cols - 1, maxy = sy + 1 < sb_rows ? sy + 1 : sb_rows - 1;
    if (sbx != maxx || sby != maxy) return 0;
    for (int y = sy; y <= maxy; y++)
        for (int x = sx; x <= maxx; x++) {
            if (x == sbx && y == sby) return 1;
            if (!u16[y * sb_cols + x]) return 0;
        }
    return 1;
}
static void fill_mc_patch(u8 *p1_mc, u8 *cur, const u8 *p1, int bx, int by, int ex, int ey, int dx, int dy) {
    for (int y = by; y < ey; y++) {
        int sy = y - dy;
        if (sy < 0) sy = 0;
        else if (sy >= H) sy = H - 1;
        const u8 *srow = p1 + (usize)sy * W;
        u8 *mrow = p1_mc + (usize)y * W, *crow = cur + (usize)y * W;
        for (int x = bx; x < ex; x++) {
            int sx = x - dx;
            if (sx < 0) sx = 0;
            else if (sx >= W) sx = W - 1;
            u8 v = srow[sx];
            mrow[x] = v;
            crow[x] = v;
        }
    }
}
static void decode_subblock(u8 *cur, const u8 *p1, const u8 *p1_mc, u8 *cur_u16, const u8 *prev_u16, int sbx, int sby, int dx, int dy) {
    int sx = sbx << 4, sy = sby << 4, ex = sx + 16 < W ? sx + 16 : W, ey = sy + 16 < H ? sy + 16 : H;
    int u16;
    if (is_forced_split(cur_u16, sbx, sby, dx, dy)) u16 = 0;
    else u16 = dec_bit(&cells16[ctx16(cur_u16, prev_u16, p1_mc, sbx, sby)]);
    cur_u16[sby * sb_cols + sbx] = (u8)u16;
    if (!u16)
        for (int y = sy; y < ey; y++)
            for (int x = sx; x < ex; x++) decode_pixel_mixed(cur, p1, x, y, dx, dy);
}
static void decode_frame(u8 *cur, u8 *p1, u8 *p1_mc, u8 *cur_u32, u8 *prev_u32, u8 *cur_u16, u8 *prev_u16, MV *cur_mv, usize mb_n, usize sb_n) {
    int same = dec_bit(&flagcell);
    if (same) {
        memcpy(cur, p1, (usize)W * H);
        memset(cur_u32, 1, mb_n);
        memset(cur_u16, 1, sb_n);
        memset(cur_mv, 0, mb_n * sizeof(MV));
        return;
    }
    int intra = dec_bit(&intra_cell);
    if (intra) {
        memset(cur_u32, 0, mb_n);
        memset(cur_u16, 0, sb_n);
        memset(cur_mv, 0, mb_n * sizeof(MV));
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int r = x > 0 ? G_cur(cur, x - 1, y) : G_cur(cur, x, y - 1);
                int c = context_intra(cur, x, y, r);
                int diff = dec_bit(&intra_cells[c]);
                cur[(usize)y * W + x] = (u8)(diff ^ r);
            }
        return;
    }
    for (int mby = 0; mby < mb_rows; mby++) {
        int by = mby << 5, ey = by + 32 < H ? by + 32 : H, sby0 = mby << 1;
        for (int mbx = 0; mbx < mb_cols; mbx++) {
            int bx = mbx << 5, ex = bx + 32 < W ? bx + 32 : W;
            int u32 = dec_bit(&cells32[ctx32(cur_u32, prev_u32, p1, mbx, mby)]);
            cur_u32[mby * mb_cols + mbx] = (u8)u32;
            int sbx0 = mbx << 1;
            if (u32) {
                cur_mv[mby * mb_cols + mbx] = (MV){0, 0};
                fill_mc_patch(p1_mc, cur, p1, bx, by, ex, ey, 0, 0);
                cur_u16[sby0 * sb_cols + sbx0] = 1;
                if (sbx0 + 1 < sb_cols) cur_u16[sby0 * sb_cols + sbx0 + 1] = 1;
                if (sby0 + 1 < sb_rows) {
                    cur_u16[(sby0 + 1) * sb_cols + sbx0] = 1;
                    if (sbx0 + 1 < sb_cols) cur_u16[(sby0 + 1) * sb_cols + sbx0 + 1] = 1;
                }
            } else {
                MV pred = predict_mv(cur_mv, mbx, mby);
                int lchg = mbx > 0 ? !cur_u32[mby * mb_cols + mbx - 1] : 0, tchg = mby > 0 ? !cur_u32[(mby - 1) * mb_cols + mbx] : 0, ctx = lchg | (tchg << 1);
                int dx = pred.dx, dy = pred.dy;
                if (!dec_bit(&mv_eq_cells[ctx])) {
                    dx += decode_mv_res(&mvx_z_cells[pred.dx != 0], &mvx_sign_cell, mvx_mag_cells);
                    dy += decode_mv_res(&mvy_z_cells[pred.dy != 0], &mvy_sign_cell, mvy_mag_cells);
                }
                cur_mv[mby * mb_cols + mbx] = (MV){(i8)dx, (i8)dy};
                fill_mc_patch(p1_mc, cur, p1, bx, by, ex, ey, dx, dy);
            }
        }
        for (int mbx = 0; mbx < mb_cols; mbx++)
            if (!cur_u32[mby * mb_cols + mbx]) {
                MV mv = cur_mv[mby * mb_cols + mbx];
                int sbx = mbx << 1;
                decode_subblock(cur, p1, p1_mc, cur_u16, prev_u16, sbx, sby0, mv.dx, mv.dy);
                if (sbx + 1 < sb_cols) decode_subblock(cur, p1, p1_mc, cur_u16, prev_u16, sbx + 1, sby0, mv.dx, mv.dy);
            }
        if (sby0 + 1 < sb_rows)
            for (int mbx = 0; mbx < mb_cols; mbx++)
                if (!cur_u32[mby * mb_cols + mbx]) {
                    MV mv = cur_mv[mby * mb_cols + mbx];
                    int sbx = mbx << 1;
                    decode_subblock(cur, p1, p1_mc, cur_u16, prev_u16, sbx, sby0 + 1, mv.dx, mv.dy);
                    if (sbx + 1 < sb_cols) decode_subblock(cur, p1, p1_mc, cur_u16, prev_u16, sbx + 1, sby0 + 1, mv.dx, mv.dy);
                }
    }
}
static int sample_area(const u8 *src, int ox, int oy, int ow, int oh) {
    int x0 = ox * W / ow, x1 = ((ox + 1) * W + ow - 1) / ow, y0 = oy * H / oh, y1 = ((oy + 1) * H + oh - 1) / oh;
    u64 sum = 0;
    for (int sy = y0; sy < y1; sy++) {
        int ya = oy * H, yb = (oy + 1) * H, pa = sy * oh, pb = (sy + 1) * oh, wy = (yb < pb ? yb : pb) - (ya > pa ? ya : pa);
        for (int sx = x0; sx < x1; sx++) {
            int xa = ox * W, xb = (ox + 1) * W, qa = sx * ow, qb = (sx + 1) * ow, wx = (xb < qb ? xb : qb) - (xa > qa ? xa : qa);
            if (src[(usize)sy * W + sx]) sum += (u64)wx * wy;
        }
    }
    return sum * 2 >= (u64)W * H;
}
static u8 glyph(int code) {
    static const u8 cp437[4] = {0x20, 0xdf, 0xdc, 0xdb};
    return cp437[code & 3];
}
static long render(const u8 *src) {
    int ow, oh;
    if ((u64)W * TH > (u64)H * TW) {
        ow = TW;
        oh = (int)(((u64)H * TW + W / 2) / W);
    } else {
        oh = TH;
        ow = (int)(((u64)W * TH + H / 2) / H);
    }
    if (ow < 1) ow = 1;
    if (oh < 1) oh = 1;
    int xoff = (TW - ow) / 2, yoff = (TH - oh) / 2;
    usize n = 0;
    memset(render_pix, 0, sizeof render_pix);
    for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) render_pix[yoff + y][xoff + x] = (u8)sample_area(src, x, y, ow, oh);
    render_out[n++] = 27;
    render_out[n++] = '[';
    render_out[n++] = 'H';
    for (int y = 0; y < TROWS; y++) {
        int row = y + 1;
        render_out[n++] = 27;
        render_out[n++] = '[';
        if (row >= 10) render_out[n++] = (char)('0' + row / 10);
        render_out[n++] = (char)('0' + row % 10);
        render_out[n++] = ';';
        render_out[n++] = '1';
        render_out[n++] = 'H';
        for (int x = 0; x < TW; x++) {
            unsigned c = (render_pix[y * 2][x] ? 1u : 0u) | (render_pix[y * 2 + 1][x] ? 2u : 0u);
            render_out[n++] = (char)glyph((int)c);
        }
    }
    return writeall(1, render_out, n);
}
static void pace(struct timespec *deadline, u32 fps_milli) {
    u64 ns = 1000000000000ULL / fps_milli;
    deadline->tv_sec += (long)(ns / 1000000000ULL);
    deadline->tv_nsec += (long)(ns % 1000000000ULL);
    if (deadline->tv_nsec >= 1000000000L) {
        deadline->tv_sec++;
        deadline->tv_nsec -= 1000000000L;
    }
    u64 now = clock_ms(), sec = now / 1000;
    long nsec = (long)(now % 1000) * 1000000L;
    if ((u64)deadline->tv_sec > sec || ((u64)deadline->tv_sec == sec && deadline->tv_nsec > nsec)) {
        u64 ds = (u64)deadline->tv_sec - sec;
        long dn = deadline->tv_nsec - nsec;
        if (dn < 0) {
            ds--;
            dn += 1000000000L;
        }
        struct timespec rem = {(long)ds, dn};
        nanosleep(&rem, 0);
    }
}
int main(int argc, char **argv) {
    int fd = -1, rc = 0, screen = 0, w, h;
    u8 hdr[16];
    usize n = 0, mb_n = 0, sb_n = 0;
    u8 *cur = 0, *p1 = 0, *p1_mc = 0, *cur_u32 = 0, *prev_u32 = 0, *cur_u16 = 0, *prev_u16 = 0;
    MV *cur_mv = 0;
    struct timespec deadline;
    if (argc < 2 || argc > 3 || (argc == 3 && strcmp(argv[2], "--cp437"))) return die(2, "usage: bad4 file.bad [--cp437]\n");
    fd = open(argv[1], O_RDONLY);
    if (fd < 0) return errfile("bad4", argv[1], fd), 1;
    int hr = read_exact(fd, hdr, sizeof hdr);
    if (hr <= 0) {
        if (hr < 0) errfile("bad4", argv[1], hr);
        else die(1, "bad4: truncated header\n");
        rc = 1;
        goto done;
    }
    if (memcmp(hdr, "BAD4", 4)) {
        rc = die(1, "bad4: not a BAD4 file\n");
        goto done;
    }
    W = (int)rd16(hdr + 4);
    H = (int)rd16(hdr + 6);
    u32 fps_milli = rd32(hdr + 8), frames = rd32(hdr + 12);
    if (!W || !H || !fps_milli || !frames) {
        rc = die(1, "bad4: invalid BAD4 header\n");
        goto done;
    }
    tty_size(&w, &h);
    if (w < TW || h < TROWS) {
        printf("bad4 needs an 80x24 terminal (have %dx%d); use a full pane.\n", w, h);
        rc = 1;
        goto done;
    }
    n = (usize)W * H;
    sb_cols = (W + 15) / 16;
    sb_rows = (H + 15) / 16;
    mb_cols = (W + 31) / 32;
    mb_rows = (H + 31) / 32;
    mb_n = (usize)mb_cols * mb_rows;
    sb_n = (usize)sb_cols * sb_rows;
    cur = calloc(n, 1);
    p1 = calloc(n, 1);
    p1_mc = calloc(n, 1);
    cur_u32 = calloc(mb_n, 1);
    prev_u32 = calloc(mb_n, 1);
    cur_u16 = calloc(sb_n, 1);
    prev_u16 = calloc(sb_n, 1);
    cur_mv = calloc(mb_n, sizeof *cur_mv);
    if (!cur || !p1 || !p1_mc || !cur_u32 || !prev_u32 || !cur_u16 || !prev_u16 || !cur_mv) {
        rc = die(1, "bad4: out of memory\n");
        goto done;
    }
    init_tables();
    reset_models();
    bitin.fd = fd;
    dec_init();
    if (writeall(1, ESC "[2J" ESC "[?25l", sizeof(ESC "[2J" ESC "[?25l") - 1)) {
        rc = 1;
        goto done;
    }
    screen = 1;
    u64 now = clock_ms();
    deadline.tv_sec = (long)(now / 1000);
    deadline.tv_nsec = (long)(now % 1000) * 1000000L;
    for (u32 frame = 0; frame < frames; frame++) {
        decode_frame(cur, p1, p1_mc, cur_u32, prev_u32, cur_u16, prev_u16, cur_mv, mb_n, sb_n);
        if (bitin.error) {
            errfile("bad4", argv[1], bitin.error);
            rc = 1;
            break;
        }
        if (render(cur)) {
            rc = die(1, "bad4: terminal write failed\n");
            break;
        }
        u8 *t = p1;
        p1 = cur;
        cur = t;
        t = prev_u32;
        prev_u32 = cur_u32;
        cur_u32 = t;
        t = prev_u16;
        prev_u16 = cur_u16;
        cur_u16 = t;
        pace(&deadline, fps_milli);
    }
done:
    if (screen) writeall(1, ESC "[0m" ESC "[?25h" ESC "[24;1H\n", sizeof(ESC "[0m" ESC "[?25h" ESC "[24;1H\n") - 1);
    if (cur) free(cur);
    if (p1) free(p1);
    if (p1_mc) free(p1_mc);
    if (cur_u32) free(cur_u32);
    if (prev_u32) free(prev_u32);
    if (cur_u16) free(cur_u16);
    if (prev_u16) free(prev_u16);
    if (cur_mv) free(cur_mv);
    if (fd >= 0) close(fd);
    return rc;
}