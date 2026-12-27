/*
 * sglayertest.c - Host unit tests & benchmark for sglayer_cc.h (RLE scanline connected components).
 *
 * Build & run (all 3 LCD resolutions):
 *   gcc -O2 -Wall -Wextra -Werror -o /tmp/sglayertest mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest
 *   gcc -O2 -Wall -Wextra -Werror -DSG_LCD_W=15120u -DSG_LCD_H=6230u -DSG_LCD_MM_W=211.68 -DSG_LCD_MM_H=118.37 -DSG_RLE_MAXRUN=72u \
 *       -o /tmp/sglayertest_16k mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest_16k
 *   gcc -O2 -Wall -Wextra -Werror -DSG_LCD_W=8520u -DSG_LCD_H=4320u -DSG_LCD_MM_W=153.36 -DSG_LCD_MM_H=77.76 -DSG_RLE_MAXRUN=125u \
 *       -o /tmp/sglayertest_m5u mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest_m5u
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "sglayer_cc.h"

#define HALF_W    (SG_LCD_W / 2u)
#define HALFROWS  (SG_LCD_H * 2u)
#define AREA_CM2  ((SG_LCD_MM_W * SG_LCD_MM_H) / 100.0)
#define PX_MM_X   (SG_LCD_MM_W / (double)SG_LCD_W)
#define PX_MM_Y   (SG_LCD_MM_H / (double)SG_LCD_H)

/* Dynamic byte buffer for synthetic half-row RLE frames */
struct rle_buf {
    uint8_t *data;
    size_t len, cap;
};

static void rb_push(struct rle_buf *b, uint8_t v)
{
    if (b->len == b->cap) {
        size_t ncap = b->cap ? b->cap * 2u : 65536u;
        uint8_t *p = (uint8_t *)realloc(b->data, ncap);
        assert(p != NULL);
        b->data = p;
        b->cap = ncap;
    }
    b->data[b->len++] = v;
}

static void rb_emit_run(struct rle_buf *b, uint8_t gray7, unsigned count)
{
    if (count == 0u)
        return;
    rb_push(b, (uint8_t)(0x80u | (gray7 & 0x7fu)));
    count--;
    while (count > 0u) {
        unsigned r = count > SG_RLE_MAXRUN ? SG_RLE_MAXRUN : count;
        rb_push(b, (uint8_t)r);
        count -= r;
    }
}

/* Encode one full row (specified as sorted disjoint lit intervals [x0, x1) in 0..SG_LCD_W)
 * into two independent half-rows of HALF_W pixels, matching chitu's SPI RLE format. */
struct seg {
    unsigned x0, x1;
    uint8_t gray;
};

static void rb_emit_half(struct rle_buf *b, unsigned hx0, unsigned hx1,
                         const struct seg *segs, unsigned nsegs)
{
    unsigned cur = hx0;
    for (unsigned i = 0u; i < nsegs; i++) {
        unsigned a = segs[i].x0 < hx0 ? hx0 : segs[i].x0;
        unsigned e = segs[i].x1 > hx1 ? hx1 : segs[i].x1;
        if (e <= a)
            continue;
        if (a > cur)
            rb_emit_run(b, 0u, a - cur);
        rb_emit_run(b, segs[i].gray ? segs[i].gray : 124u, e - a);
        cur = e;
    }
    if (cur < hx1)
        rb_emit_run(b, 0u, hx1 - cur);
}

static void rb_emit_row(struct rle_buf *b, const struct seg *segs, unsigned nsegs)
{
    rb_emit_half(b, 0u, HALF_W, segs, nsegs);
    rb_emit_half(b, HALF_W, SG_LCD_W, segs, nsegs);
}

/* Mirror sglayer.c's lp_decode_chunk() half-row state machine + cc_add_run / cc_end_row / cc_finish */
struct rle_res {
    int ok;
    uint64_t lit_px;
    double cm2;
    double max_isl_cm2;
    int isl_cnt;
    double max_isl_ymin, max_isl_ymax;
    uint8_t overflow;
    uint16_t free_top_after;
};

static struct lp_cc g_cc;
static struct lp_cav g_cav;

static struct rle_res decode_rle_frame(const uint8_t *p, size_t n)
{
    struct rle_res res;
    unsigned h = 0u, px = 0u, val = 0u, seg_x0 = 0u, seg_len = 0u;
    uint64_t lit = 0u;
    int ok = 1;

    memset(&res, 0, sizeof res);
    cc_reset(&g_cc);

    for (size_t i = 0; i < n && ok; i++) {
        uint8_t c = p[i];
        unsigned run;
        if (h >= HALFROWS)
            break;
        if (c >= 0x80u) {
            val = (unsigned)(c & 0x7fu);
            run = 1u;
        } else if (c == 0u) {
            if (h == 0u && px == 0u) {
                val = 0u;
                run = 1u;
            } else {
                ok = 0;
                break;
            }
        } else {
            run = (unsigned)c;
        }
        if (px + run > HALF_W) {
            ok = 0;
            break;
        }
        if (val) {
            if (seg_len == 0u)
                seg_x0 = (h & 1u) * HALF_W + px;
            lit += run;
            seg_len += run;
        } else if (seg_len) {
            cc_add_run(&g_cc, seg_x0, seg_x0 + seg_len);
            seg_len = 0u;
        }
        px += run;
        if (px == HALF_W) {
            px = 0u;
            h++;
            if ((h & 1u) == 0u) {
                unsigned r = (h >> 1) - 1u;
                if (seg_len) {
                    cc_add_run(&g_cc, seg_x0, seg_x0 + seg_len);
                    seg_len = 0u;
                }
                cc_end_row(&g_cc, r);
            }
        }
    }
    assert(ok && h == HALFROWS);
    cc_finish(&g_cc);
    res.ok = ok && h == HALFROWS;
    res.lit_px = lit;
    res.cm2 = AREA_CM2 * (double)lit / ((double)SG_LCD_W * (double)SG_LCD_H);
    cc_metrics(&g_cc, &res.max_isl_cm2, &res.isl_cnt, &res.max_isl_ymin, &res.max_isl_ymax);
    res.overflow = g_cc.overflow;
    res.free_top_after = g_cc.free_top;
    return res;
}

static void test_empty_layer(void)
{
    struct rle_buf rb = {0};
    for (unsigned y = 0u; y < SG_LCD_H; y++)
        rb_emit_row(&rb, NULL, 0u);
    struct rle_res r = decode_rle_frame(rb.data, rb.len);
    assert(r.ok && r.lit_px == 0u && r.isl_cnt == 0 && r.max_isl_cm2 == 0.0);
    assert(r.overflow == 0u && r.free_top_after == CC_MAX_SLOTS);
    free(rb.data);
    printf("PASS test_empty_layer\n");
}

static void test_single_monolith_crossing_halfrow_seam(void)
{
    struct rle_buf rb = {0};
    /* 10 mm x 10 mm = 1.00 cm^2 square centered right across x = HALF_W */
    unsigned w = (unsigned)(10.0 / PX_MM_X + 0.5);
    unsigned h = (unsigned)(10.0 / PX_MM_Y + 0.5);
    unsigned x0 = HALF_W - w / 2u, x1 = x0 + w;
    unsigned y0 = SG_LCD_H / 3u, y1 = y0 + h;
    /* Include anti-aliased gray edges (60, 124, 40) to test consecutive non-zero gray merging */
    struct seg segs[3] = {
        {x0, x0 + 2u, 60u},
        {x0 + 2u, x1 - 2u, 124u},
        {x1 - 2u, x1, 40u}
    };
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        if (y >= y0 && y < y1)
            rb_emit_row(&rb, segs, 3u);
        else
            rb_emit_row(&rb, NULL, 0u);
    }
    struct rle_res r = decode_rle_frame(rb.data, rb.len);
    assert(r.ok && r.isl_cnt == 1 && r.overflow == 0u);
    assert(fabs(r.max_isl_cm2 - r.cm2) < 1e-9);
    assert(fabs(r.max_isl_cm2 - 1.0) < 0.02);
    assert(fabs(r.max_isl_ymin - (double)y0 / (double)(SG_LCD_H - 1u)) < 1e-6);
    assert(fabs(r.max_isl_ymax - (double)(y1 - 1u) / (double)(SG_LCD_H - 1u)) < 1e-6);
    assert(r.free_top_after == CC_MAX_SLOTS);
    free(rb.data);
    printf("PASS test_single_monolith_crossing_halfrow_seam: cm2=%.3f max=%.3f isl=%d\n",
           r.cm2, r.max_isl_cm2, r.isl_cnt);
}

static void test_30_supports_vs_10cm2_monolith(void)
{
    /* 30 disjoint supports totaling ~10.0 cm^2 (6 cols x 5 rows, each ~0.333 cm^2) */
    struct rle_buf rb = {0};
    unsigned sw = (unsigned)(5.77 / PX_MM_X + 0.5);
    unsigned sh = (unsigned)(5.77 / PX_MM_Y + 0.5);
    unsigned col_step = SG_LCD_W / 7u;
    unsigned row_step = SG_LCD_H / 6u;
    struct seg segs[6];
    for (unsigned c = 0u; c < 6u; c++) {
        segs[c].x0 = (c + 1u) * col_step - sw / 2u;
        segs[c].x1 = segs[c].x0 + sw;
        segs[c].gray = 124u;
    }
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        int in_row = 0;
        for (unsigned br = 0u; br < 5u; br++) {
            unsigned ry0 = (br + 1u) * row_step - sh / 2u;
            if (y >= ry0 && y < ry0 + sh) {
                in_row = 1;
                break;
            }
        }
        rb_emit_row(&rb, in_row ? segs : NULL, in_row ? 6u : 0u);
    }
    struct rle_res r = decode_rle_frame(rb.data, rb.len);
    assert(r.ok && r.isl_cnt == 30 && r.overflow == 0u);
    assert(r.cm2 > 9.5 && r.cm2 < 10.5);
    assert(r.max_isl_cm2 > 0.30 && r.max_isl_cm2 < 0.37);
    assert(fabs(r.cm2 - 30.0 * r.max_isl_cm2) < 1e-6);
    assert(r.free_top_after == CC_MAX_SLOTS);
    free(rb.data);
    printf("PASS test_30_supports_vs_10cm2_monolith: total=%.2f cm2 max=%.3f cm2 isl=%d\n",
           r.cm2, r.max_isl_cm2, r.isl_cnt);
}

static void test_u_shape_ring_comb_and_diagonal(void)
{
    struct rle_buf rb = {0};
    /* 1. Upright U (two arms y=100..600 joined by crossbar y=600..640)
     * 2. Hollow ring O (top bar y=800..840, split arms y=840..1200, bottom bar y=1200..1240)
     * 3. 5-prong comb merging at bottom y=1500..1530
     * 4. Diagonal 1-px chain (8-connectivity -> 1 island, not 40!) */
    uint64_t expected_u = 2u * 500u * 100u + 40u * 500u;     /* 120,000 px */
    uint64_t expected_o = 2u * 40u * 600u + 2u * 360u * 80u; /* 105,600 px */
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        struct seg segs[8];
        unsigned ns = 0u;
        if (y >= 100u && y < 600u) {
            segs[ns++] = (struct seg){500u, 600u, 124u};
            segs[ns++] = (struct seg){900u, 1000u, 124u};
        } else if (y >= 600u && y < 640u) {
            segs[ns++] = (struct seg){500u, 1000u, 124u};
        } else if ((y >= 800u && y < 840u) || (y >= 1200u && y < 1240u)) {
            segs[ns++] = (struct seg){1500u, 2100u, 124u};
        } else if (y >= 840u && y < 1200u) {
            segs[ns++] = (struct seg){1500u, 1580u, 124u};
            segs[ns++] = (struct seg){2020u, 2100u, 124u};
        } else if (y >= 1400u && y < 1500u) {
            for (unsigned k = 0u; k < 5u; k++)
                segs[ns++] = (struct seg){2500u + k * 80u, 2530u + k * 80u, 124u};
        } else if (y >= 1500u && y < 1530u) {
            segs[ns++] = (struct seg){2500u, 2850u, 124u};
        } else if (y >= 1700u && y < 1740u) {
            unsigned dx = y - 1700u;
            segs[ns++] = (struct seg){3000u + dx, 3001u + dx, 124u}; /* 40 px diagonal chain */
        }
        rb_emit_row(&rb, segs, ns);
    }
    struct rle_res r = decode_rle_frame(rb.data, rb.len);
    assert(r.ok && r.overflow == 0u);
    assert(r.isl_cnt == 4); /* U + O + 5-comb + 40px diagonal = 4 islands */
    assert(g_cc.max_area_px == expected_u);
    assert(expected_u > expected_o);
    assert(g_cc.max_ymin == 100u && g_cc.max_ymax == 639u);
    assert(r.free_top_after == CC_MAX_SLOTS);
    free(rb.data);
    printf("PASS test_u_shape_ring_comb_and_diagonal: isl=%d max_px=%u y=%u..%u\n",
           r.isl_cnt, g_cc.max_area_px, g_cc.max_ymin, g_cc.max_ymax);
}

static void test_slot_recycling_beyond_max_slots(void)
{
    /* 50 cols x 60 rows = 3,000 separate islands (> CC_MAX_SLOTS = 2048!) */
    cc_reset(&g_cc);
    g_cc.min_island_px = 4u;
    for (unsigned by = 0u; by < 60u; by++) {
        unsigned y0 = by * 50u + 10u;
        for (unsigned dy = 0u; dy < 10u; dy++) {
            for (unsigned bx = 0u; bx < 50u; bx++) {
                unsigned x0 = bx * 40u + 10u;
                cc_add_run(&g_cc, x0, x0 + 10u);
            }
            cc_end_row(&g_cc, y0 + dy);
        }
        cc_end_row(&g_cc, y0 + 10u); /* blank separator row retires all 50 slots */
    }
    cc_finish(&g_cc);
    assert(g_cc.overflow == 0u);
    assert(g_cc.island_count == 3000u);
    assert(g_cc.max_area_px == 100u);
    assert(g_cc.free_top == CC_MAX_SLOTS);
    printf("PASS test_slot_recycling_beyond_max_slots: isl=%u free_top=%u\n",
           g_cc.island_count, g_cc.free_top);
}

static void test_noise_filter_and_micro_fallback(void)
{
    /* 1 big island + 40 2-px specks -> only 1 counted island */
    cc_reset(&g_cc);
    for (unsigned y = 100u; y < 200u; y++) {
        cc_add_run(&g_cc, 100u, 200u);
        cc_end_row(&g_cc, y);
    }
    cc_end_row(&g_cc, 200u);
    for (unsigned k = 0u; k < 40u; k++) {
        cc_add_run(&g_cc, 500u + k * 20u, 502u + k * 20u);
    }
    cc_end_row(&g_cc, 250u);
    cc_end_row(&g_cc, 251u);
    cc_finish(&g_cc);
    assert(g_cc.island_count == 1u && g_cc.max_area_px == 10000u);
    assert(g_cc.free_top == CC_MAX_SLOTS);

    /* Non-empty layer with only one 2-px speck -> fallback island_count == 1 */
    cc_reset(&g_cc);
    cc_add_run(&g_cc, 100u, 102u);
    cc_end_row(&g_cc, 10u);
    cc_finish(&g_cc);
    assert(g_cc.island_count == 1u && g_cc.max_area_px == 2u);
    assert(g_cc.free_top == CC_MAX_SLOTS);
    printf("PASS test_noise_filter_and_micro_fallback (min_px=%u)\n", g_cc.min_island_px);
}

static void test_row_run_overflow_safe(void)
{
    /* 2000 disjoint 1-px runs on a single scanline (> CC_MAX_ROW_RUNS = 1024) */
    cc_reset(&g_cc);
    g_cc.min_island_px = 1u;
    for (unsigned k = 0u; k < 2000u; k++)
        cc_add_run(&g_cc, k * 3u, k * 3u + 1u);
    cc_end_row(&g_cc, 50u);
    cc_end_row(&g_cc, 51u);
    cc_finish(&g_cc);
    assert(g_cc.overflow == 1u);
    assert(g_cc.island_count == CC_MAX_ROW_RUNS);
    assert(g_cc.max_area_px > 1000u); /* conservative coalesced tail never underestimates */
    assert(g_cc.free_top == CC_MAX_SLOTS);
    printf("PASS test_row_run_overflow_safe: overflow=%u isl=%u max_px=%u\n",
           g_cc.overflow, g_cc.island_count, g_cc.max_area_px);
}

static void bench_realistic_dense_layer(void)
{
    /* 100 supports + 2 solid bodies across full native LCD height */
    struct timespec t0, t1;
    struct seg segs[104];
    unsigned ns = 0u;
    for (unsigned k = 0u; k < 50u; k++) {
        unsigned x = 100u + k * (SG_LCD_W - 200u) / 50u;
        segs[ns++] = (struct seg){x, x + 28u, 124u};
    }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    cc_reset(&g_cc);
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        if (y >= 400u && y < SG_LCD_H - 400u) {
            for (unsigned i = 0u; i < ns; i++)
                cc_add_run(&g_cc, segs[i].x0, segs[i].x1);
        }
        cc_end_row(&g_cc, y);
    }
    cc_finish(&g_cc);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = ((double)(t1.tv_sec - t0.tv_sec) * 1e3) + ((double)(t1.tv_nsec - t0.tv_nsec) * 1e-6);
    assert(g_cc.island_count == 50u && g_cc.overflow == 0u && g_cc.free_top == CC_MAX_SLOTS);
    assert(sizeof(struct lp_cc) <= 65536u);
    printf("PASS bench_realistic_dense_layer (%ux%u): sizeof(lp_cc)=%zu B, 50-col full-height=%.2f ms (host)\n",
           SG_LCD_W, SG_LCD_H, sizeof(struct lp_cc), ms);
}

static void test_cavities_ring_vent_cslot_and_concentric(void)
{
    /* 1. Closed hollow square ring crossing HALF_W: outer 30x30 mm, inner cavity 20x20 mm = 4.00 cm^2 */
    unsigned ow = (unsigned)(30.0 / PX_MM_X + 0.5), oh = (unsigned)(30.0 / PX_MM_Y + 0.5);
    unsigned iw = (unsigned)(20.0 / PX_MM_X + 0.5), ih = (unsigned)(20.0 / PX_MM_Y + 0.5);
    unsigned ox0 = HALF_W - ow / 2u, ox1 = ox0 + ow;
    unsigned ix0 = HALF_W - iw / 2u, ix1 = ix0 + iw;
    unsigned oy0 = SG_LCD_H / 2u - oh / 2u, oy1 = oy0 + oh;
    unsigned iy0 = SG_LCD_H / 2u - ih / 2u, iy1 = iy0 + ih;
    double max_c = 0, tot_c = 0, cym0 = 0, cym1 = 0;
    int ccnt = 0;

    /* Case A: 100% closed ring */
    cc_reset(&g_cc);
    cav_reset(&g_cav);
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        if (y >= oy0 && y < oy1) {
            if (y >= iy0 && y < iy1) {
                cc_add_run(&g_cc, ox0, ix0);
                cc_add_run(&g_cc, ix1, ox1);
            } else {
                cc_add_run(&g_cc, ox0, ox1);
            }
        }
        cav_end_row(&g_cav, g_cc.runs[g_cc.cur_buf], g_cc.ncurr, y);
        cc_end_row(&g_cc, y);
    }
    cav_finish(&g_cav);
    cc_finish(&g_cc);
    cav_metrics(&g_cav, &max_c, &tot_c, &ccnt, &cym0, &cym1);
    assert(ccnt == 1 && g_cav.overflow == 0u && g_cav.free_top == CC_CAV_MAX_SLOTS);
    assert(fabs(max_c - 4.0) < 0.08 && fabs(tot_c - max_c) < 1e-9);
    assert(fabs(cym1 - (double)(iy1 - 1u) / (double)(SG_LCD_H - 1u)) < 1e-4);

    /* Case B: 1-pixel vertical vent gap in top wall (C-slot / vented) -> 0 closed cavities! */
    cc_reset(&g_cc);
    cav_reset(&g_cav);
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        if (y >= oy0 && y < oy1) {
            if (y >= iy0 && y < iy1) {
                cc_add_run(&g_cc, ox0, ix0);
                cc_add_run(&g_cc, ix1, ox1);
            } else if (y < iy0) {
                cc_add_run(&g_cc, ox0, HALF_W);
                cc_add_run(&g_cc, HALF_W + 1u, ox1);
            } else {
                cc_add_run(&g_cc, ox0, ox1);
            }
        }
        cav_end_row(&g_cav, g_cc.runs[g_cc.cur_buf], g_cc.ncurr, y);
        cc_end_row(&g_cc, y);
    }
    cav_finish(&g_cav);
    cc_finish(&g_cc);
    cav_metrics(&g_cav, &max_c, &tot_c, &ccnt, &cym0, &cym1);
    assert(ccnt == 0 && max_c == 0.0 && g_cav.free_top == CC_CAV_MAX_SLOTS);

    /* Case C: Concentric double ring (outer cavity + inner cavity -> cav_cnt == 2) */
    unsigned mw = (unsigned)(12.0 / PX_MM_X + 0.5), mh = (unsigned)(12.0 / PX_MM_Y + 0.5);
    unsigned kw = (unsigned)(6.0 / PX_MM_X + 0.5),  kh = (unsigned)(6.0 / PX_MM_Y + 0.5);
    unsigned mx0 = HALF_W - mw / 2u, mx1 = mx0 + mw, my0 = SG_LCD_H / 2u - mh / 2u, my1 = my0 + mh;
    unsigned kx0 = HALF_W - kw / 2u, kx1 = kx0 + kw, ky0 = SG_LCD_H / 2u - kh / 2u, ky1 = ky0 + kh;
    cc_reset(&g_cc);
    cav_reset(&g_cav);
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        if (y >= oy0 && y < oy1) {
            if (y >= ky0 && y < ky1) {
                cc_add_run(&g_cc, ox0, ix0);
                cc_add_run(&g_cc, mx0, kx0);
                cc_add_run(&g_cc, kx1, mx1);
                cc_add_run(&g_cc, ix1, ox1);
            } else if (y >= my0 && y < my1) {
                cc_add_run(&g_cc, ox0, ix0);
                cc_add_run(&g_cc, mx0, mx1);
                cc_add_run(&g_cc, ix1, ox1);
            } else if (y >= iy0 && y < iy1) {
                cc_add_run(&g_cc, ox0, ix0);
                cc_add_run(&g_cc, ix1, ox1);
            } else {
                cc_add_run(&g_cc, ox0, ox1);
            }
        }
        cav_end_row(&g_cav, g_cc.runs[g_cc.cur_buf], g_cc.ncurr, y);
        cc_end_row(&g_cc, y);
    }
    cav_finish(&g_cav);
    cc_finish(&g_cc);
    cav_metrics(&g_cav, &max_c, &tot_c, &ccnt, &cym0, &cym1);
    assert(ccnt == 2 && max_c > 2.4 && max_c < 2.7 && tot_c > 2.8 && tot_c < 3.1);
    assert(g_cav.free_top == CC_CAV_MAX_SLOTS);

    /* Case D: Empty frame fast-path */
    cc_reset(&g_cc);
    cav_reset(&g_cav);
    for (unsigned y = 0u; y < SG_LCD_H; y++) {
        cav_end_row(&g_cav, g_cc.runs[g_cc.cur_buf], g_cc.ncurr, y);
        cc_end_row(&g_cc, y);
    }
    cav_finish(&g_cav);
    cc_finish(&g_cc);
    cav_metrics(&g_cav, &max_c, &tot_c, &ccnt, &cym0, &cym1);
    assert(ccnt == 0 && max_c == 0.0 && g_cav.free_top == CC_CAV_MAX_SLOTS);

    printf("PASS test_cavities_ring_vent_cslot_and_concentric: sizeof(lp_cav)=%zu B\n", sizeof(struct lp_cav));
}

int main(void)
{
    test_empty_layer();
    test_single_monolith_crossing_halfrow_seam();
    test_30_supports_vs_10cm2_monolith();
    test_u_shape_ring_comb_and_diagonal();
    test_slot_recycling_beyond_max_slots();
    test_noise_filter_and_micro_fallback();
    test_row_run_overflow_safe();
    test_cavities_ring_vent_cslot_and_concentric();
    bench_realistic_dense_layer();
    printf("ALL SGLAYER CC UNIT TESTS PASSED (%ux%u, min_px=%u)!\n",
           SG_LCD_W, SG_LCD_H, cc_default_min_px());
    return 0;
}
