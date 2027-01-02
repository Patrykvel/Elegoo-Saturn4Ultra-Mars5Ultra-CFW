/*
 * sglookahead.h - Pure C streaming Elegoo .goo V3.0 lookahead geometry & 2.5D classifier.
 * Reuses sglayer_cc.h (zero duplication of CC/cavity logic), zero POSIX/syscall deps,
 * zero strtol/strtoull/atoi/sscanf/scanf (glibc 2.28 clean), host-testable via sglookaheadtest.c.
 *
 * Matches stock chitu .goo RLE state machine (s4u12k_revB 0x6c664..0x6caa0):
 *   cmd = byte; type = cmd & 0xC0; mode = (cmd >> 4) & 3; lo = cmd & 0x0F.
 *   - 0x00 / 0xC0 (black=0 / white=255): run = lo | big-endian mode extra bytes (<<4, <<12, <<20)
 *   - 0x40 (explicit gray): first extra byte = gray8, then mode extra bytes for run
 *   - 0x80 (delta): val = prev +/- lo (bit 5: 0=+, 1=-); bit 4: 0 => run=1, 1 => next byte is run
 */
#ifndef SGLOOKAHEAD_H
#define SGLOOKAHEAD_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "sglayer_cc.h"

#define SGLA_GOO_HDR_SZ        0x2FB95u
#define SGLA_CTB_HDR_SZ        0x68u
#define SGLA_CTB_LDEF_SZ       36u
#define SGLA_W                 640u
#define SGLA_H                 360u
#define SGLA_MASK_BITS         (SGLA_W * SGLA_H)
#define SGLA_MASK_BYTES        (SGLA_MASK_BITS / 8u)
#define SGLA_NBAND             16u
#define SGLA_MIN_VAL           8u
#define SGLA_RING_CAP          16u     /* power of 2 */
#define SGLA_AHEAD             8
#define SGLA_IO_BUF_SZ         8192u

#define SGLA_F_RAFT_EXIT_SOON  (1u << 0)
#define SGLA_F_NECK_AHEAD      (1u << 1)
#define SGLA_F_OVERHANG_AHEAD  (1u << 2)
#define SGLA_F_CAV_PERSIST     (1u << 3)
#define SGLA_F_AREA_JUMP_AHEAD (1u << 4)

#define SGLA_OK                0
#define SGLA_ERR_BAD_HDR      (-1)
#define SGLA_ERR_CFWLUM       (-2)
#define SGLA_ERR_RES_MISMATCH (-3)
#define SGLA_ERR_IO           (-4)
#define SGLA_ERR_BOUNDS       (-5)
#define SGLA_ERR_MARKER       (-6)
#define SGLA_ERR_CHECKSUM     (-7)
#define SGLA_ERR_RLE          (-8)
#define SGLA_ERR_CTB_ENC      (-9)

/* Pure-C random-access read callback: return bytes read (>0), 0 on EOF, <0 on error. */
typedef long (*sgla_read_fn)(void *io, uint64_t off, void *buf, size_t len);

typedef struct {
    uint32_t total_layers;
    uint32_t bot_layers;
    uint32_t first_layer_off;
    uint16_t x_res;
    uint16_t y_res;
    uint16_t trans_layers;
    float    x_size_mm;
    float    y_size_mm;
    float    layer_h_mm;
} sgla_goo_hdr_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t total_layers;
    uint32_t bot_layers;
    uint32_t x_res;
    uint32_t y_res;
    uint32_t tbl_off;
    uint32_t enc_key;
    float    x_size_mm;
    float    y_size_mm;
    float    layer_h_mm;
} sgla_ctb_hdr_t;

typedef struct {
    int    layer;
    int    valid;
    float  z_mm;
    float  expo_s;
    float  wait_s;
    double cm2;
    double ymin;
    double ymax;
    double chord_mm;
    double mono;
    int    zones;
    double max_isl_cm2;
    double max_isl_ymin;
    double max_isl_ymax;
    int    isl_cnt;
    double max_cav_cm2;
    double tot_cav_cm2;
    double max_cav_ymin;
    double max_cav_ymax;
    int    cav_cnt;
    double peak_band_cm2;
    double new_area_cm2;
    double vanished_area_cm2;
    double overlap_ratio;
    int    cav_streak;
} sgla_layer_t;

typedef struct {
    unsigned flags;
    int      cur_layer;
    int      ahead_cnt;
    int      raft_exit_layer;   /* -1 if none detected in window */
    double   next_cm2;
    double   next_max_isl_cm2;
    double   next_ymax;
    double   next_new_area_cm2;
    double   peak_cm2_ahead;
} sgla_window_t;

typedef struct {
    struct lp_cc  cc;
    struct lp_cav cav;
    uint8_t       mask[2][SGLA_MASK_BYTES];
    int           cur_mask;
    int           has_prev;
    int           prev_cav_streak;
    uint8_t       io_buf[SGLA_IO_BUF_SZ];
} sgla_ctx_t;

static inline uint16_t sgla_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static inline uint32_t sgla_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

static inline float sgla_bef32(const uint8_t *p)
{
    uint32_t u = sgla_be32(p);
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

static inline uint32_t sgla_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline float sgla_lef32(const uint8_t *p)
{
    uint32_t u = sgla_le32(p);
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

static inline int sgla_read_exact(sgla_read_fn rfn, void *io, uint64_t off, uint8_t *buf, size_t len)
{
    size_t got = 0;
    while (got < len) {
        long r = rfn(io, off + (uint64_t)got, buf + got, len - got);
        if (r <= 0)
            return SGLA_ERR_IO;
        got += (size_t)r;
    }
    return SGLA_OK;
}

static inline int sgla_parse_goo_hdr(const uint8_t *hdr, size_t len, sgla_goo_hdr_t *out)
{
    static const uint8_t magic_tail[8] = { 0x07, 0x00, 0x00, 0x00, 'D', 'L', 'P', 0x00 };
    sgla_goo_hdr_t h;
    if (!hdr || !out || len < SGLA_GOO_HDR_SZ)
        return SGLA_ERR_BAD_HDR;
    if (memcmp(hdr, "V3.0", 4) != 0 || memcmp(hdr + 4, magic_tail, 8) != 0)
        return SGLA_ERR_BAD_HDR;
    if (memcmp(hdr + 0x0c, "CFWLUM ", 7) == 0)
        return SGLA_ERR_CFWLUM;
    memset(&h, 0, sizeof h);
    h.total_layers    = sgla_be32(hdr + 0x2faee);
    h.x_res           = sgla_be16(hdr + 0x2faf2);
    h.y_res           = sgla_be16(hdr + 0x2faf4);
    h.x_size_mm       = sgla_bef32(hdr + 0x2faf8);
    h.y_size_mm       = sgla_bef32(hdr + 0x2fafc);
    h.layer_h_mm      = sgla_bef32(hdr + 0x2fb04);
    h.bot_layers      = sgla_be32(hdr + 0x2fb2d);
    h.first_layer_off = sgla_be32(hdr + 0x2fb8e);
    h.trans_layers    = sgla_be16(hdr + 0x2fb93);
    if (h.total_layers == 0u || h.first_layer_off < SGLA_GOO_HDR_SZ)
        return SGLA_ERR_BAD_HDR;
    if (h.x_res != SG_LCD_W || h.y_res != SG_LCD_H)
        return SGLA_ERR_RES_MISMATCH;
    *out = h;
    return SGLA_OK;
}

static inline int sgla_parse_ctb_hdr(const uint8_t *hdr, size_t len, uint64_t file_size, sgla_ctb_hdr_t *out)
{
    sgla_ctb_hdr_t h;
    uint64_t tbl_bytes;
    if (!hdr || !out || len < SGLA_CTB_HDR_SZ)
        return SGLA_ERR_BAD_HDR;
    memset(&h, 0, sizeof h);
    h.magic = sgla_le32(hdr + 0x00);
    if (h.magic == 0x12fd0019u)
        return SGLA_ERR_CTB_ENC;
    if (h.magic == 0x12fd0107u && sgla_le32(hdr + 0x08) == 0x30u && sgla_le32(hdr + 0x10) >= 5u)
        return SGLA_ERR_CTB_ENC;
    if (h.magic != 0x12fd0086u && h.magic != 0x12fd0106u && h.magic != 0x12fd0107u)
        return SGLA_ERR_BAD_HDR;
    h.version      = sgla_le32(hdr + 0x04);
    h.x_size_mm    = sgla_lef32(hdr + 0x08);
    h.y_size_mm    = sgla_lef32(hdr + 0x0c);
    h.layer_h_mm   = sgla_lef32(hdr + 0x20);
    h.bot_layers   = sgla_le32(hdr + 0x30);
    h.x_res        = sgla_le32(hdr + 0x34);
    h.y_res        = sgla_le32(hdr + 0x38);
    h.tbl_off      = sgla_le32(hdr + 0x40);
    h.total_layers = sgla_le32(hdr + 0x44);
    h.enc_key      = sgla_le32(hdr + 0x64);
    if (h.total_layers == 0u || h.tbl_off < SGLA_CTB_HDR_SZ)
        return SGLA_ERR_BAD_HDR;
    tbl_bytes = (uint64_t)h.total_layers * (uint64_t)SGLA_CTB_LDEF_SZ;
    if ((uint64_t)h.tbl_off > file_size || tbl_bytes > file_size - (uint64_t)h.tbl_off)
        return SGLA_ERR_BOUNDS;
    if (h.x_res != SG_LCD_W || h.y_res != SG_LCD_H)
        return SGLA_ERR_RES_MISMATCH;
    *out = h;
    return SGLA_OK;
}

static inline void sgla_mask_set_span(uint8_t *mask, unsigned dy, unsigned dx0, unsigned dx1)
{
    uint32_t bit0, bit1, b0, b1;
    if (dy >= SGLA_H || dx0 >= SGLA_W)
        return;
    if (dx1 >= SGLA_W)
        dx1 = SGLA_W - 1u;
    if (dx1 < dx0)
        return;
    bit0 = dy * SGLA_W + dx0;
    bit1 = dy * SGLA_W + dx1;
    b0 = bit0 >> 3;
    b1 = bit1 >> 3;
    if (b0 == b1) {
        uint8_t m = (uint8_t)(((0xFFu << (bit0 & 7u)) & 0xFFu) &
                              (0xFFu >> (7u - (bit1 & 7u))));
        mask[b0] |= m;
        return;
    }
    mask[b0] |= (uint8_t)((0xFFu << (bit0 & 7u)) & 0xFFu);
    if (b1 > b0 + 1u)
        memset(mask + b0 + 1u, 0xFF, b1 - b0 - 1u);
    mask[b1] |= (uint8_t)(0xFFu >> (7u - (bit1 & 7u)));
}

typedef struct {
    sgla_ctx_t *ctx;
    uint8_t    *mask;
    uint32_t    y;
    uint32_t    x;
    uint64_t    total_emitted;
    uint64_t    lit_px;
    uint32_t    row_lit;
    uint32_t    ymin;
    int         ymax;
    uint32_t    seg_x0;
    uint32_t    seg_len;
    uint64_t    seg_sq;
    uint32_t    band_lit[SGLA_NBAND];
} sgla_scan_st_t;

static inline void sgla_flush_seg(sgla_scan_st_t *st)
{
    if (st->seg_len) {
        cc_add_run(&st->ctx->cc, st->seg_x0, st->seg_x0 + st->seg_len);
        st->seg_sq += (uint64_t)st->seg_len * (uint64_t)st->seg_len;
        st->seg_len = 0u;
    }
}

static inline void sgla_finish_row(sgla_scan_st_t *st)
{
    sgla_flush_seg(st);
    cav_end_row(&st->ctx->cav, st->ctx->cc.runs[st->ctx->cc.cur_buf], st->ctx->cc.ncurr, st->y);
    cc_end_row(&st->ctx->cc, st->y);
    if (st->row_lit >= 4u) {
        if (st->y < st->ymin)
            st->ymin = st->y;
        if ((int)st->y > st->ymax)
            st->ymax = (int)st->y;
        st->band_lit[(st->y * SGLA_NBAND) / SG_LCD_H] += st->row_lit;
    }
    st->row_lit = 0u;
    st->x = 0u;
    st->y++;
}

static int sgla_emit_run_val7(sgla_scan_st_t *st, uint32_t val7, uint32_t run)
{
    static const uint64_t max_px = (uint64_t)SG_LCD_W * (uint64_t)SG_LCD_H;
    int is_lit;
    if (run == 0u)
        return SGLA_OK;
    if ((uint64_t)run > max_px - st->total_emitted)
        return SGLA_ERR_RLE;
    st->total_emitted += run;
    is_lit = (val7 >= SGLA_MIN_VAL);

    while (run > 0u) {
        uint32_t room;
        uint32_t take;
        if (st->y >= SG_LCD_H)
            return SGLA_ERR_RLE;
        /* O(1) fast-skip for consecutive all-black rows */
        if (!is_lit && st->x == 0u && run >= SG_LCD_W &&
            st->ctx->cc.nprev == 0u && st->ctx->cc.ncurr == 0u &&
            st->ctx->cav.prev_all_black) {
            uint32_t skip = run / SG_LCD_W;
            if (skip > SG_LCD_H - st->y)
                skip = SG_LCD_H - st->y;
            st->y += skip;
            run -= skip * SG_LCD_W;
            continue;
        }
        room = SG_LCD_W - st->x;
        take = (run < room) ? run : room;
        if (is_lit) {
            unsigned dy = (st->y * SGLA_H) / SG_LCD_H;
            unsigned dx0 = (st->x * SGLA_W) / SG_LCD_W;
            unsigned dx1 = ((st->x + take - 1u) * SGLA_W) / SG_LCD_W;
            sgla_mask_set_span(st->mask, dy, dx0, dx1);
            if (st->seg_len == 0u)
                st->seg_x0 = st->x;
            st->seg_len += take;
            st->lit_px += take;
            st->row_lit += take;
        } else if (st->seg_len) {
            sgla_flush_seg(st);
        }
        st->x += take;
        run -= take;
        if (st->x == SG_LCD_W)
            sgla_finish_row(st);
    }
    return SGLA_OK;
}

static inline int sgla_emit_run(sgla_scan_st_t *st, uint8_t val8, uint32_t run)
{
    uint32_t val7 = (((uint32_t)val8 >> 1) * 124u) / 127u;
    return sgla_emit_run_val7(st, val7, run);
}

static void sgla_compute_mask_diff(sgla_ctx_t *ctx, sgla_layer_t *res)
{
    double area_cm2 = (SG_LCD_MM_W * SG_LCD_MM_H) / 100.0;
    if (ctx->has_prev) {
        const uint8_t *cur = ctx->mask[ctx->cur_mask];
        const uint8_t *prv = ctx->mask[ctx->cur_mask ^ 1];
        uint32_t new_bits = 0u, van_bits = 0u, ovl_bits = 0u, cur_bits = 0u;
        for (size_t i = 0; i < SGLA_MASK_BYTES; i += 8u) {
            uint64_t wc, wp;
            memcpy(&wc, cur + i, 8u);
            memcpy(&wp, prv + i, 8u);
            if ((wc | wp) == 0u)
                continue;
            new_bits += (uint32_t)__builtin_popcountll(wc & ~wp);
            van_bits += (uint32_t)__builtin_popcountll(wp & ~wc);
            ovl_bits += (uint32_t)__builtin_popcountll(wc & wp);
            cur_bits += (uint32_t)__builtin_popcountll(wc);
        }
        res->new_area_cm2 = area_cm2 * (double)new_bits / (double)SGLA_MASK_BITS;
        res->vanished_area_cm2 = area_cm2 * (double)van_bits / (double)SGLA_MASK_BITS;
        if (res->new_area_cm2 > res->cm2)
            res->new_area_cm2 = res->cm2;
        res->overlap_ratio = cur_bits > 0u ? (double)ovl_bits / (double)cur_bits : 0.0;
    } else {
        res->new_area_cm2 = 0.0;
        res->vanished_area_cm2 = 0.0;
        res->overlap_ratio = 0.0;
    }
}

static void sgla_finalize_layer(sgla_ctx_t *ctx, const sgla_scan_st_t *st,
                                uint32_t layer_idx, float z_mm, float expo_s, float wait_s,
                                int update_prev, sgla_layer_t *out)
{
    sgla_layer_t res;
    double tot = (double)SG_LCD_W * (double)SG_LCD_H;
    double area_cm2 = (SG_LCD_MM_W * SG_LCD_MM_H) / 100.0;
    double px_mm_x = SG_LCD_MM_W / (double)SG_LCD_W;
    double band_mm = SG_LCD_MM_H / (double)SGLA_NBAND;
    unsigned win_b = band_mm > 0.5 ? (unsigned)(28.0 / band_mm + 0.5) : 4u;
    uint64_t best_w = 0u;
    int zones = 0, inz = 0;

    cc_finish(&ctx->cc);
    cav_finish(&ctx->cav);

    memset(&res, 0, sizeof res);
    res.layer = (int)layer_idx;
    res.valid = 1;
    res.z_mm = z_mm;
    res.expo_s = expo_s;
    res.wait_s = wait_s;

    res.cm2 = tot > 0.0 ? area_cm2 * (double)st->lit_px / tot : 0.0;
    res.chord_mm = st->lit_px > 0u ? ((double)st->seg_sq / (double)st->lit_px) * px_mm_x : 0.0;
    res.mono = res.chord_mm <= 2.0 ? 0.0 : res.chord_mm >= 20.0 ? 1.0 : (res.chord_mm - 2.0) / 18.0;

    cc_metrics(&ctx->cc, &res.max_isl_cm2, &res.isl_cnt, &res.max_isl_ymin, &res.max_isl_ymax);
    cav_metrics(&ctx->cav, &res.max_cav_cm2, &res.tot_cav_cm2, &res.cav_cnt,
                &res.max_cav_ymin, &res.max_cav_ymax);

    if (st->lit_px > 0u && st->ymax >= 0 && st->ymin < SG_LCD_H) {
        res.ymin = (double)st->ymin / (double)(SG_LCD_H - 1u);
        res.ymax = (double)st->ymax / (double)(SG_LCD_H - 1u);
    }

    for (unsigned b = 0; b < SGLA_NBAND; b++) {
        if (st->band_lit[b] >= 32u) {
            if (!inz) { zones++; inz = 1; }
        } else {
            inz = 0;
        }
    }
    res.zones = zones;

    if (win_b < 3u) win_b = 3u;
    if (win_b > 6u) win_b = 6u;
    if (win_b > SGLA_NBAND) win_b = SGLA_NBAND;
    for (unsigned b = 0; b + win_b <= SGLA_NBAND; b++) {
        uint64_t s = 0u;
        for (unsigned k = 0; k < win_b; k++)
            s += st->band_lit[b + k];
        if (s > best_w)
            best_w = s;
    }
    res.peak_band_cm2 = (tot > 0.0 && best_w > 0u) ? (area_cm2 * (double)best_w / tot) : 0.0;
    if (res.peak_band_cm2 > res.cm2)
        res.peak_band_cm2 = res.cm2;

    if (update_prev) {
        sgla_compute_mask_diff(ctx, &res);
        res.cav_streak = (res.max_cav_cm2 >= 0.5) ? (ctx->prev_cav_streak + 1) : 0;
        ctx->prev_cav_streak = res.cav_streak;
        ctx->cur_mask ^= 1;
        ctx->has_prev = 1;
    }
    *out = res;
}

typedef struct {
    sgla_read_fn rfn;
    void        *io;
    uint64_t     cur_off;
    uint64_t     end_off;
    uint8_t     *buf;
    size_t       pos;
    size_t       len;
    uint8_t      sum;
    int          err;
} sgla_stream_t;

static inline int sgla_next_byte(sgla_stream_t *s, uint8_t *out, int add_sum)
{
    uint8_t b;
    if (s->pos >= s->len) {
        uint64_t rem = s->end_off - s->cur_off;
        size_t want;
        int rc;
        if (rem == 0u)
            return 0;
        want = rem > SGLA_IO_BUF_SZ ? SGLA_IO_BUF_SZ : (size_t)rem;
        rc = sgla_read_exact(s->rfn, s->io, s->cur_off, s->buf, want);
        if (rc != SGLA_OK) {
            s->err = rc;
            return -1;
        }
        s->cur_off += (uint64_t)want;
        s->pos = 0u;
        s->len = want;
    }
    b = s->buf[s->pos++];
    if (add_sum)
        s->sum = (uint8_t)(s->sum + b);
    *out = b;
    return 1;
}

static int sgla_scan_goo_layer(sgla_read_fn rfn, void *io, uint64_t file_size,
                               uint64_t *io_off, uint32_t layer_idx,
                               sgla_ctx_t *ctx, sgla_layer_t *out)
{
    uint8_t lhdr[70];
    uint64_t off, payload_off, rle_end, next_off;
    uint32_t data_size, rle_len;
    uint8_t marker, chk_file, chk_calc;
    uint8_t prev = 0u;
    sgla_stream_t sr;
    sgla_scan_st_t st;
    int rc;

    if (!rfn || !io_off || !ctx || !out)
        return SGLA_ERR_IO;
    off = *io_off;
    if (off > file_size || file_size - off < 70u)
        return SGLA_ERR_BOUNDS;
    rc = sgla_read_exact(rfn, io, off, lhdr, sizeof lhdr);
    if (rc != SGLA_OK)
        return rc;

    data_size = sgla_be32(lhdr + 66);
    if (data_size < 2u)
        return SGLA_ERR_BOUNDS;
    if ((uint64_t)data_size + 2u > file_size - (off + 70u))
        return SGLA_ERR_BOUNDS;
    payload_off = off + 70u;
    rle_len = data_size - 2u;
    rle_end = payload_off + 1u + (uint64_t)rle_len;
    next_off = payload_off + (uint64_t)data_size + 2u;

    /* Reset per-layer CC/cavity & current 640x360 1-bit mask */
    cc_reset(&ctx->cc);
    cav_reset(&ctx->cav);
    memset(&st, 0, sizeof st);
    st.ctx = ctx;
    st.mask = ctx->mask[ctx->cur_mask];
    memset(st.mask, 0, SGLA_MASK_BYTES);
    st.ymin = SG_LCD_H;
    st.ymax = -1;

    sr.rfn = rfn;
    sr.io = io;
    sr.cur_off = payload_off;
    sr.end_off = payload_off + (uint64_t)data_size;
    sr.buf = ctx->io_buf;
    sr.pos = 0u;
    sr.len = 0u;
    sr.sum = 0u;
    sr.err = SGLA_OK;

    if (sgla_next_byte(&sr, &marker, 0) != 1)
        return sr.err ? sr.err : SGLA_ERR_BOUNDS;
    if (marker != 0x55u)
        return SGLA_ERR_MARKER;

    /* Decode exactly rle_len bytes of .goo RLE payload */
    {
        uint64_t consumed = 0u;
        while (consumed < (uint64_t)rle_len) {
            uint8_t cmd, val, b;
            unsigned type, mode, lo;
            uint32_t run = 0u;

            rc = sgla_next_byte(&sr, &cmd, 1);
            if (rc != 1)
                return sr.err ? sr.err : SGLA_ERR_RLE;
            consumed++;

            type = cmd & 0xC0u;
            mode = (cmd >> 4) & 3u;
            lo   = cmd & 0x0Fu;

            if (type == 0x00u || type == 0xC0u) {
                val = (type == 0x00u) ? 0u : 255u;
                run = lo;
                if (mode == 1u) {
                    if (consumed >= (uint64_t)rle_len || sgla_next_byte(&sr, &b, 1) != 1)
                        return sr.err ? sr.err : SGLA_ERR_RLE;
                    consumed++;
                    run |= (uint32_t)b << 4;
                } else if (mode == 2u) {
                    uint8_t b1;
                    if (consumed + 2u > (uint64_t)rle_len ||
                        sgla_next_byte(&sr, &b, 1) != 1 ||
                        sgla_next_byte(&sr, &b1, 1) != 1)
                        return sr.err ? sr.err : SGLA_ERR_RLE;
                    consumed += 2u;
                    run |= ((uint32_t)b << 12) | ((uint32_t)b1 << 4);
                } else if (mode == 3u) {
                    uint8_t b1, b2;
                    if (consumed + 3u > (uint64_t)rle_len ||
                        sgla_next_byte(&sr, &b, 1) != 1 ||
                        sgla_next_byte(&sr, &b1, 1) != 1 ||
                        sgla_next_byte(&sr, &b2, 1) != 1)
                        return sr.err ? sr.err : SGLA_ERR_RLE;
                    consumed += 3u;
                    run |= ((uint32_t)b << 20) | ((uint32_t)b1 << 12) | ((uint32_t)b2 << 4);
                }
                prev = val;
            } else if (type == 0x40u) {
                if (consumed >= (uint64_t)rle_len || sgla_next_byte(&sr, &val, 1) != 1)
                    return sr.err ? sr.err : SGLA_ERR_RLE;
                consumed++;
                run = lo;
                if (mode == 1u) {
                    if (consumed >= (uint64_t)rle_len || sgla_next_byte(&sr, &b, 1) != 1)
                        return sr.err ? sr.err : SGLA_ERR_RLE;
                    consumed++;
                    run |= (uint32_t)b << 4;
                } else if (mode == 2u) {
                    uint8_t b1;
                    if (consumed + 2u > (uint64_t)rle_len ||
                        sgla_next_byte(&sr, &b, 1) != 1 ||
                        sgla_next_byte(&sr, &b1, 1) != 1)
                        return sr.err ? sr.err : SGLA_ERR_RLE;
                    consumed += 2u;
                    run |= ((uint32_t)b << 12) | ((uint32_t)b1 << 4);
                } else if (mode == 3u) {
                    uint8_t b1, b2;
                    if (consumed + 3u > (uint64_t)rle_len ||
                        sgla_next_byte(&sr, &b, 1) != 1 ||
                        sgla_next_byte(&sr, &b1, 1) != 1 ||
                        sgla_next_byte(&sr, &b2, 1) != 1)
                        return sr.err ? sr.err : SGLA_ERR_RLE;
                    consumed += 3u;
                    run |= ((uint32_t)b << 20) | ((uint32_t)b1 << 12) | ((uint32_t)b2 << 4);
                }
                prev = val;
            } else {
                /* 0x80..0xbf delta opcode matching chitu 0x6c768..0x6c790:
                 * bit 5 (mode & 2): 0 => prev + lo, 1 => prev - lo
                 * bit 4 (mode & 1): 0 => run = 1, 1 => next byte is run */
                int dv = (mode & 2u) ? ((int)prev - (int)lo) : ((int)prev + (int)lo);
                if (dv < 0) dv = 0;
                if (dv > 255) dv = 255;
                val = (uint8_t)dv;
                if (mode & 1u) {
                    if (consumed >= (uint64_t)rle_len || sgla_next_byte(&sr, &b, 1) != 1)
                        return sr.err ? sr.err : SGLA_ERR_RLE;
                    consumed++;
                    run = b;
                } else {
                    run = 1u;
                }
                prev = val;
            }

            rc = sgla_emit_run(&st, val, run);
            if (rc != SGLA_OK)
                return rc;
        }
    }

    /* Verify trailing checksum byte */
    if (sgla_next_byte(&sr, &chk_file, 0) != 1)
        return sr.err ? sr.err : SGLA_ERR_BOUNDS;
    chk_calc = (uint8_t)(~sr.sum);
    if (chk_file != chk_calc)
        return SGLA_ERR_CHECKSUM;
    (void)rle_end;

    /* Complete frame check (reject truncated pixel count) */
    if (st.total_emitted != (uint64_t)SG_LCD_W * (uint64_t)SG_LCD_H || st.y != SG_LCD_H)
        return SGLA_ERR_RLE;

    sgla_finalize_layer(ctx, &st, layer_idx,
                        sgla_bef32(lhdr + 6), sgla_bef32(lhdr + 10), sgla_bef32(lhdr + 26),
                        1, out);
    *io_off = next_off;
    return SGLA_OK;
}

static inline int sgla_ctb_next_byte(sgla_stream_t *s, uint32_t enc_key,
                                     uint32_t xor_c, uint32_t *xor_x, uint32_t *byte_idx,
                                     uint8_t *out)
{
    uint8_t b;
    int rc = sgla_next_byte(s, &b, 0);
    if (rc != 1)
        return rc;
    if (enc_key != 0u) {
        uint32_t idx = *byte_idx;
        b ^= (uint8_t)((*xor_x) >> ((idx & 3u) * 8u));
        if ((idx & 3u) == 3u)
            *xor_x += xor_c;
        *byte_idx = idx + 1u;
    }
    *out = b;
    return 1;
}

/* Streaming Chitubox .ctb (v2/v3/v4: 0x12fd0086 / 0x12fd0106 / 0x12fd0107) layer decoder.
 * Decrypts optional per-layer XOR keystream on the fly in O(1) RAM. */
static int sgla_scan_ctb_layer(sgla_read_fn rfn, void *io, uint64_t file_size,
                               const sgla_ctb_hdr_t *ch, uint32_t layer_idx,
                               sgla_ctx_t *ctx, sgla_layer_t *out)
{
    uint8_t ldef[SGLA_CTB_LDEF_SZ];
    uint64_t ldef_off, data_off;
    uint32_t data_len, xor_c = 0u, xor_x = 0u, byte_idx = 0u;
    sgla_stream_t sr;
    sgla_scan_st_t st;
    int rc;

    if (!rfn || !ch || !ctx || !out || layer_idx >= ch->total_layers)
        return SGLA_ERR_BOUNDS;
    ldef_off = (uint64_t)ch->tbl_off + (uint64_t)layer_idx * (uint64_t)SGLA_CTB_LDEF_SZ;
    if (ldef_off > file_size || file_size - ldef_off < SGLA_CTB_LDEF_SZ)
        return SGLA_ERR_BOUNDS;
    rc = sgla_read_exact(rfn, io, ldef_off, ldef, sizeof ldef);
    if (rc != SGLA_OK)
        return rc;

    data_off = (uint64_t)sgla_le32(ldef + 12);
    data_len = sgla_le32(ldef + 16);
    if (data_len == 0u || data_off > file_size || (uint64_t)data_len > file_size - data_off)
        return SGLA_ERR_BOUNDS;

    if (ch->enc_key != 0u) {
        xor_c = ch->enc_key * 0x2d83cdacu + 0xd8a83423u;
        xor_x = (layer_idx * 0x1e1530cdu + 0xec3d47cdu) * xor_c;
    }

    cc_reset(&ctx->cc);
    cav_reset(&ctx->cav);
    memset(&st, 0, sizeof st);
    st.ctx = ctx;
    st.mask = ctx->mask[ctx->cur_mask];
    memset(st.mask, 0, SGLA_MASK_BYTES);
    st.ymin = SG_LCD_H;
    st.ymax = -1;

    sr.rfn = rfn;
    sr.io = io;
    sr.cur_off = data_off;
    sr.end_off = data_off + (uint64_t)data_len;
    sr.buf = ctx->io_buf;
    sr.pos = 0u;
    sr.len = 0u;
    sr.sum = 0u;
    sr.err = SGLA_OK;

    for (;;) {
        uint8_t b, c;
        uint32_t val7, run = 1u;
        rc = sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &b);
        if (rc == 0)
            break;
        if (rc < 0)
            return sr.err ? sr.err : SGLA_ERR_IO;
        val7 = (((uint32_t)(b & 0x7fu)) * 124u) / 127u;
        if (b & 0x80u) {
            rc = sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &c);
            if (rc != 1)
                return sr.err ? sr.err : SGLA_ERR_RLE;
            if ((c & 0x80u) == 0u) {
                run = (uint32_t)c;
            } else if ((c & 0xc0u) == 0x80u) {
                uint8_t b1;
                if (sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &b1) != 1)
                    return sr.err ? sr.err : SGLA_ERR_RLE;
                run = (((uint32_t)(c & 0x3fu)) << 8) | (uint32_t)b1;
            } else if ((c & 0xe0u) == 0xc0u) {
                uint8_t b1, b2;
                if (sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &b1) != 1 ||
                    sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &b2) != 1)
                    return sr.err ? sr.err : SGLA_ERR_RLE;
                run = (((uint32_t)(c & 0x1fu)) << 16) | ((uint32_t)b1 << 8) | (uint32_t)b2;
            } else if ((c & 0xf0u) == 0xe0u) {
                uint8_t b1, b2, b3;
                if (sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &b1) != 1 ||
                    sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &b2) != 1 ||
                    sgla_ctb_next_byte(&sr, ch->enc_key, xor_c, &xor_x, &byte_idx, &b3) != 1)
                    return sr.err ? sr.err : SGLA_ERR_RLE;
                run = (((uint32_t)(c & 0x0fu)) << 24) | ((uint32_t)b1 << 16) |
                      ((uint32_t)b2 << 8) | (uint32_t)b3;
            } else {
                run = 1u;
            }
        }
        rc = sgla_emit_run_val7(&st, val7, run);
        if (rc != SGLA_OK)
            return rc;
    }

    if (st.total_emitted != (uint64_t)SG_LCD_W * (uint64_t)SG_LCD_H || st.y != SG_LCD_H)
        return SGLA_ERR_RLE;

    sgla_finalize_layer(ctx, &st, layer_idx,
                        sgla_lef32(ldef + 0), sgla_lef32(ldef + 4), sgla_lef32(ldef + 8),
                        1, out);
    return SGLA_OK;
}

/* Decode a complete Elegoo FPGA half-row RLE buffer (as emitted by sglumen serve / sglumen_rle.h
 * and captured by sglayer.c). Matches sglayer.c lp_decode_chunk() exactly:
 *   - 2 * SG_LCD_H half-rows of SG_LCD_W / 2 pixels each
 *   - byte >= 0x80: sets val7 = byte & 0x7F and emits 1 pixel
 *   - byte 1..127: emits run pixels of current val7
 *   - byte 0x00: valid only at very start (h==0, px==0) as val7=0, run=1
 *   - trailing zero padding after SG_LCD_H * 2 half-rows is ignored */
static inline int sgla_scan_fpga_rle_sector(const uint8_t *rle, size_t rle_len,
                                     uint32_t layer_idx, float z_mm, float expo_s, float wait_s,
                                     int clear_mask, int update_prev,
                                     sgla_ctx_t *ctx, sgla_layer_t *out)
{
    static const unsigned half_w = SG_LCD_W / 2u;
    static const unsigned half_rows = SG_LCD_H * 2u;
    unsigned h = 0u, px = 0u, val7 = 0u;
    sgla_scan_st_t st;

    if (!rle || rle_len == 0u || !ctx || !out)
        return SGLA_ERR_RLE;

    cc_reset(&ctx->cc);
    cav_reset(&ctx->cav);
    memset(&st, 0, sizeof st);
    st.ctx = ctx;
    st.mask = ctx->mask[ctx->cur_mask];
    if (clear_mask)
        memset(st.mask, 0, SGLA_MASK_BYTES);
    st.ymin = SG_LCD_H;
    st.ymax = -1;

    for (size_t i = 0u; i < rle_len; i++) {
        uint8_t c = rle[i];
        unsigned run;
        if (h >= half_rows)
            break;                     /* ignore trailing zero padding */
        if (c >= 0x80u) {
            val7 = (unsigned)(c & 0x7Fu);
            run = 1u;
        } else if (c == 0u) {
            if (h == 0u && px == 0u) {
                val7 = 0u;
                run = 1u;
            } else {
                return SGLA_ERR_RLE;
            }
        } else {
            run = (unsigned)c;
        }
        if (px + run > half_w)
            return SGLA_ERR_RLE;
        if (sgla_emit_run_val7(&st, val7, run) != SGLA_OK)
            return SGLA_ERR_RLE;
        px += run;
        if (px == half_w) {
            px = 0u;
            h++;
        }
    }

    if (h != half_rows || st.total_emitted != (uint64_t)SG_LCD_W * (uint64_t)SG_LCD_H || st.y != SG_LCD_H)
        return SGLA_ERR_RLE;

    sgla_finalize_layer(ctx, &st, layer_idx, z_mm, expo_s, wait_s, update_prev, out);
    return SGLA_OK;
}

static inline int sgla_scan_fpga_rle_buf(const uint8_t *rle, size_t rle_len,
                                         uint32_t layer_idx, float z_mm, float expo_s, float wait_s,
                                         sgla_ctx_t *ctx, sgla_layer_t *out)
{
    return sgla_scan_fpga_rle_sector(rle, rle_len, layer_idx, z_mm, expo_s, wait_s, 1, 1, ctx, out);
}

/* Combine 1..8 .lumen MULTI_SECTOR FPGA RLE frames into one logical layer record and
 * perform the 2.5D mask diff ONCE on the union of all sectors. */
static inline int sgla_scan_fpga_rle_multi(const uint8_t *const *bufs, const size_t *lens, int nsec,
                                    uint32_t layer_idx, float z_mm, float expo_s, float wait_s,
                                    sgla_ctx_t *ctx, sgla_layer_t *out)
{
    double area_cm2 = (SG_LCD_MM_W * SG_LCD_MM_H) / 100.0;
    sgla_layer_t agg;
    if (!bufs || !lens || nsec < 1 || nsec > 8 || !ctx || !out)
        return SGLA_ERR_RLE;
    if (nsec == 1)
        return sgla_scan_fpga_rle_buf(bufs[0], lens[0], layer_idx, z_mm, expo_s, wait_s, ctx, out);

    memset(&agg, 0, sizeof agg);
    agg.layer = (int)layer_idx;
    agg.valid = 1;
    agg.z_mm = z_mm;
    agg.expo_s = expo_s;
    agg.wait_s = wait_s;
    agg.ymin = 2.0;

    for (int s = 0; s < nsec; s++) {
        sgla_layer_t sec;
        int rc = sgla_scan_fpga_rle_sector(bufs[s], lens[s], layer_idx, z_mm, expo_s, wait_s,
                                           s == 0, 0, ctx, &sec);
        if (rc != SGLA_OK)
            return rc;
        agg.cm2 += sec.cm2;
        agg.isl_cnt += sec.isl_cnt;
        agg.cav_cnt += sec.cav_cnt;
        agg.tot_cav_cm2 += sec.tot_cav_cm2;
        if (sec.cm2 > 0.0) {
            if (sec.ymin < agg.ymin) agg.ymin = sec.ymin;
            if (sec.ymax > agg.ymax) agg.ymax = sec.ymax;
        }
        if (sec.chord_mm > agg.chord_mm) agg.chord_mm = sec.chord_mm;
        if (sec.mono > agg.mono) agg.mono = sec.mono;
        if (sec.zones > agg.zones) agg.zones = sec.zones;
        if (sec.max_isl_cm2 > agg.max_isl_cm2) {
            agg.max_isl_cm2 = sec.max_isl_cm2;
            agg.max_isl_ymin = sec.max_isl_ymin;
            agg.max_isl_ymax = sec.max_isl_ymax;
        }
        if (sec.max_cav_cm2 > agg.max_cav_cm2) {
            agg.max_cav_cm2 = sec.max_cav_cm2;
            agg.max_cav_ymin = sec.max_cav_ymin;
            agg.max_cav_ymax = sec.max_cav_ymax;
        }
        if (sec.peak_band_cm2 > agg.peak_band_cm2) agg.peak_band_cm2 = sec.peak_band_cm2;
    }
    if (agg.cm2 <= 0.0 || agg.ymin > 1.0) {
        agg.ymin = 0.0;
        agg.ymax = 0.0;
    }
    if (agg.cm2 > area_cm2)
        agg.cm2 = area_cm2;
    if (agg.peak_band_cm2 > agg.cm2)
        agg.peak_band_cm2 = agg.cm2;

    sgla_compute_mask_diff(ctx, &agg);
    agg.cav_streak = (agg.max_cav_cm2 >= 0.5) ? (ctx->prev_cav_streak + 1) : 0;
    ctx->prev_cav_streak = agg.cav_streak;
    ctx->cur_mask ^= 1;
    ctx->has_prev = 1;
    *out = agg;
    return SGLA_OK;
}

static inline const sgla_layer_t *sgla_ring_get(const sgla_layer_t *ring, unsigned ring_cap, int layer)
{
    const sgla_layer_t *e;
    if (layer < 0 || ring_cap == 0u)
        return NULL;
    e = &ring[(unsigned)layer & (ring_cap - 1u)];
    return (e->valid && e->layer == layer) ? e : NULL;
}

static void sgla_analyze_window(const sgla_layer_t *ring, unsigned ring_cap,
                                int cur_layer, int max_scanned,
                                int bot_layers, int trans_layers,
                                sgla_window_t *out)
{
    const sgla_layer_t *cur;
    int last_l;
    int min_raft_exit = (bot_layers > 0 ? bot_layers : 0) + (trans_layers > 0 ? trans_layers : 0);
    memset(out, 0, sizeof *out);
    out->cur_layer = cur_layer;
    out->raft_exit_layer = -1;
    if (!ring || ring_cap == 0u || cur_layer < 0)
        return;
    cur = sgla_ring_get(ring, ring_cap, cur_layer);
    if (!cur)
        return;
    if (cur->cav_streak >= 3)
        out->flags |= SGLA_F_CAV_PERSIST;

    last_l = cur_layer + SGLA_AHEAD;
    if (last_l > max_scanned)
        last_l = max_scanned;

    for (int L = cur_layer + 1; L <= last_l; L++) {
        const sgla_layer_t *e = sgla_ring_get(ring, ring_cap, L);
        const sgla_layer_t *p;
        int d = L - cur_layer;
        if (!e)
            break;
        out->ahead_cnt++;
        if (d == 1) {
            out->next_cm2 = e->cm2;
            out->next_max_isl_cm2 = e->max_isl_cm2;
            out->next_ymax = e->ymax;
            out->next_new_area_cm2 = e->new_area_cm2;
        }
        if (e->cm2 > out->peak_cm2_ahead)
            out->peak_cm2_ahead = e->cm2;

        p = sgla_ring_get(ring, ring_cap, L - 1);
        if (out->raft_exit_layer < 0 && d <= 5 && L >= min_raft_exit && p &&
            p->cm2 >= 2.0 && e->cm2 <= p->cm2 * 0.55 && e->vanished_area_cm2 >= p->cm2 * 0.35) {
            out->raft_exit_layer = L;
            out->flags |= SGLA_F_RAFT_EXIT_SOON;
        }
        if (d <= 3 && cur->max_isl_cm2 > 0.0 && cur->max_isl_cm2 < 0.8 && cur->isl_cnt >= 2 &&
            e->cm2 >= cur->cm2 * 1.8 && e->new_area_cm2 >= 1.0) {
            out->flags |= SGLA_F_NECK_AHEAD;
        }
        if (d <= 2 && (e->new_area_cm2 >= 1.5 || (e->cm2 >= 0.5 && e->overlap_ratio < 0.55))) {
            out->flags |= SGLA_F_OVERHANG_AHEAD;
        }
        if (d <= 3 && e->cav_streak >= 3) {
            out->flags |= SGLA_F_CAV_PERSIST;
        }
        if (d <= 3 && e->cm2 >= cur->cm2 * 2.0 && e->cm2 >= cur->cm2 + 3.0) {
            out->flags |= SGLA_F_AREA_JUMP_AHEAD;
        }
    }
}

#endif /* SGLOOKAHEAD_H */
