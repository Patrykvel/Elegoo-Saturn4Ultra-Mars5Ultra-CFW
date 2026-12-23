/*
 * sgxytest.c - Host unit tests for sgxyalg.h (RLE-domain XY shrinkage compensation).
 * Build & run:
 *   gcc -O2 -Wall -Wextra -Werror -o /tmp/sgxytest mods/src/sgtap/sgxytest.c -lm && /tmp/sgxytest
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <math.h>

/* Test with 16K dimensions by default (also compile-tested for 12K/M5U via macros). */
#include "sgxyalg.h"

/* Build a synthetic RLE stream with a centered rectangle [x0, x1) x [y0, y1) of gray value `val`. */
static size_t make_rect_stream(uint8_t *buf, size_t cap,
                               unsigned x0, unsigned x1, unsigned y0, unsigned y1, uint8_t val)
{
    size_t o = 0;
    for (unsigned y = 0; y < SG_LCD_H; y++) {
        if (y < y0 || y >= y1) {
            assert(o + 2u * MXM_BLACKLEN <= cap);
            o += mxm_black(buf + o);
            o += mxm_black(buf + o);
            continue;
        }
        struct xy_enc enc;
        xy_enc_init(&enc, buf + o, cap - o);
        if (x0 > 0)
            xy_enc_emit(&enc, 0x80u, x0);
        if (x1 > x0)
            xy_enc_emit(&enc, val, x1 - x0);
        if (x1 < SG_LCD_W)
            xy_enc_emit(&enc, 0x80u, SG_LCD_W - x1);
        assert(!enc.overflow);
        o += enc.pos;
    }
    return o;
}

/* Measure lit bounding box and total integrated gray mass on a parsed stream. */
static void measure_stream(const uint8_t *s, const uint32_t *off,
                           unsigned *out_x0, unsigned *out_x1,
                           unsigned *out_y0, unsigned *out_y1,
                           double *out_mass, int *out_has_gray)
{
    unsigned x0 = SG_LCD_W, x1 = 0, y0 = SG_LCD_H, y1 = 0;
    double mass = 0.0;
    int has_gray = 0;
    for (unsigned y = 0; y < SG_LCD_H; y++) {
        for (unsigned side = 0; side < 2u; side++) {
            unsigned h = y * 2u + side;
            unsigned px = side ? MXM_HALFPX : 0u;
            size_t i = off[h], end = off[h + 1u];
            while (i < end) {
                uint8_t val = s[i++];
                unsigned cnt = 1u;
                while (i < end && s[i] < 0x80u)
                    cnt += s[i++];
                if (val != 0x80u) {
                    if (px < x0) x0 = px;
                    if (px + cnt > x1) x1 = px + cnt;
                    if (y < y0) y0 = y;
                    if (y + 1u > y1) y1 = y + 1u;
                    unsigned g = (unsigned)(val & 0x7fu);
                    mass += (double)cnt * ((double)g / 124.0);
                    if (val != 0xfcu)
                        has_gray = 1;
                }
                px += cnt;
            }
            assert(px == (side ? SG_LCD_W : MXM_HALFPX));
        }
    }
    *out_x0 = x0; *out_x1 = x1; *out_y0 = y0; *out_y1 = y1;
    *out_mass = mass; *out_has_gray = has_gray;
}

int main(void)
{
    const size_t CAP = 5u << 20;
    uint8_t *in = malloc(CAP);
    uint8_t *out = malloc(CAP);
    uint32_t *off_in = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    uint32_t *off_out = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    struct xy_ws *ws = calloc(1, sizeof *ws);
    assert(in && out && off_in && off_out && ws);

    /* Centered 2000 x 1000 px white (0xfc) rectangle */
    unsigned cx = SG_LCD_W / 2u, cy = SG_LCD_H / 2u;
    size_t in_len = make_rect_stream(in, CAP, cx - 1000u, cx + 1000u, cy - 500u, cy + 500u, 0xfcu);
    assert(mxm_parse(in, in_len, off_in) == 0);

    /* 1. Identity (100.00% x 100.00%) */
    int clip = -1;
    size_t olen = xy_transform(in, in_len, off_in, 10000, 10000, 1, ws, out, CAP, &clip);
    assert(olen == in_len && memcmp(in, out, in_len) == 0 && clip == 0);

    /* 2. Enlarge 102.00% x 101.00% (Area AA) */
    olen = xy_transform(in, in_len, off_in, 10200, 10100, 1, ws, out, CAP, &clip);
    assert(olen > 0 && clip == 0);
    assert(mxm_parse(out, olen, off_out) == 0);
    unsigned x0, x1, y0, y1;
    double mass = 0.0;
    int has_gray = 0;
    measure_stream(out, off_out, &x0, &x1, &y0, &y1, &mass, &has_gray);
    printf("Enlarge 102%%x101%% (AA): W=%u (exp 2040), H=%u (exp 1010), mass=%.1f (exp 2060400)\n",
           x1 - x0, y1 - y0, mass);
    assert(x1 - x0 == 2040u);
    assert(y1 - y0 == 1010u);
    assert(fabs(mass - 2040.0 * 1010.0) < 50.0);

    /* 3. Enlarge 100.25% x 100.25% (Area AA -> fractional edge pixel should produce AA gray) */
    olen = xy_transform(in, in_len, off_in, 10025, 10025, 1, ws, out, CAP, &clip);
    assert(olen > 0 && clip == 0);
    assert(mxm_parse(out, olen, off_out) == 0);
    measure_stream(out, off_out, &x0, &x1, &y0, &y1, &mass, &has_gray);
    double exp_w = 2000.0 * 1.0025; /* 2005.0 */
    double exp_h = 1000.0 * 1.0025; /* 1002.5 -> 1002 or 1003 */
    printf("Enlarge 100.25%% (AA): W=%u (exp %.1f), H=%u (exp %.1f), gray=%d\n",
           x1 - x0, exp_w, y1 - y0, exp_h, has_gray);
    assert(x1 - x0 >= 2005u && x1 - x0 <= 2006u);
    assert(y1 - y0 >= 1002u && y1 - y0 <= 1003u);

    /* 4. Enlarge 100.25% x 100.25% (Nearest -> strictly no new gray values) */
    olen = xy_transform(in, in_len, off_in, 10025, 10025, 0, ws, out, CAP, &clip);
    assert(olen > 0 && clip == 0);
    assert(mxm_parse(out, olen, off_out) == 0);
    measure_stream(out, off_out, &x0, &x1, &y0, &y1, &mass, &has_gray);
    printf("Enlarge 100.25%% (Nearest): W=%u, H=%u, gray=%d (exp 0)\n", x1 - x0, y1 - y0, has_gray);
    assert(has_gray == 0);
    assert(x1 - x0 >= 2004u && x1 - x0 <= 2006u);

    /* 5. Shrink 98.00% x 98.00% (Area AA) */
    olen = xy_transform(in, in_len, off_in, 9800, 9800, 1, ws, out, CAP, &clip);
    assert(olen > 0 && clip == 0);
    assert(mxm_parse(out, olen, off_out) == 0);
    measure_stream(out, off_out, &x0, &x1, &y0, &y1, &mass, &has_gray);
    printf("Shrink 98%%x98%% (AA): W=%u (exp 1960), H=%u (exp 980)\n", x1 - x0, y1 - y0);
    assert(x1 - x0 >= 1959u && x1 - x0 <= 1961u);
    assert(y1 - y0 >= 979u && y1 - y0 <= 981u);

    /* 6. Clipping detection: lit pixels near border pushed outside when enlarging 101% */
    in_len = make_rect_stream(in, CAP, 2u, 100u, cy - 10u, cy + 10u, 0xfcu);
    assert(mxm_parse(in, in_len, off_in) == 0);
    olen = xy_transform(in, in_len, off_in, 10100, 10000, 1, ws, out, CAP, &clip);
    assert(olen > 0 && clip == 1);
    assert(mxm_parse(out, olen, off_out) == 0);
    printf("Clipping test: clip=%d (exp 1)\n", clip);

    free(in); free(out); free(off_in); free(off_out); free(ws);
    printf("ALL SGXY UNIT TESTS PASSED!\n");
    return 0;
}
