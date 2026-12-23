/*
 * sgefctest.c - host unit tests for sgefcalg.h (Elephant Foot Compensation RLE engine).
 *
 * Build & run on host:
 *   gcc -O2 -Wall -Wextra -Werror -o /tmp/sgefctest mods/src/sgtap/sgefctest.c -lm && /tmp/sgefctest
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

/* Test with 16K geometry (non-square pixels: 14 x 19 um) */
#define SG_LCD_W      15120u
#define SG_LCD_H      6230u
#define SG_LCD_MM_W   211.68
#define SG_LCD_MM_H   118.37
#define SG_RLE_MAXRUN 72u

#include "sgefcalg.h"

/* Build a synthetic RLE stream with filled rectangles (x0..x1, y0..y1, val). */
struct rect { unsigned x0, y0, x1, y1; uint8_t val; };

static size_t make_stream(const struct rect *rs, int nr, uint8_t *out, size_t cap)
{
    static uint8_t row[SG_LCD_W];
    size_t o = 0;
    for (unsigned y = 0; y < SG_LCD_H; y++) {
        int hit = 0;
        for (int r = 0; r < nr; r++)
            if (y >= rs[r].y0 && y < rs[r].y1) { hit = 1; break; }
        if (!hit) {
            assert(o + 2u * MXM_BLACKLEN <= cap);
            o += mxm_black(out + o);
            o += mxm_black(out + o);
            continue;
        }
        memset(row, 0x80, sizeof row);
        for (int r = 0; r < nr; r++) {
            if (y >= rs[r].y0 && y < rs[r].y1) {
                for (unsigned x = rs[r].x0; x < rs[r].x1 && x < SG_LCD_W; x++)
                    row[x] = rs[r].val;
            }
        }
        for (unsigned side = 0; side < 2u; side++) {
            unsigned base = side ? MXM_HALFPX : 0u;
            unsigned x = 0;
            while (x < MXM_HALFPX) {
                uint8_t v = row[base + x];
                unsigned cnt = 1;
                while (x + cnt < MXM_HALFPX && row[base + x + cnt] == v)
                    cnt++;
                assert(o + efc_run_bytes(cnt) <= cap);
                o += mxm_emit_run(out + o, v, cnt);
                x += cnt;
            }
        }
    }
    /* 16 bytes zero tail */
    memset(out + o, 0, 16);
    o += 16;
    return o;
}

/* Sample pixel (x, y) from a parsed RLE stream. */
static uint8_t get_px(const uint8_t *s, const uint32_t *off, unsigned x, unsigned y)
{
    unsigned side = (x >= MXM_HALFPX) ? 1u : 0u;
    unsigned tx = side ? (x - MXM_HALFPX) : x;
    unsigned h = y * 2u + side;
    size_t i = off[h], end = off[h + 1u];
    unsigned px = 0;
    while (i < end) {
        uint8_t val = s[i++];
        unsigned cnt = 1;
        while (i < end && s[i] < 0x80u)
            cnt += s[i++];
        if (tx >= px && tx < px + cnt)
            return val;
        px += cnt;
    }
    return 0;
}

static void test_isotropic_erosion(uint8_t *in, uint8_t *out, uint32_t *off, uint32_t *off2, struct efc_ws *ws)
{
    /* 100 x 100 px white square at (1000..1100, 1000..1100), inset = 0.19 mm:
     * px_x = 0.014 mm -> rx = floor(0.19 / 0.014) = 13 px
     * px_y = 0.019 mm -> ry = floor(0.19 / 0.019) = 10 px */
    struct rect r = { 1000, 1000, 1100, 1100, 0xff };
    size_t n = make_stream(&r, 1, in, 4u << 20);
    assert(mxm_parse(in, n, off) == 0);

    size_t n2 = efc_transform(in, n, off, 0.19, NULL, 0, ws, out, 4u << 20);
    assert(n2 > 0);
    assert(mxm_parse(out, n2, off2) == 0);

    /* Center must remain 0xff */
    assert(get_px(out, off2, 1050, 1050) == 0xff);
    /* Horizontal edge at y=1050: eroded by rx=13 -> x=1012 black, x=1013 white; x=1086 white, x=1087 black */
    assert(get_px(out, off2, 1012, 1050) == 0x80);
    assert(get_px(out, off2, 1013, 1050) == 0xff);
    assert(get_px(out, off2, 1086, 1050) == 0xff);
    assert(get_px(out, off2, 1087, 1050) == 0x80);
    /* Vertical edge at x=1050: eroded by ry=10 -> y=1009 black, y=1010 white; y=1089 white, y=1090 black */
    assert(get_px(out, off2, 1050, 1009) == 0x80);
    assert(get_px(out, off2, 1050, 1010) == 0xff);
    assert(get_px(out, off2, 1050, 1089) == 0xff);
    assert(get_px(out, off2, 1050, 1090) == 0x80);

    /* Also test spanning the half-row split (x = 7560)! */
    struct rect r2 = { 7500, 2000, 7620, 2100, 0xff };
    n = make_stream(&r2, 1, in, 4u << 20);
    assert(mxm_parse(in, n, off) == 0);
    n2 = efc_transform(in, n, off, 0.19, NULL, 0, ws, out, 4u << 20);
    assert(n2 > 0 && mxm_parse(out, n2, off2) == 0);
    assert(get_px(out, off2, 7559, 2050) == 0xff);
    assert(get_px(out, off2, 7560, 2050) == 0xff);
    assert(get_px(out, off2, 7512, 2050) == 0x80);
    assert(get_px(out, off2, 7513, 2050) == 0xff);
    assert(get_px(out, off2, 7606, 2050) == 0xff);
    assert(get_px(out, off2, 7607, 2050) == 0x80);
    printf("  PASS test_isotropic_erosion (incl. half-row split)\n");
}

static void test_edge_dimming(uint8_t *in, uint8_t *out, uint32_t *off, uint32_t *off2, struct efc_ws *ws)
{
    /* Square with gray=100 (0x80 | 100 = 0xe4), dim_pct = 40 -> edge becomes 0x80 | 40 = 0xa8 */
    struct rect r = { 500, 500, 600, 600, 0x80 | 100 };
    size_t n = make_stream(&r, 1, in, 4u << 20);
    assert(mxm_parse(in, n, off) == 0);

    size_t n2 = efc_transform(in, n, off, 0.14, NULL, 40, ws, out, 4u << 20);
    assert(n2 > 0 && mxm_parse(out, n2, off2) == 0);

    /* Center keeps 0x80|100 */
    assert(get_px(out, off2, 550, 550) == (0x80 | 100));
    /* Edge band (rx=10) dimmed to 0x80|40 */
    assert(get_px(out, off2, 500, 550) == (0x80 | 40));
    assert(get_px(out, off2, 509, 550) == (0x80 | 40));
    assert(get_px(out, off2, 510, 550) == (0x80 | 100));
    /* Outside remains black */
    assert(get_px(out, off2, 499, 550) == 0x80);
    printf("  PASS test_edge_dimming\n");
}

static void test_6zone_calibration(uint8_t *in, uint8_t *out, uint32_t *off, uint32_t *off2, struct efc_ws *ws)
{
    /* 6 squares, one in each 3x2 zone:
     * cols: [0..5040), [5040..10080), [10080..15120)
     * rows: [0..3115), [3115..6230) */
    struct rect rs[6] = {
        {  2000, 1000,  2100, 1100, 0xff }, /* z0: 0.00 mm */
        {  7000, 1000,  7100, 1100, 0xff }, /* z1: 0.14 mm -> rx=10 */
        { 12000, 1000, 12100, 1100, 0xff }, /* z2: 0.28 mm -> rx=20 */
        {  2000, 4000,  2100, 4100, 0xff }, /* z3: 0.07 mm -> rx=5  */
        {  7000, 4000,  7100, 4100, 0xff }, /* z4: 0.21 mm -> rx=15 */
        { 12000, 4000, 12100, 4100, 0xff }, /* z5: 0.35 mm -> rx=25 */
    };
    /* Label order #1..#6, with a half-strength taper. */
    const int cz_um[6] = { 0, 280, 560, 140, 420, 700 };
    double zmm[6];
    efc_calibration_insets(cz_um, 0.5, zmm);
    size_t n = make_stream(rs, 6, in, 4u << 20);
    assert(mxm_parse(in, n, off) == 0);

    size_t n2 = efc_transform(in, n, off, 0.0, zmm, 0, ws, out, 4u << 20);
    assert(n2 > 0 && mxm_parse(out, n2, off2) == 0);

    /* z0 (0.00 mm): untouched at x=2000 */
    assert(get_px(out, off2, 2000, 1050) == 0xff);
    /* z1 (0.14 mm -> rx=10): x=7009 black, x=7010 white */
    assert(get_px(out, off2, 7009, 1050) == 0x80);
    assert(get_px(out, off2, 7010, 1050) == 0xff);
    /* z2 (0.28 mm -> rx=20): x=12019 black, x=12020 white */
    assert(get_px(out, off2, 12019, 1050) == 0x80);
    assert(get_px(out, off2, 12020, 1050) == 0xff);
    /* z3 (0.07 mm -> rx=5): x=2004 black, x=2005 white */
    assert(get_px(out, off2, 2004, 4050) == 0x80);
    assert(get_px(out, off2, 2005, 4050) == 0xff);
    /* z4 (0.21 mm -> rx=15): x=7014 black, x=7015 white */
    assert(get_px(out, off2, 7014, 4050) == 0x80);
    assert(get_px(out, off2, 7015, 4050) == 0xff);
    /* z5 (0.35 mm -> rx=25): x=12024 black, x=12025 white */
    assert(get_px(out, off2, 12024, 4050) == 0x80);
    assert(get_px(out, off2, 12025, 4050) == 0xff);
    printf("  PASS test_6zone_calibration\n");
}

static void test_1mm_erosion(uint8_t *in, uint8_t *out, uint32_t *off, uint32_t *off2, struct efc_ws *ws)
{
    /* 1.00 mm on 16K (14x19 um): rx = floor(1.00 / 0.014) = 71 px, ry = floor(1.00 / 0.019) = 52 px.
     * Place a 300x300 px square spanning the half-row split (x = 7560). */
    struct rect r = { 7410, 2000, 7710, 2300, 0xff };
    size_t n = make_stream(&r, 1, in, 4u << 20);
    assert(mxm_parse(in, n, off) == 0);

    size_t n2 = efc_transform(in, n, off, 1.00, NULL, 0, ws, out, 4u << 20);
    assert(n2 > 0 && mxm_parse(out, n2, off2) == 0);

    /* Verify kernel reaches 1.00 mm without hitting EFC_MAX_RY */
    assert(get_px(out, off2, 7560, 2150) == 0xff);
    assert(get_px(out, off2, 7480, 2150) == 0x80);
    assert(get_px(out, off2, 7481, 2150) == 0xff);
    assert(get_px(out, off2, 7638, 2150) == 0xff);
    assert(get_px(out, off2, 7639, 2150) == 0x80);
    assert(get_px(out, off2, 7560, 2051) == 0x80);
    assert(get_px(out, off2, 7560, 2052) == 0xff);
    assert(get_px(out, off2, 7560, 2247) == 0xff);
    assert(get_px(out, off2, 7560, 2248) == 0x80);

    /* Also test 6-zone calibration up to 0.60 mm (ry = 31, rx = 42 on 16K) */
    struct rect rs[6] = {
        {  2000, 1000,  2200, 1200, 0xff }, /* z0: 0.00 mm */
        {  7000, 1000,  7200, 1200, 0xff }, /* z1: 0.12 mm */
        { 12000, 1000, 12200, 1200, 0xff }, /* z2: 0.24 mm */
        {  2000, 4000,  2200, 4200, 0xff }, /* z3: 0.36 mm */
        {  7000, 4000,  7200, 4200, 0xff }, /* z4: 0.48 mm */
        { 12000, 4000, 12200, 4200, 0xff }, /* z5: 0.60 mm */
    };
    double zmm[6] = { 0.0, 0.12, 0.24, 0.36, 0.48, 0.60 };
    n = make_stream(rs, 6, in, 4u << 20);
    assert(mxm_parse(in, n, off) == 0);
    n2 = efc_transform(in, n, off, 0.0, zmm, 0, ws, out, 4u << 20);
    assert(n2 > 0 && mxm_parse(out, n2, off2) == 0);
    assert(get_px(out, off2, 2000, 1100) == 0xff);
    assert(get_px(out, off2, 12041, 4100) == 0x80);
    assert(get_px(out, off2, 12042, 4100) == 0xff);
    printf("  PASS test_1mm_erosion (incl. 0.00..0.60 mm 6-zone)\n");
}

int main(void)
{
    uint8_t *in  = malloc(4u << 20);
    uint8_t *out = malloc(4u << 20);
    uint32_t *off  = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    uint32_t *off2 = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    struct efc_ws *ws = calloc(1, sizeof *ws);
    assert(in && out && off && off2 && ws);

    printf("sgefctest (16K %ux%u, ws=%zu KB):\n", SG_LCD_W, SG_LCD_H, sizeof(*ws) / 1024u);
    (void)mxm_build; (void)mxm_content; (void)mxm_build6; (void)mxm_build8;
    test_isotropic_erosion(in, out, off, off2, ws);
    test_edge_dimming(in, out, off, off2, ws);
    test_6zone_calibration(in, out, off, off2, ws);
    test_1mm_erosion(in, out, off, off2, ws);
    printf("ALL EFC UNIT TESTS PASSED!\n");

    free(ws); free(off2); free(off); free(out); free(in);
    return 0;
}
