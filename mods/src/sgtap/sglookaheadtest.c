/*
 * sglookaheadtest.c - Host ASan/UBSan tests for sglookahead.h (.goo V3.0 + .lumen FPGA RLE + MULTI_SECTOR).
 * Compile & run:
 *   gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sglookaheadtest_12k mods/src/sgtap/sglookaheadtest.c -lm && /tmp/sglookaheadtest_12k
 *   (Optional: pass a real .goo path as argv[1] to scan and verify every layer.)
 */
#define _LARGEFILE64_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <assert.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#include "sglookahead.h"
#include "sglumen/sglumen_rle.h"

typedef struct {
    const uint8_t *data;
    size_t         len;
    size_t         max_chunk;
} mem_io_t;

static long mem_read_cb(void *io, uint64_t off, void *buf, size_t len)
{
    mem_io_t *m = (mem_io_t *)io;
    if (off >= m->len)
        return 0;
    size_t avail = m->len - (size_t)off;
    size_t n = len < avail ? len : avail;
    if (m->max_chunk && n > m->max_chunk)
        n = m->max_chunk;
    memcpy(buf, m->data + (size_t)off, n);
    return (long)n;
}

typedef struct {
    uint8_t *buf;
    size_t   len;
    size_t   cap;
} vec_t;

static void vec_push(vec_t *v, uint8_t b)
{
    if (v->len == v->cap) {
        size_t ncap = v->cap ? v->cap * 2u : 4096u;
        uint8_t *nb = (uint8_t *)realloc(v->buf, ncap);
        assert(nb != NULL);
        v->buf = nb;
        v->cap = ncap;
    }
    v->buf[v->len++] = b;
}

static int vec_write_cb(void *ctx, const uint8_t *data, size_t len)
{
    vec_t *v = (vec_t *)ctx;
    for (size_t i = 0; i < len; i++)
        vec_push(v, data[i]);
    return 0;
}

static void be16_put(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void be32_put(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static void bef32_put(uint8_t *p, float v)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    be32_put(p, u);
}

static void goo_emit_bw(vec_t *v, int white, uint32_t len)
{
    uint8_t tag = white ? 0xC0u : 0x00u;
    while (len > 0u) {
        uint32_t n = len > 0x0FFFFFFFu ? 0x0FFFFFFFu : len;
        if (n <= 15u) {
            vec_push(v, (uint8_t)(tag | n));
        } else if (n <= 4095u) {
            vec_push(v, (uint8_t)(tag | 0x10u | (n & 0x0Fu)));
            vec_push(v, (uint8_t)((n >> 4) & 0xFFu));
        } else if (n <= 1048575u) {
            vec_push(v, (uint8_t)(tag | 0x20u | (n & 0x0Fu)));
            vec_push(v, (uint8_t)((n >> 12) & 0xFFu));
            vec_push(v, (uint8_t)((n >> 4) & 0xFFu));
        } else {
            vec_push(v, (uint8_t)(tag | 0x30u | (n & 0x0Fu)));
            vec_push(v, (uint8_t)((n >> 20) & 0xFFu));
            vec_push(v, (uint8_t)((n >> 12) & 0xFFu));
            vec_push(v, (uint8_t)((n >> 4) & 0xFFu));
        }
        len -= n;
    }
}

static void goo_emit_gray(vec_t *v, uint8_t gray, uint32_t len)
{
    while (len > 0u) {
        uint32_t n = len > 0x0FFFFFFFu ? 0x0FFFFFFFu : len;
        if (n <= 15u) {
            vec_push(v, (uint8_t)(0x40u | n));
            vec_push(v, gray);
        } else if (n <= 4095u) {
            vec_push(v, (uint8_t)(0x50u | (n & 0x0Fu)));
            vec_push(v, gray);
            vec_push(v, (uint8_t)((n >> 4) & 0xFFu));
        } else if (n <= 1048575u) {
            vec_push(v, (uint8_t)(0x60u | (n & 0x0Fu)));
            vec_push(v, gray);
            vec_push(v, (uint8_t)((n >> 12) & 0xFFu));
            vec_push(v, (uint8_t)((n >> 4) & 0xFFu));
        } else {
            vec_push(v, (uint8_t)(0x70u | (n & 0x0Fu)));
            vec_push(v, gray);
            vec_push(v, (uint8_t)((n >> 20) & 0xFFu));
            vec_push(v, (uint8_t)((n >> 12) & 0xFFu));
            vec_push(v, (uint8_t)((n >> 4) & 0xFFu));
        }
        len -= n;
    }
}

static void goo_wrap_layer(vec_t *out, const uint8_t *rle, size_t rle_len,
                           float z_mm, float expo_s, float wait_s, int bad_marker, int bad_chk)
{
    uint8_t lhdr[70];
    uint8_t sum = 0u;
    uint32_t data_size = (uint32_t)(rle_len + 2u);
    memset(lhdr, 0, sizeof lhdr);
    bef32_put(lhdr + 6, z_mm);
    bef32_put(lhdr + 10, expo_s);
    bef32_put(lhdr + 26, wait_s);
    be32_put(lhdr + 66, data_size);
    vec_write_cb(out, lhdr, sizeof lhdr);
    vec_push(out, bad_marker ? 0x44u : 0x55u);
    for (size_t i = 0; i < rle_len; i++) {
        sum = (uint8_t)(sum + rle[i]);
        vec_push(out, rle[i]);
    }
    vec_push(out, bad_chk ? (uint8_t)(sum) : (uint8_t)(~sum));
    vec_push(out, 0x0Du);
    vec_push(out, 0x0Au);
}

static void fill_valid_hdr(uint8_t *hdr, uint32_t total_layers, uint32_t bot, uint16_t trans,
                           uint16_t w, uint16_t h)
{
    static const uint8_t magic_tail[8] = { 0x07, 0x00, 0x00, 0x00, 'D', 'L', 'P', 0x00 };
    memset(hdr, 0, SGLA_GOO_HDR_SZ);
    memcpy(hdr, "V3.0", 4);
    memcpy(hdr + 4, magic_tail, 8);
    be32_put(hdr + 0x2faee, total_layers);
    be16_put(hdr + 0x2faf2, w);
    be16_put(hdr + 0x2faf4, h);
    bef32_put(hdr + 0x2faf8, (float)SG_LCD_MM_W);
    bef32_put(hdr + 0x2fafc, (float)SG_LCD_MM_H);
    bef32_put(hdr + 0x2fb04, 0.05f);
    be32_put(hdr + 0x2fb2d, bot);
    be32_put(hdr + 0x2fb8e, SGLA_GOO_HDR_SZ);
    be16_put(hdr + 0x2fb93, trans);
}

/* Emit a rectangular frame (multiple disjoint rectangles and optional hollow interior)
 * directly to BOTH .goo RLE and FPGA half-row RLE via sgl_rle_enc_t. */
typedef struct {
    unsigned x0, x1, y0, y1;
    uint8_t  val;
} rect_t;

static uint8_t pixel_at_rects(const rect_t *rects, int nrect, unsigned x, unsigned y)
{
    uint8_t v = 0u;
    for (int i = 0; i < nrect; i++) {
        if (x >= rects[i].x0 && x < rects[i].x1 && y >= rects[i].y0 && y < rects[i].y1)
            v = rects[i].val;
    }
    return v;
}

static void encode_rects_both(const rect_t *rects, int nrect, vec_t *goo_rle, vec_t *fpga_rle)
{
    sgl_rle_enc_t enc;
    uint8_t cur_v = 0u;
    uint32_t cur_run = 0u;

    if (fpga_rle)
        sgl_rle_init(&enc, SG_LCD_W, SG_LCD_H, SG_RLE_MAXRUN, vec_write_cb, fpga_rle);

    for (unsigned y = 0; y < SG_LCD_H; y++) {
        /* Build sorted spans on row y by splitting at rectangle edges */
        unsigned xs[64];
        int nx = 0;
        xs[nx++] = 0u;
        xs[nx++] = SG_LCD_W;
        for (int i = 0; i < nrect; i++) {
            if (y >= rects[i].y0 && y < rects[i].y1) {
                if (nx + 2 <= 64) {
                    xs[nx++] = rects[i].x0;
                    xs[nx++] = rects[i].x1;
                }
            }
        }
        /* Insertion sort */
        for (int i = 1; i < nx; i++) {
            unsigned k = xs[i];
            int j = i - 1;
            while (j >= 0 && xs[j] > k) { xs[j + 1] = xs[j]; j--; }
            xs[j + 1] = k;
        }
        for (int i = 0; i + 1 < nx; i++) {
            unsigned a = xs[i], b = xs[i + 1];
            if (b <= a) continue;
            uint8_t v = pixel_at_rects(rects, nrect, a, y);
            uint32_t len = b - a;
            if (fpga_rle)
                assert(sgl_rle_emit(&enc, v, len) == 0);
            if (goo_rle) {
                if (cur_run == 0u) {
                    cur_v = v;
                    cur_run = len;
                } else if (v == cur_v) {
                    cur_run += len;
                } else {
                    if (cur_v == 0u) goo_emit_bw(goo_rle, 0, cur_run);
                    else if (cur_v == 255u) goo_emit_bw(goo_rle, 1, cur_run);
                    else goo_emit_gray(goo_rle, cur_v, cur_run);
                    cur_v = v;
                    cur_run = len;
                }
            }
        }
    }
    if (goo_rle && cur_run > 0u) {
        if (cur_v == 0u) goo_emit_bw(goo_rle, 0, cur_run);
        else if (cur_v == 255u) goo_emit_bw(goo_rle, 1, cur_run);
        else goo_emit_gray(goo_rle, cur_v, cur_run);
    }
    if (fpga_rle)
        assert(sgl_rle_finish(&enc) == 0);
}

static void test_hdr_validation(void)
{
    uint8_t *hdr = (uint8_t *)malloc(SGLA_GOO_HDR_SZ);
    sgla_goo_hdr_t parsed;
    assert(hdr != NULL);

    fill_valid_hdr(hdr, 120u, 5u, 4u, SG_LCD_W, SG_LCD_H);
    assert(sgla_parse_goo_hdr(hdr, SGLA_GOO_HDR_SZ, &parsed) == SGLA_OK);
    assert(parsed.total_layers == 120u && parsed.bot_layers == 5u && parsed.trans_layers == 4u);
    assert(parsed.x_res == SG_LCD_W && parsed.y_res == SG_LCD_H);

    assert(sgla_parse_goo_hdr(hdr, SGLA_GOO_HDR_SZ - 1u, &parsed) == SGLA_ERR_BAD_HDR);

    hdr[0] = 'X';
    assert(sgla_parse_goo_hdr(hdr, SGLA_GOO_HDR_SZ, &parsed) == SGLA_ERR_BAD_HDR);

    fill_valid_hdr(hdr, 120u, 5u, 4u, SG_LCD_W, SG_LCD_H);
    memcpy(hdr + 0x0c, "CFWLUM deadbeef", 15);
    assert(sgla_parse_goo_hdr(hdr, SGLA_GOO_HDR_SZ, &parsed) == SGLA_ERR_CFWLUM);

    fill_valid_hdr(hdr, 120u, 5u, 4u, SG_LCD_W - 2u, SG_LCD_H);
    assert(sgla_parse_goo_hdr(hdr, SGLA_GOO_HDR_SZ, &parsed) == SGLA_ERR_RES_MISMATCH);

    free(hdr);
    printf("  [ok] .goo header validation (valid, short, magic, CFWLUM, res mismatch)\n");
}

static void test_opcodes_and_chunking(void)
{
    /* Exercise 0x00 (modes 0..3), 0xC0 (modes 0..3), 0x40 (AA < 18 vs >= 18, modes 0..3),
     * and 0x80..0xbf delta opcodes (+1px, -1px, +run, -run) with 3-byte read chunks! */
    const uint64_t total_px = (uint64_t)SG_LCD_W * (uint64_t)SG_LCD_H;
    vec_t rle = {0}, file = {0};
    uint64_t emitted = 0u;
    uint64_t expected_lit = 0u;

    /* Row 0: test short black (mode 0), mode 1 white, mode 2 black, gray AA<18, gray>=18, delta */
    goo_emit_bw(&rle, 0, 10u); emitted += 10u; /* mode 0 */
    goo_emit_bw(&rle, 1, 200u); emitted += 200u; expected_lit += 200u; /* mode 1 */
    goo_emit_gray(&rle, 10u, 100u); emitted += 100u; /* val7 = (5*124)/127 = 4 < 8 => unlit */
    goo_emit_gray(&rle, 20u, 50u); emitted += 50u; expected_lit += 50u; /* val7 = (10*124)/127 = 9 >= 8 => lit */
    /* prev is 20: delta +10 (0x8a, run=1 => val=30, lit) */
    vec_push(&rle, 0x8Au); emitted += 1u; expected_lit += 1u;
    /* prev is 30: delta -15 (0xaf, run=1 => val=15, val7=(7*124)/127=6 < 8, unlit) */
    vec_push(&rle, 0xAFu); emitted += 1u;
    /* prev is 15: delta +5 with run byte (0x95, 40 => val=20, lit) */
    vec_push(&rle, 0x95u); vec_push(&rle, 40u); emitted += 40u; expected_lit += 40u;
    /* prev is 20: delta -10 with run byte (0xba, 30 => val=10, unlit) */
    vec_push(&rle, 0xBAu); vec_push(&rle, 30u); emitted += 30u;
    /* mode 2 white (5000 px) + mode 3 black (rest of frame, O(1) blank-row fast skip!) */
    goo_emit_bw(&rle, 1, 5000u); emitted += 5000u; expected_lit += 5000u;
    goo_emit_bw(&rle, 0, (uint32_t)(total_px - emitted));

    goo_wrap_layer(&file, rle.buf, rle.len, 0.05f, 2.5f, 1.0f, 0, 0);

    sgla_ctx_t *ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
    assert(ctx != NULL);
    mem_io_t io = { file.buf, file.len, 3u }; /* tiny 3-byte chunk forces split opcodes */
    uint64_t off = 0u;
    sgla_layer_t out;
    assert(sgla_scan_goo_layer(mem_read_cb, &io, file.len, &off, 0u, ctx, &out) == SGLA_OK);
    assert(off == file.len);

    double area_cm2 = (SG_LCD_MM_W * SG_LCD_MM_H) / 100.0;
    double expect_cm2 = area_cm2 * (double)expected_lit / (double)total_px;
    assert(fabs(out.cm2 - expect_cm2) < 0.001);
    assert(out.isl_cnt == 4); /* 200 px white, 50+1 px gray/delta, 40 px delta, 5000 px white */
    assert(fabs(out.expo_s - 2.5f) < 1e-4);
    assert(fabs(out.wait_s - 1.0f) < 1e-4);
    assert(fabs(out.z_mm - 0.05f) < 1e-4);

    /* Mode 3 white > 1,048,575 px check */
    vec_t rle2 = {0}, file2 = {0};
    goo_emit_bw(&rle2, 0, 1000u);
    goo_emit_bw(&rle2, 1, 1200000u);
    goo_emit_bw(&rle2, 0, (uint32_t)(total_px - 1201000u));
    goo_wrap_layer(&file2, rle2.buf, rle2.len, 0.10f, 2.0f, 0.5f, 0, 0);
    mem_io_t io2 = { file2.buf, file2.len, 2u };
    off = 0u;
    assert(sgla_scan_goo_layer(mem_read_cb, &io2, file2.len, &off, 1u, ctx, &out) == SGLA_OK);
    double expect_cm2_2 = area_cm2 * 1200000.0 / (double)total_px;
    assert(fabs(out.cm2 - expect_cm2_2) < 0.001);

    free(ctx);
    free(rle.buf); free(file.buf);
    free(rle2.buf); free(file2.buf);
    printf("  [ok] .goo RLE opcodes (0x00/0xC0/0x40/0x80..0xbf, modes 0..3, 2-3B chunks)\n");
}

static void test_goo_vs_lumen_parity(void)
{
    /* Complex frame: 1 hollow ring (closed cavity) + 1 solid island + 1 AA-edge pad */
    const unsigned ox = SG_LCD_W / 4u, oy = SG_LCD_H / 4u;
    const rect_t rects[] = {
        { ox, ox + 1200u, oy, oy + 1200u, 255u },             /* outer ring wall */
        { ox + 300u, ox + 900u, oy + 300u, oy + 900u, 0u },   /* inner cavity (unlit) */
        { ox + 2000u, ox + 2600u, oy + 100u, oy + 500u, 255u }, /* solid island */
        { ox + 2000u, ox + 2600u, oy + 500u, oy + 540u, 100u }, /* lit AA fringe */
        { ox + 2000u, ox + 2600u, oy + 540u, oy + 560u, 10u },  /* sub-threshold AA (ignored) */
    };
    vec_t goo_rle = {0}, goo_file = {0}, fpga_rle = {0};
    encode_rects_both(rects, (int)(sizeof rects / sizeof rects[0]), &goo_rle, &fpga_rle);
    /* Append trailing zero padding (like real stock/FPGA streams) to verify it is ignored */
    for (int i = 0; i < 64; i++) vec_push(&fpga_rle, 0x00u);
    goo_wrap_layer(&goo_file, goo_rle.buf, goo_rle.len, 0.25f, 2.0f, 0.5f, 0, 0);

    sgla_ctx_t *ctx_g = (sgla_ctx_t *)calloc(1, sizeof *ctx_g);
    sgla_ctx_t *ctx_l = (sgla_ctx_t *)calloc(1, sizeof *ctx_l);
    assert(ctx_g && ctx_l);

    mem_io_t io = { goo_file.buf, goo_file.len, 0u };
    uint64_t off = 0u;
    sgla_layer_t lg, ll;
    assert(sgla_scan_goo_layer(mem_read_cb, &io, goo_file.len, &off, 4u, ctx_g, &lg) == SGLA_OK);
    assert(sgla_scan_fpga_rle_buf(fpga_rle.buf, fpga_rle.len, 4u, 0.25f, 2.0f, 0.5f, ctx_l, &ll) == SGLA_OK);

    assert(fabs(lg.cm2 - ll.cm2) < 0.01);
    assert(lg.isl_cnt == 2 && ll.isl_cnt == 2);
    assert(lg.cav_cnt == 1 && ll.cav_cnt == 1);
    assert(fabs(lg.max_isl_cm2 - ll.max_isl_cm2) < 0.01);
    assert(fabs(lg.max_cav_cm2 - ll.max_cav_cm2) < 0.01);
    assert(fabs(lg.ymin - ll.ymin) < 0.001);
    assert(fabs(lg.ymax - ll.ymax) < 0.001);
    assert(fabs(lg.chord_mm - ll.chord_mm) < 0.05);
    assert(lg.zones == ll.zones);

    free(ctx_g); free(ctx_l);
    free(goo_rle.buf); free(goo_file.buf); free(fpga_rle.buf);
    printf("  [ok] .goo vs .lumen FPGA RLE parity (cm2=%.3f isl=%d cav=%d chord=%.2fmm)\n",
           lg.cm2, lg.isl_cnt, lg.cav_cnt, lg.chord_mm);
}

static void test_lumen_multi_sector(void)
{
    const rect_t s0[] = { { 400u, 1400u, 400u, 1000u, 255u } };
    const rect_t s1[] = { { 3000u, 4000u, 2000u, 2600u, 255u } };
    const rect_t s_next[] = {
        { 400u, 1400u, 400u, 1000u, 255u },
        { 3000u, 4000u, 2000u, 2600u, 255u },
        { 5000u, 6000u, 1000u, 1800u, 255u }, /* new area on layer 1 */
    };
    vec_t r0 = {0}, r1 = {0}, rn = {0};
    encode_rects_both(s0, 1, NULL, &r0);
    encode_rects_both(s1, 1, NULL, &r1);
    encode_rects_both(s_next, 3, NULL, &rn);

    sgla_ctx_t *ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
    assert(ctx != NULL);
    const uint8_t *bufs[2] = { r0.buf, r1.buf };
    size_t lens[2] = { r0.len, r1.len };
    sgla_layer_t l0, l1;
    assert(sgla_scan_fpga_rle_multi(bufs, lens, 2, 0u, 0.05f, 2.0f, 0.5f, ctx, &l0) == SGLA_OK);
    assert(l0.isl_cnt == 2);
    assert(l0.cm2 > 0.2);

    assert(sgla_scan_fpga_rle_buf(rn.buf, rn.len, 1u, 0.10f, 2.0f, 0.5f, ctx, &l1) == SGLA_OK);
    assert(l1.isl_cnt == 3);
    assert(l1.new_area_cm2 > 0.1);
    assert(l1.overlap_ratio > 0.5 && l1.overlap_ratio < 0.85);

    free(ctx);
    free(r0.buf); free(r1.buf); free(rn.buf);
    printf("  [ok] .lumen MULTI_SECTOR union & 2.5D diff (L0 cm2=%.2f L1 new=%.2f ovl=%.2f)\n",
           l0.cm2, l1.new_area_cm2, l1.overlap_ratio);
}

static void test_window_classifier_25d(void)
{
    sgla_ctx_t *ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
    sgla_layer_t ring[SGLA_RING_CAP];
    sgla_window_t win;
    assert(ctx != NULL);
    memset(ring, 0, sizeof ring);

    /* Build 16 synthetic layers:
     * L0..3: raft (big solid slab)
     * L4..7: 4 thin support shafts
     * L8..9: support tips (small islands)
     * L10..11: model overhang jump (wide bridged block)
     * L12..15: persistent closed hollow ring cavity (suction cup) */
    const unsigned cx = SG_LCD_W / 2u, cy = SG_LCD_H / 2u;
    const rect_t raft[] = { { cx - 2000u, cx + 2000u, cy - 1000u, cy + 1000u, 255u } };
    const rect_t shafts[] = {
        { cx - 1000u, cx - 900u, cy - 500u, cy - 400u, 255u },
        { cx + 900u,  cx + 1000u, cy - 500u, cy - 400u, 255u },
        { cx - 1000u, cx - 900u, cy + 400u, cy + 500u, 255u },
        { cx + 900u,  cx + 1000u, cy + 400u, cy + 500u, 255u },
    };
    const rect_t overhang[] = { { cx - 1800u, cx + 1800u, cy - 800u, cy + 800u, 255u } };
    const rect_t cup[] = {
        { cx - 1500u, cx + 1500u, cy - 1000u, cy + 1000u, 255u },
        { cx - 900u,  cx + 900u,  cy - 600u,  cy + 600u,  0u },
    };

    for (int L = 0; L < 16; L++) {
        vec_t rle = {0};
        sgla_layer_t e;
        if (L <= 3) encode_rects_both(raft, 1, NULL, &rle);
        else if (L <= 9) encode_rects_both(shafts, 4, NULL, &rle);
        else if (L <= 11) encode_rects_both(overhang, 1, NULL, &rle);
        else encode_rects_both(cup, 2, NULL, &rle);
        assert(sgla_scan_fpga_rle_buf(rle.buf, rle.len, (uint32_t)L, (float)(L + 1) * 0.05f, 2.0f, 0.5f, ctx, &e) == SGLA_OK);
        ring[(unsigned)L & (SGLA_RING_CAP - 1u)] = e;
        free(rle.buf);
    }

    sgla_analyze_window(ring, SGLA_RING_CAP, 1, 15, 2, 3, &win);
    assert(win.raft_exit_layer == -1 && (win.flags & SGLA_F_RAFT_EXIT_SOON) == 0u);

    sgla_analyze_window(ring, SGLA_RING_CAP, 1, 15, 2, 0, &win);
    assert(win.raft_exit_layer == 4);
    assert((win.flags & SGLA_F_RAFT_EXIT_SOON) != 0u);

    sgla_analyze_window(ring, SGLA_RING_CAP, 8, 15, 2, 0, &win);
    assert((win.flags & SGLA_F_NECK_AHEAD) != 0u);
    assert((win.flags & SGLA_F_OVERHANG_AHEAD) != 0u);
    assert((win.flags & SGLA_F_AREA_JUMP_AHEAD) != 0u);

    sgla_analyze_window(ring, SGLA_RING_CAP, 12, 15, 2, 0, &win);
    assert((win.flags & SGLA_F_CAV_PERSIST) != 0u);

    free(ctx);
    printf("  [ok] 2.5D window classifier (raft_exit=4, neck, overhang, jump, cav_persist)\n");
}

static void test_malformed_inputs(void)
{
    sgla_ctx_t *ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
    sgla_layer_t out;
    assert(ctx != NULL);

    /* Bad marker */
    {
        vec_t rle = {0}, file = {0};
        goo_emit_bw(&rle, 0, SG_LCD_W * SG_LCD_H);
        goo_wrap_layer(&file, rle.buf, rle.len, 0.05f, 2.0f, 0.5f, 1, 0);
        mem_io_t io = { file.buf, file.len, 0u };
        uint64_t off = 0u;
        assert(sgla_scan_goo_layer(mem_read_cb, &io, file.len, &off, 0u, ctx, &out) == SGLA_ERR_MARKER);
        free(rle.buf); free(file.buf);
    }
    /* Bad checksum */
    {
        vec_t rle = {0}, file = {0};
        goo_emit_bw(&rle, 0, SG_LCD_W * SG_LCD_H);
        goo_wrap_layer(&file, rle.buf, rle.len, 0.05f, 2.0f, 0.5f, 0, 1);
        mem_io_t io = { file.buf, file.len, 0u };
        uint64_t off = 0u;
        assert(sgla_scan_goo_layer(mem_read_cb, &io, file.len, &off, 0u, ctx, &out) == SGLA_ERR_CHECKSUM);
        free(rle.buf); free(file.buf);
    }
    /* Truncated file & data_size=0 & pixel overflow */
    {
        uint8_t tiny[72];
        memset(tiny, 0, sizeof tiny);
        mem_io_t io = { tiny, sizeof tiny, 0u };
        uint64_t off = 0u;
        assert(sgla_scan_goo_layer(mem_read_cb, &io, sizeof tiny, &off, 0u, ctx, &out) == SGLA_ERR_BOUNDS);
        off = 0u;
        assert(sgla_scan_goo_layer(mem_read_cb, &io, 20u, &off, 0u, ctx, &out) == SGLA_ERR_BOUNDS);
    }
    {
        vec_t rle = {0}, file = {0};
        goo_emit_bw(&rle, 0, SG_LCD_W * SG_LCD_H + 1u);
        goo_wrap_layer(&file, rle.buf, rle.len, 0.05f, 2.0f, 0.5f, 0, 0);
        mem_io_t io = { file.buf, file.len, 0u };
        uint64_t off = 0u;
        assert(sgla_scan_goo_layer(mem_read_cb, &io, file.len, &off, 0u, ctx, &out) == SGLA_ERR_RLE);
        free(rle.buf); free(file.buf);
    }
    /* Bad FPGA RLE (unexpected 0x00 mid-stream, truncated) */
    {
        const uint8_t bad_fpga[4] = { 0x80u, 10u, 0x00u, 5u };
        assert(sgla_scan_fpga_rle_buf(bad_fpga, sizeof bad_fpga, 0u, 0.05f, 2.0f, 0.5f, ctx, &out) == SGLA_ERR_RLE);
        assert(sgla_scan_fpga_rle_buf(bad_fpga, 2u, 0u, 0.05f, 2.0f, 0.5f, ctx, &out) == SGLA_ERR_RLE);
    }

    free(ctx);
    printf("  [ok] malformed/truncated .goo & FPGA RLE inputs rejected safely\n");
}

static void le32_put(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void lef32_put(uint8_t *p, float v)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    le32_put(p, u);
}

static void ctb_emit_run(vec_t *v, uint8_t val7, uint32_t run)
{
    val7 &= 0x7Fu;
    while (run > 0u) {
        if (run == 1u) {
            vec_push(v, val7);
            run = 0u;
        } else if (run <= 0x7Fu) {
            vec_push(v, (uint8_t)(0x80u | val7));
            vec_push(v, (uint8_t)run);
            run = 0u;
        } else if (run <= 0x3FFFu) {
            vec_push(v, (uint8_t)(0x80u | val7));
            vec_push(v, (uint8_t)(0x80u | ((run >> 8) & 0x3Fu)));
            vec_push(v, (uint8_t)(run & 0xFFu));
            run = 0u;
        } else if (run <= 0x1FFFFFu) {
            vec_push(v, (uint8_t)(0x80u | val7));
            vec_push(v, (uint8_t)(0xC0u | ((run >> 16) & 0x1Fu)));
            vec_push(v, (uint8_t)((run >> 8) & 0xFFu));
            vec_push(v, (uint8_t)(run & 0xFFu));
            run = 0u;
        } else {
            uint32_t n = run > 0x0FFFFFFFu ? 0x0FFFFFFFu : run;
            vec_push(v, (uint8_t)(0x80u | val7));
            vec_push(v, (uint8_t)(0xE0u | ((n >> 24) & 0x0Fu)));
            vec_push(v, (uint8_t)((n >> 16) & 0xFFu));
            vec_push(v, (uint8_t)((n >> 8) & 0xFFu));
            vec_push(v, (uint8_t)(n & 0xFFu));
            run -= n;
        }
    }
}

static void encode_rects_ctb(const rect_t *rects, int nrect, vec_t *ctb_rle)
{
    uint8_t cur_v = 0u;
    uint32_t cur_run = 0u;
    for (unsigned y = 0; y < SG_LCD_H; y++) {
        unsigned xs[64];
        int nx = 0;
        xs[nx++] = 0u;
        xs[nx++] = SG_LCD_W;
        for (int i = 0; i < nrect; i++) {
            if (y >= rects[i].y0 && y < rects[i].y1 && nx + 2 <= 64) {
                xs[nx++] = rects[i].x0;
                xs[nx++] = rects[i].x1;
            }
        }
        for (int i = 1; i < nx; i++) {
            unsigned k = xs[i];
            int j = i - 1;
            while (j >= 0 && xs[j] > k) { xs[j + 1] = xs[j]; j--; }
            xs[j + 1] = k;
        }
        for (int i = 0; i + 1 < nx; i++) {
            unsigned a = xs[i], b = xs[i + 1];
            if (b <= a) continue;
            uint8_t v7 = pixel_at_rects(rects, nrect, a, y) >> 1;
            uint32_t len = b - a;
            if (cur_run == 0u) {
                cur_v = v7;
                cur_run = len;
            } else if (v7 == cur_v) {
                cur_run += len;
            } else {
                ctb_emit_run(ctb_rle, cur_v, cur_run);
                cur_v = v7;
                cur_run = len;
            }
        }
    }
    if (cur_run > 0u)
        ctb_emit_run(ctb_rle, cur_v, cur_run);
}

static void ctb_xor_inplace(uint8_t *buf, size_t len, uint32_t key, uint32_t layer_idx)
{
    if (!key) return;
    uint32_t c = key * 0x2d83cdacu + 0xd8a83423u;
    uint32_t x = (layer_idx * 0x1e1530cdu + 0xec3d47cdu) * c;
    for (size_t i = 0; i < len; i++) {
        buf[i] ^= (uint8_t)(x >> ((i & 3u) * 8u));
        if ((i & 3u) == 3u)
            x += c;
    }
}

static void test_ctb_v234_and_xor(void)
{
    const rect_t r0[2] = {
        { 400u, 2200u, 300u, 1100u, 255u },
        { 800u, 1400u, 500u, 900u, 0u }       /* hollow cavity */
    };
    const rect_t r1[2] = {
        { 400u, 2200u, 300u, 1100u, 255u },
        { 3000u, 4500u, 1500u, 2400u, 200u }  /* overhang island */
    };
    const uint32_t keys[2] = { 0u, 0x13579BDFu };
    const uint32_t magics[2] = { 0x12fd0086u, 0x12fd0106u };

    /* 1. v5 encrypted CTB (0x12fd0019) must return SGLA_ERR_CTB_ENC cleanly */
    {
        uint8_t h[SGLA_CTB_HDR_SZ];
        sgla_ctb_hdr_t ch;
        memset(h, 0, sizeof h);
        le32_put(h + 0x00, 0x12fd0019u);
        assert(sgla_parse_ctb_hdr(h, sizeof h, 4096u, &ch) == SGLA_ERR_CTB_ENC);
        le32_put(h + 0x00, 0xDEADBEEFu);
        assert(sgla_parse_ctb_hdr(h, sizeof h, 4096u, &ch) == SGLA_ERR_BAD_HDR);
    }

    /* 2. Full parity: CTB (unencrypted v3 & XOR-encrypted v4) vs FPGA RLE */
    for (int k = 0; k < 2; k++) {
        vec_t ctb0 = {0}, ctb1 = {0}, fpga0 = {0}, fpga1 = {0}, file = {0};
        sgla_ctx_t *ctx_c = (sgla_ctx_t *)calloc(1, sizeof *ctx_c);
        sgla_ctx_t *ctx_f = (sgla_ctx_t *)calloc(1, sizeof *ctx_f);
        sgla_ctb_hdr_t ch;
        sgla_layer_t ec0, ec1, ef0, ef1;
        uint8_t hdr[SGLA_CTB_HDR_SZ];
        uint8_t ldef0[SGLA_CTB_LDEF_SZ], ldef1[SGLA_CTB_LDEF_SZ];
        uint32_t tbl_off = SGLA_CTB_HDR_SZ;
        uint32_t off0, off1;

        assert(ctx_c && ctx_f);
        encode_rects_ctb(r0, 2, &ctb0);
        encode_rects_ctb(r1, 2, &ctb1);
        encode_rects_both(r0, 2, NULL, &fpga0);
        encode_rects_both(r1, 2, NULL, &fpga1);

        ctb_xor_inplace(ctb0.buf, ctb0.len, keys[k], 0u);
        ctb_xor_inplace(ctb1.buf, ctb1.len, keys[k], 1u);

        off0 = tbl_off + 2u * SGLA_CTB_LDEF_SZ;
        off1 = off0 + (uint32_t)ctb0.len;

        memset(hdr, 0, sizeof hdr);
        le32_put(hdr + 0x00, magics[k]);
        le32_put(hdr + 0x04, k == 0 ? 3u : 4u);
        lef32_put(hdr + 0x08, (float)SG_LCD_MM_W);
        lef32_put(hdr + 0x0c, (float)SG_LCD_MM_H);
        lef32_put(hdr + 0x20, 0.05f);
        le32_put(hdr + 0x30, 4u);
        le32_put(hdr + 0x34, SG_LCD_W);
        le32_put(hdr + 0x38, SG_LCD_H);
        le32_put(hdr + 0x40, tbl_off);
        le32_put(hdr + 0x44, 2u);
        le32_put(hdr + 0x64, keys[k]);

        memset(ldef0, 0, sizeof ldef0);
        lef32_put(ldef0 + 0, 0.05f);
        lef32_put(ldef0 + 4, 2.5f);
        lef32_put(ldef0 + 8, 1.0f);
        le32_put(ldef0 + 12, off0);
        le32_put(ldef0 + 16, (uint32_t)ctb0.len);

        memset(ldef1, 0, sizeof ldef1);
        lef32_put(ldef1 + 0, 0.10f);
        lef32_put(ldef1 + 4, 2.5f);
        lef32_put(ldef1 + 8, 1.0f);
        le32_put(ldef1 + 12, off1);
        le32_put(ldef1 + 16, (uint32_t)ctb1.len);

        vec_write_cb(&file, hdr, sizeof hdr);
        vec_write_cb(&file, ldef0, sizeof ldef0);
        vec_write_cb(&file, ldef1, sizeof ldef1);
        vec_write_cb(&file, ctb0.buf, ctb0.len);
        vec_write_cb(&file, ctb1.buf, ctb1.len);

        assert(sgla_parse_ctb_hdr(file.buf, SGLA_CTB_HDR_SZ, file.len, &ch) == SGLA_OK);
        assert(ch.total_layers == 2u && ch.enc_key == keys[k]);

        /* Force small chunked reads (37 bytes) to stress streaming XOR across buffer refills */
        mem_io_t io = { file.buf, file.len, 37u };
        assert(sgla_scan_ctb_layer(mem_read_cb, &io, file.len, &ch, 0u, ctx_c, &ec0) == SGLA_OK);
        assert(sgla_scan_ctb_layer(mem_read_cb, &io, file.len, &ch, 1u, ctx_c, &ec1) == SGLA_OK);

        assert(sgla_scan_fpga_rle_buf(fpga0.buf, fpga0.len, 0u, 0.05f, 2.5f, 1.0f, ctx_f, &ef0) == SGLA_OK);
        assert(sgla_scan_fpga_rle_buf(fpga1.buf, fpga1.len, 1u, 0.10f, 2.5f, 1.0f, ctx_f, &ef1) == SGLA_OK);

        assert(fabs(ec0.cm2 - ef0.cm2) < 1e-6);
        assert(fabs(ec0.ymin - ef0.ymin) < 1e-6);
        assert(fabs(ec0.ymax - ef0.ymax) < 1e-6);
        assert(fabs(ec0.max_cav_cm2 - ef0.max_cav_cm2) < 1e-6);
        assert(ec0.cav_cnt == ef0.cav_cnt && ec0.cav_cnt >= 1);

        assert(fabs(ec1.cm2 - ef1.cm2) < 1e-6);
        assert(fabs(ec1.new_area_cm2 - ef1.new_area_cm2) < 1e-6);
        assert(ec1.new_area_cm2 > 1.0);
        assert(ec1.isl_cnt == ef1.isl_cnt && ec1.isl_cnt == 2);

        free(ctb0.buf); free(ctb1.buf); free(fpga0.buf); free(fpga1.buf); free(file.buf);
        free(ctx_c); free(ctx_f);
    }
    printf("  [ok] .ctb v3/v4 (unencrypted + XOR keystream, 37-byte chunks) exact parity with FPGA RLE\n");
}

static long fd_read_cb(void *io, uint64_t off, void *buf, size_t len)
{
    int fd = *(int *)io;
    if (lseek64(fd, (off64_t)off, SEEK_SET) < 0)
        return -1;
    return (long)read(fd, buf, len);
}

static int scan_real_goo(const char *path)
{
    int fd = open64(path, O_RDONLY);
    struct stat64 st;
    uint8_t *hdr;
    sgla_goo_hdr_t gh;
    sgla_ctx_t *ctx;
    uint64_t off;
    double max_cm2 = 0.0, min_cm2 = 1e9;
    int rc;

    if (fd < 0 || fstat64(fd, &st) != 0) {
        fprintf(stderr, "cannot open %s\n", path);
        if (fd >= 0) close(fd);
        return 1;
    }
    hdr = (uint8_t *)malloc(SGLA_GOO_HDR_SZ);
    ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
    assert(hdr && ctx);
    rc = sgla_read_exact(fd_read_cb, &fd, 0u, hdr, SGLA_GOO_HDR_SZ);
    assert(rc == SGLA_OK);
    rc = sgla_parse_goo_hdr(hdr, SGLA_GOO_HDR_SZ, &gh);
    assert(rc == SGLA_OK);
    off = gh.first_layer_off;
    for (uint32_t L = 0; L < gh.total_layers; L++) {
        sgla_layer_t e;
        rc = sgla_scan_goo_layer(fd_read_cb, &fd, (uint64_t)st.st_size, &off, L, ctx, &e);
        if (rc != SGLA_OK) {
            fprintf(stderr, "layer %u failed rc=%d\n", L, rc);
            free(hdr); free(ctx); close(fd);
            return 1;
        }
        if (e.cm2 > max_cm2) max_cm2 = e.cm2;
        if (e.cm2 < min_cm2) min_cm2 = e.cm2;
    }
    printf("  [ok] real .goo scan: %s (%u layers, min=%.3f cm2, max=%.3f cm2)\n",
           path, gh.total_layers, min_cm2, max_cm2);
    free(hdr); free(ctx); close(fd);
    return 0;
}

int main(int argc, char **argv)
{
    printf("sglookaheadtest (%ux%u, %.2fx%.2f mm, maxrun=%u):\n",
           (unsigned)SG_LCD_W, (unsigned)SG_LCD_H, SG_LCD_MM_W, SG_LCD_MM_H, (unsigned)SG_RLE_MAXRUN);
    test_hdr_validation();
    test_opcodes_and_chunking();
    test_goo_vs_lumen_parity();
    test_lumen_multi_sector();
    test_window_classifier_25d();
    test_malformed_inputs();
    test_ctb_v234_and_xor();
    if (argc >= 2 && scan_real_goo(argv[1]) != 0)
        return 1;
    printf("ALL OK\n");
    return 0;
}
