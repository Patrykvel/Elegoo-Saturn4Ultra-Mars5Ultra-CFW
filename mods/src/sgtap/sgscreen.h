/*
 * sgscreen.h - the force view for the printer's own touch screen, pure part (no system calls, tested on the host by
 * sgscreentest.c): the data model (samples in, layer statistics and chart buckets out), the drawing into a 480 x 800 canvas, and the two
 * checks on the app's own picture (is this the print page, is the place of our button empty). Used by sgscreen.c.
 */
#include "sgscrfont.h"

#define SCR_W 480
#define SCR_H 800
#define SCR_BK_MS 50                    /* one chart bucket (min / max) */
#define SCR_NBK 2400                    /* 120 s of buckets */
#define SCR_NMK 128
#define SCR_G_MAX 30000.0

/* The app has two pages during a print: 1 = the one with the ring, which comes up by itself when nobody touches the screen, 2 = the one with the
 * symbols for settings, pause, stop. Our button takes the place of the title "Print" in the header bar of page 2, in the look of that bar.
 * Page 1 has no bar: there we draw the same one into the empty strip above the ring. The view has it too, with a large round cross at the right to
 * close it: a missed or a second tap never lands on pause and stop at the bottom. The touch areas reach below the bar. */
#define SCR_BAR 64
#define SCR_TITLE0 110
#define SCR_TITLE1 432

struct scr_bk { uint32_t no; int16_t mn, mx; };                /* no = absolute bucket number + 1, 0 = empty */
struct scr_mk { uint32_t ms; int layer; uint8_t kind; };       /* kind = phase code: 1 lift, 4 wait, 5 exposure */
struct scr_model {
    struct scr_bk bk[SCR_NBK];
    struct scr_mk mk[SCR_NMK];
    unsigned nmk;
    uint32_t last_ms, lift_ms, cycle_ms;
    int have, phase, layer, total;                             /* layer: 1-based, 0 = none yet */
    double g;                                                  /* smoothed reading now */
    double cur_min, cur_max;                                   /* the layer in progress */
    int peel_open;
    int have_layer;                                            /* the figures of a whole layer are there */
    double peel, press, peel_max;
    int peel_max_layer;
};

static void scr_reset(struct scr_model *m)
{
    memset(m, 0, sizeof *m);
}

static void scr_mark(struct scr_model *m, uint32_t ms, int kind)
{
    struct scr_mk *k = &m->mk[m->nmk++ % SCR_NMK];
    k->ms = ms;
    k->kind = (uint8_t)kind;
    k->layer = m->layer;
}

static void scr_peel_done(struct scr_model *m)
{
    if (!m->peel_open)
        return;
    m->peel_open = 0;
    m->peel = m->cur_min < 0 ? -m->cur_min : 0;
    if (m->peel > m->peel_max) {
        m->peel_max = m->peel;
        m->peel_max_layer = m->layer;
    }
    m->have_layer = 1;
    m->cur_max = 0;
}

/* one gauge reading: ms = running time, g = grams (+ = the plate is pressed, - = pull), phase code as in sglog.c, layer 0-based or -1 */
static void scr_push(struct scr_model *m, uint32_t ms, double g, int phase, int layer0)
{
    struct scr_bk *b;
    uint32_t no = ms / SCR_BK_MS + 1;
    int16_t v;
    if (!(g > -SCR_G_MAX))              /* also catches NaN */
        g = -SCR_G_MAX;
    if (g > SCR_G_MAX)
        g = SCR_G_MAX;
    if (m->have && ms < m->last_ms)
        return;
    v = (int16_t)g;
    if (phase != m->phase) {
        if (phase == 1) {               /* the vat starts to tilt: the end of this layer */
            if (m->lift_ms && ms > m->lift_ms && ms - m->lift_ms < 600000u)
                m->cycle_ms = ms - m->lift_ms;
            m->lift_ms = ms;
            m->press = m->cur_max;
            scr_mark(m, ms, 1);
        } else if (phase == 4 || phase == 5) {
            if (phase == 4) {
                scr_peel_done(m);       /* before the layer number changes: the pull belongs to the layer that was just exposed */
                m->cur_max = 0;         /* also before layer 1, where no peel ends: levelling presses the plate too */
            }
            if (layer0 >= 0)
                m->layer = layer0 + 1;
            scr_mark(m, ms, phase);
        }
        if ((phase == 6 || phase == 1) && !m->peel_open) {
            m->peel_open = 1;
            m->cur_min = 0;
        }
        m->phase = phase;
    }
    if (layer0 >= 0 && !m->peel_open)
        m->layer = layer0 + 1;
    if (m->peel_open && g < m->cur_min)
        m->cur_min = g;
    if (!(m->peel_open && phase == 1) && g > m->cur_max)
        m->cur_max = g;
    m->g = m->have ? m->g + (g - m->g) * 0.25 : g;
    m->have = 1;
    m->last_ms = ms;
    b = &m->bk[no % SCR_NBK];
    if (b->no != no) {
        b->no = no;
        b->mn = b->mx = v;
    } else {
        if (v < b->mn) b->mn = v;
        if (v > b->mx) b->mx = v;
    }
}

/* chart width in ms: about 4 layers, 24..120 s in steps of 4 s; changes only when a layer time is measured */
static uint32_t scr_span(const struct scr_model *m)
{
    uint32_t s = m->cycle_ms ? (m->cycle_ms * 4 + 3999) / 4000 * 4000 : 60000;
    return s < 24000 ? 24000 : s > 116000 ? 116000 : s;
}

/* ---- drawing ---- */

static void scr_rect(uint32_t *c, int x0, int y0, int x1, int y1, uint32_t col)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            c[y * SCR_W + x] = col;
}

static void scr_frame(uint32_t *c, int x0, int y0, int x1, int y1, uint32_t fill, uint32_t edge)
{
    scr_rect(c, x0 + 1, y0 + 1, x1 - 1, y1 - 1, fill);
    scr_rect(c, x0 + 3, y0, x1 - 3, y0 + 1, edge);
    scr_rect(c, x0 + 3, y1 - 1, x1 - 3, y1, edge);
    scr_rect(c, x0, y0 + 3, x0 + 1, y1 - 3, edge);
    scr_rect(c, x1 - 1, y0 + 3, x1, y1 - 3, edge);
}

static uint32_t scr_mix(uint32_t bg, uint32_t fg, unsigned a)   /* a = 0..15 */
{
    uint32_t r = 0xff000000u;
    for (int s = 0; s < 24; s += 8) {
        unsigned b = bg >> s & 255, f = fg >> s & 255;
        r |= ((b * (15 - a) + f * a) / 15) << s;
    }
    return r;
}

static const struct scr_glyph *scr_find(const struct scr_font *f, unsigned ch)
{
    int lo = 0, hi = f->n - 1;
    while (lo <= hi) {
        int k = (lo + hi) / 2;
        if (f->g[k].ch == ch)
            return &f->g[k];
        if (f->g[k].ch < ch) lo = k + 1; else hi = k - 1;
    }
    return NULL;
}

/* UTF-8 text (two byte letters at most); align -1 left, 0 centre, 1 right of x; y = top of the line. c = NULL: only the width */
static int scr_text(uint32_t *c, const struct scr_font *f, int x, int y, int align, uint32_t col, const char *s)
{
    int w = 0;
    if (align >= 0) {
        w = scr_text(NULL, f, 0, 0, -1, 0, s);
        x -= align ? w : w / 2;
    }
    w = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned ch = *p;
        const struct scr_glyph *g;
        if (ch >= 0xc0 && ch < 0xe0 && (p[1] & 0xc0) == 0x80)
            ch = (ch & 31) << 6 | (*++p & 63);
        if (!(g = scr_find(f, ch)) && !(g = scr_find(f, '?')))
            continue;
        if (c)
            for (int gy = 0; gy < g->h; gy++) {
                int py = y + g->y + gy;
                if (py < 0 || py >= SCR_H)
                    continue;
                for (int gx = 0; gx < g->w; gx++) {
                    int px = x + w + g->x + gx;
                    unsigned v = f->d[g->off + gy * ((g->w + 1) / 2) + gx / 2];
                    unsigned a = gx & 1 ? v & 15 : v >> 4;
                    if (a && px >= 0 && px < SCR_W)
                        c[py * SCR_W + px] = scr_mix(c[py * SCR_W + px], col, a);
                }
            }
        w += g->adv;
    }
    return w;
}

#define SC_BG   0xff000000u
#define SC_CARD 0xff1b1b1bu
#define SC_EDGE 0xff3a3a3au
#define SC_GRID 0xff2a2a2au
#define SC_ZERO 0xff5a5a5au
#define SC_TXT  0xfff2f2f2u
#define SC_DIM  0xffa0a0a0u
#define SC_LINE 0xff6cd64fu
#define SC_LAY  0xff9a9a9au
#define SC_WAIT 0xffe08a2eu
#define SC_UV   0xff4c9dffu
#define SC_BAR  0xff101010u             /* as the bar of the app */
#define SC_DIV  0xff343434u

#define SCR_CX0 54
#define SCR_CX1 466
#define SCR_CY0 206
#define SCR_CY1 500

static const char *scr_phase_name(int p, uint32_t *col)
{
    static const char *const n[] = {"", "Peel", "Retract", "Retract", "Wait", "Exposure", "Rest", "Calibration", "Probing", "Leveling", "Start",
                                    "Heating"};
    *col = p == 4 ? SC_WAIT : p == 5 ? SC_UV : SC_TXT;
    return p > 0 && p < (int)(sizeof n / sizeof n[0]) ? n[p] : "";
}

static double scr_step(double range)    /* grid step for at most 6 lines */
{
    static const double s[] = {50, 100, 200, 500, 1000, 2000, 5000, 10000};
    for (unsigned i = 0; i < sizeof s / sizeof s[0]; i++)
        if (range / s[i] <= 6.0)
            return s[i];
    return 20000;
}

static void scr_chart(uint32_t *c, const struct scr_model *m)
{
    uint32_t span = scr_span(m), t1 = m->last_ms, no1 = t1 / SCR_BK_MS + 1, nb = span / SCR_BK_MS;
    double lo = -200, hi = 200, step, sc;
    int px = -1, pmn = 0, pmx = 0, last_lx = -100;
    uint32_t pi = 0;
    char b[24];
    for (uint32_t i = 0; i < nb && i < no1; i++) {
        const struct scr_bk *k = &m->bk[(no1 - i) % SCR_NBK];
        if (k->no != no1 - i)
            continue;
        if (k->mn < lo) lo = k->mn;
        if (k->mx > hi) hi = k->mx;
    }
    step = scr_step((hi - lo) * 1.1);
    lo = -step * (int)(-lo * 1.05 / step + 0.999);
    hi = step * (int)(hi * 1.05 / step + 0.999);
    sc = (SCR_CY1 - SCR_CY0) / (hi - lo);
#define SY(g) (SCR_CY1 - (int)(((g) - lo) * sc + 0.5))
#define SX(ms) (SCR_CX1 - 2 - (int)((uint64_t)(t1 - (ms)) * (SCR_CX1 - SCR_CX0 - 2) / span))
    for (double g = lo; g <= hi + 1; g += step) {
        int y = SY(g), mg = (int)(g < 0 ? -g : g), zero = mg < 1;
        scr_rect(c, SCR_CX0, y, SCR_CX1, y + 1, zero ? SC_ZERO : SC_GRID);
        if (step >= 1000 || zero)
            snprintf(b, sizeof b, "%s%d", g < 0 && !zero ? "-" : "", mg / 1000);
        else if (step >= 100)
            snprintf(b, sizeof b, "%s%d.%d", g < 0 ? "-" : "", mg / 1000, mg % 1000 / 100);
        else
            snprintf(b, sizeof b, "%s%d.%02d", g < 0 ? "-" : "", mg / 1000, mg % 1000 / 10);
        scr_text(c, &scr_f_s, SCR_CX0 - 7, y - 12, 1, SC_DIM, b);
    }
    for (unsigned i = m->nmk > SCR_NMK ? m->nmk - SCR_NMK : 0; i < m->nmk; i++) {
        const struct scr_mk *k = &m->mk[i % SCR_NMK];
        int x;
        if (k->ms > t1 || t1 - k->ms >= span)
            continue;
        x = SX(k->ms);
        if (k->kind == 1) {
            scr_rect(c, x, SCR_CY0, x + 2, SCR_CY1, SC_LAY);
        } else {
            for (int y = SCR_CY0; y < SCR_CY1; y += 9)
                scr_rect(c, x, y, x + 1, y + 5 < SCR_CY1 ? y + 5 : SCR_CY1, k->kind == 4 ? SC_WAIT : SC_UV);
            if (k->kind == 5 && k->layer > 0) {         /* the layer number under its exposure */
                int w;
                snprintf(b, sizeof b, "%d", k->layer);
                w = scr_text(NULL, &scr_f_s, 0, 0, -1, 0, b);
                if (x - w / 2 > last_lx + 6 && x - w / 2 >= SCR_CX0 && x + w / 2 < SCR_CX1) {
                    scr_text(c, &scr_f_s, x, SCR_CY1 + 5, 0, SC_DIM, b);
                    last_lx = x + w / 2;
                }
            }
        }
    }
    for (uint32_t i = nb; i-- > 0;) {   /* oldest first */
        const struct scr_bk *k;
        int x, y0, y1;
        if (i >= no1)
            continue;
        k = &m->bk[(no1 - i) % SCR_NBK];
        if (k->no != no1 - i)
            continue;
        x = SCR_CX1 - 2 - (int)((uint64_t)i * SCR_BK_MS * (SCR_CX1 - SCR_CX0 - 2) / span);
        y0 = SY(k->mx);
        y1 = SY(k->mn);
        if (px >= 0 && pi - i > 500 / SCR_BK_MS) {
            px = -1;                    /* no readings for more than 0.5 s: a gap, no line across */
        } else if (px >= 0) {
            int a = y0, z = y1;
            if (pmx < y0 && pmn < y0) a = pmn;      /* join up with the bucket before */
            if (pmn > y1 && pmx > y1) z = pmx;
            for (int xx = px + 1; xx < x; xx++) {
                int ya = pmx + (y0 - pmx) * (xx - px) / (x - px), yb = pmn + (y1 - pmn) * (xx - px) / (x - px);
                scr_rect(c, xx, ya, xx + 1, yb + 2, SC_LINE);
            }
            scr_rect(c, x, a, x + 2, z + 2, SC_LINE);
        }
        if (px < 0)
            scr_rect(c, x, y0, x + 2, y1 + 2, SC_LINE);
        px = x;
        pi = i;
        pmx = y0;
        pmn = y1;
    }
#undef SY
#undef SX
}

static void scr_tile(uint32_t *c, int x, int y, const char *label, const char *val, const char *note)
{
    int w;
    scr_frame(c, x, y, x + 218, y + 84, SC_CARD, SC_EDGE);
    scr_text(c, &scr_f_s, x + 14, y + 9, -1, SC_DIM, label);
    w = scr_text(c, &scr_f_m, x + 14, y + 38, -1, SC_TXT, val);
    if (note[0])
        scr_text(c, &scr_f_s, x + 14 + w + 10, y + 46, -1, SC_DIM, note);
}

static void scr_grams(char *b, size_t n, int have, double g)
{
    if (have)
        snprintf(b, n, "%d g", (int)(g < 0 ? g - 0.5 : g + 0.5));
    else
        snprintf(b, n, "-");
}

/* a thin line through points, with soft edges */
static void scr_path(uint32_t *c, int x, int y, const int8_t (*p)[2], int n, uint32_t col)
{
    for (int py = -16; py <= 24; py++)
        for (int px = -4; px <= 48; px++) {
            float best = 9;
            int a;
            for (int i = 0; i + 1 < n; i++) {
                float dx = p[i + 1][0] - p[i][0], dy = p[i + 1][1] - p[i][1], ex = px - p[i][0], ey = py - p[i][1];
                float t = (ex * dx + ey * dy) / (dx * dx + dy * dy), q;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                ex -= t * dx;
                ey -= t * dy;
                q = ex * ex + ey * ey;
                if (q < best) best = q;
            }
            /* 1.4 pixels to each side: full up to 1, gone at 2 (squares, no root needed) */
            a = best <= 1 ? 15 : best >= 4 ? 0 : (int)((4 - best) * 5);
            if (a)
                c[(y + py) * SCR_W + x + px] = scr_mix(c[(y + py) * SCR_W + x + px], col, (unsigned)a);
        }
}

/* the bar with our button: which = 1 page with the ring, 2 page with the symbols (only the place of the title), 3 page with the ring, dimmed */
static void scr_button(uint32_t *c, int which)
{
    static const int8_t pulse[][2] = {{0, 0}, {9, 0}, {14, -13}, {21, 13}, {26, 0}, {36, 0}};
    const char *s = "Force chart";
    int w = scr_text(NULL, &scr_f_b, 0, 0, -1, 0, s), x = (SCR_TITLE0 + SCR_TITLE1 - w - 50) / 2;
    if (which == 2)
        scr_rect(c, SCR_TITLE0, 0, SCR_TITLE1, SCR_BAR, SC_BAR);
    else
        scr_rect(c, 0, 0, SCR_W, SCR_BAR, SC_BAR);
    scr_rect(c, SCR_TITLE0, 14, SCR_TITLE0 + 1, 50, SC_DIV);
    scr_rect(c, SCR_TITLE1 - 1, 14, SCR_TITLE1, 50, SC_DIV);
    scr_path(c, x, 32, pulse, 6, SC_LINE);
    scr_text(c, &scr_f_b, x + 50, 15, -1, SC_TXT, s);
    if (which == 3)
        for (int i = 0; i < SCR_W * SCR_BAR; i++)
            c[i] = scr_mix(0xff000000u, c[i], 9);           /* 9 of 15 = 60 % */
}

/* a round cross, middle at (x, y) */
#define SCR_XX 442
#define SCR_XY 36
#define SCR_XR 28
static void scr_cross(uint32_t *c)
{
    static const int8_t p1[][2] = {{0, 0}, {20, 20}}, p2[][2] = {{0, 20}, {20, 0}};
    for (int dy = -SCR_XR - 2; dy <= SCR_XR + 2; dy++)
        for (int dx = -SCR_XR - 2; dx <= SCR_XR + 2; dx++) {
            int d = dx * dx + dy * dy, r = SCR_XR, a, e;
            uint32_t *q = &c[(SCR_XY + dy) * SCR_W + SCR_XX + dx];
            /* (d - r*r) / 2r = distance to the circle: filled inside, a line of 2 pixels at the edge */
            a = (r * r - d) * 15 / (2 * r) + 8;
            e = 30 - (d > (r - 1) * (r - 1) ? d - (r - 1) * (r - 1) : (r - 1) * (r - 1) - d) * 15 / (2 * r);
            *q = scr_mix(*q, 0xff2c2c2cu, (unsigned)(a < 0 ? 0 : a > 15 ? 15 : a));
            *q = scr_mix(*q, SC_LAY, (unsigned)(e < 0 ? 0 : e > 15 ? 15 : e));
        }
    scr_path(c, SCR_XX - 10, SCR_XY - 10, p1, 2, SC_TXT);
    scr_path(c, SCR_XX - 10, SCR_XY - 10, p2, 2, SC_TXT);
}

/* the whole view; c = SCR_W * SCR_H pixels. live = 0: no reading for a while */
static void scr_draw(uint32_t *c, const struct scr_model *m, int live)
{
    char b[48], note[24] = "";
    uint32_t col;
    const char *ph = scr_phase_name(m->phase, &col);
    scr_rect(c, 0, 0, SCR_W, SCR_H, SC_BG);
    if (m->layer > 0 && m->total > 0)
        snprintf(b, sizeof b, "Layer %d / %d", m->layer, m->total);
    else if (m->layer > 0)
        snprintf(b, sizeof b, "Layer %d", m->layer);
    else
        snprintf(b, sizeof b, "Before layer 1");
    scr_rect(c, 0, 0, SCR_W, SCR_BAR, SC_BAR);
    scr_text(c, &scr_f_b, 16, 15, -1, SC_TXT, b);
    scr_cross(c);
    scr_text(c, &scr_f_m, 464, 118, 1, col, ph);
    scr_text(c, &scr_f_s, 16, 80, -1, SC_DIM, live ? "Force now" : "No sensor reading");
    if (live && m->have)
        snprintf(b, sizeof b, "%d g", (int)(m->g < 0 ? m->g - 0.5 : m->g + 0.5));
    else
        snprintf(b, sizeof b, "-");
    scr_text(c, &scr_f_l, 14, 100, -1, SC_TXT, b);
    scr_text(c, &scr_f_s, 14, 178, -1, SC_DIM, "kg");
    if (m->have)
        scr_chart(c, m);
    scr_rect(c, 18, 546, 20, 564, SC_LAY);
    scr_text(c, &scr_f_s, 28, 543, -1, SC_DIM, "peel");
    for (int i = 0; i < 2; i++) {
        int x = i ? 314 : 170;
        for (int y = 546; y < 564; y += 7)
            scr_rect(c, x, y, x + 2, y + 4, i ? SC_UV : SC_WAIT);
        scr_text(c, &scr_f_s, x + 10, 543, -1, SC_DIM, i ? "exposure" : "wait");
    }
    scr_grams(b, sizeof b, m->have_layer, m->peel);
    scr_tile(c, 16, 590, "Peel, last", b, "");
    scr_grams(b, sizeof b, m->have_layer, m->peel_max);
    if (m->have_layer && m->peel_max_layer)
        snprintf(note, sizeof note, "L%d", m->peel_max_layer);
    scr_tile(c, 246, 590, "Peel, max", b, note);
    scr_grams(b, sizeof b, m->have_layer, m->press);
    scr_tile(c, 16, 688, "Squish, last", b, "");
    if (m->cycle_ms)
        snprintf(b, sizeof b, "%u.%u s", (unsigned)((m->cycle_ms + 50) / 1000), (unsigned)((m->cycle_ms + 50) / 100 % 10));
    else
        snprintf(b, sizeof b, "-");
    scr_tile(c, 246, 688, "Layer time", b, "");
}

/* ---- checks on the app's own picture (f = first pixel, stride in pixels) ---- */

/* Which print page is this (1, 2, 0 = neither)? Points of V1.5.0B / V1.5.1B, both pages checked against the printer's own picture during a print:
 * the frames and the dark gaps around them. Every other page, a dialog over it and a dimmed page differ in at least one point. A screen turned
 * by 180 degrees fails too: no button then. */
struct scr_pt { int16_t x, y; uint8_t v; };
static int scr_match(const uint32_t *f, int stride, const struct scr_pt *p, int n, int pct)     /* pct = brightness of the page */
{
    for (int i = 0; i < n; i++) {
        uint32_t v = f[p[i].y * stride + p[i].x];
        for (int s = 0; s < 24; s += 8) {
            int d = (int)(v >> s & 255) - p[i].v * pct / 100, tol = pct < 100 ? 3 : 5;
            if (d > tol || d < -tol)
                return 0;
        }
    }
    return 1;
}

static int scr_page(const uint32_t *f, int stride)
{
    static const struct scr_pt ring[] = {
        {100, 533, 21}, {240, 533, 36}, {400, 533, 66}, {100, 740, 21}, {240, 740, 24}, {400, 740, 25},
        {100, 523, 0}, {240, 523, 0}, {400, 523, 0}, {100, 745, 0}, {240, 745, 0}, {400, 745, 0}, {470, 640, 0}, {460, 600, 25},
        {60, 425, 0}, {240, 425, 0}, {420, 425, 0}, {240, 480, 0}, {239, 160, 0}, {239, 290, 0}};
    static const struct scr_pt icons[] = {
        {290, 6, 16}, {430, 6, 16}, {360, 60, 16}, {360, 66, 0}, {360, 72, 0}, {8, 300, 0}, {240, 84, 26}, {24, 300, 26}, {456, 300, 26},
        {240, 410, 26}, {24, 540, 26}, {456, 540, 26}, {240, 558, 0}, {240, 620, 0}, {240, 703, 0}, {24, 745, 32}, {456, 745, 32}, {210, 745, 32},
        {128, 745, 16}, {240, 745, 16}, {352, 745, 16}, {240, 784, 32}, {240, 793, 0}};
    const int nr = sizeof ring / sizeof ring[0], ni = sizeof icons / sizeof icons[0];
    return scr_match(f, stride, ring, nr, 100) ? 1 : scr_match(f, stride, icons, ni, 100) ? 2 : scr_match(f, stride, ring, nr, 60) ? 3 : 0;
}

static int scr_place_free(const uint32_t *f, int stride, int which)    /* nothing of the app under the bar, on page 2 apart from its title */
{
    for (int y = 0; y < SCR_BAR; y += 3)
        for (int x = which == 2 ? 300 : 0; x < (which == 2 ? SCR_TITLE1 : SCR_W); x += 4) {
            uint32_t v = f[y * stride + x];
            int b = v & 255, g = v >> 8 & 255, r = v >> 16 & 255;
            if (which != 2 && g > r + 8 && g > b + 8)
                continue;               /* the green rings pulse: at their largest they reach line 45 */
            if (b > 30 || g > 30 || r > 30)
                return 0;
        }
    return 1;
}

static int scr_in(int which, int x, int y)                      /* the Wi-Fi sign and the temperature of page 2 stay the app's */
{
    if (!which)                                                 /* the cross */
        return x >= SCR_XX - 80 && y < SCR_XY + 75;
    return y < SCR_BAR + 16 && (which == 2 ? x >= SCR_TITLE0 - 10 && x < SCR_TITLE1 + 4 : x >= 40);
}

/* ---- touch: what the app gets to see ----
 * The app reads single input events and only knows: position (codes 0/53 = x, 1/54 = y), pressed (key 330/272, or code 57 = -1: released).
 * A touch that starts on our button, or anywhere while the view is open, belongs to us from the first to the last event: the app sees nothing
 * of it. The panel of the Mars 5 Ultra counts y from the bottom (the app shows 800 - y, checked on the printer); all tests here use screen
 * coordinates, the events are passed on untouched. The kernel reports only changes, so the next touch for the app gets the position added if the app missed it. */
struct scr_ev { uint32_t t0, t1; uint16_t type, code; int32_t v; };
#define SCR_QN 72
struct scr_touch {
    int x, y, down, mine;               /* the real state */
    int ax, ay;                         /* the position the app knows */
    struct scr_ev q[SCR_QN];
    int qh, qt;
};

/* One whole frame (events up to and with the SYN report). open = the view is up, btn = the page our button is drawn on, 0 = none.
 * Returns not 0 = our own touch ended at (x, y): 1 it began on our button, 2 it began while the view was open. Events for the app are put into the queue. */
#define SCR_TY(t) (SCR_H - (t)->y)       /* screen line of the touch */
static int scr_touch_frame(struct scr_touch *t, const struct scr_ev *e, int n, int open, int btn)
{
    int was = t->down, fx = 0, fy = 0;
    t->qh = t->qt = 0;
    for (int i = 0; i < n; i++) {
        if (e[i].type == 3 && (e[i].code == 0 || e[i].code == 53)) { t->x = e[i].v; fx = 1; }
        else if (e[i].type == 3 && (e[i].code == 1 || e[i].code == 54)) { t->y = e[i].v; fy = 1; }
        else if (e[i].type == 3 && e[i].code == 57) t->down = e[i].v != -1;
        else if (e[i].type == 1 && (e[i].code == 330 || e[i].code == 272)) t->down = e[i].v != 0;
    }
    if (!was && t->down)
        t->mine = open ? 2 : btn && scr_in(btn, t->x, SCR_TY(t));
    if (t->mine) {
        int kind = t->mine;
        if (t->down)
            return 0;
        t->mine = 0;
        return kind;
    }
    if (n <= 0)
        return 0;
    if (!fx && t->ax != t->x) {
        t->q[t->qt] = e[0]; t->q[t->qt].type = 3; t->q[t->qt].code = 0; t->q[t->qt++].v = t->x;
    }
    if (!fy && t->ay != t->y) {
        t->q[t->qt] = e[0]; t->q[t->qt].type = 3; t->q[t->qt].code = 1; t->q[t->qt++].v = t->y;
    }
    for (int i = 0; i < n && t->qt < SCR_QN; i++)
        t->q[t->qt++] = e[i];
    t->ax = t->x;
    t->ay = t->y;
    return 0;
}
