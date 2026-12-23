/*
 * sgxyalg.h - Pure C RLE-domain XY shrinkage compensation engine (host-testable: sgxytest.c).
 *
 * #included by sgefc.c (after sgmxmask.h). Operates directly on the printer's compressed
 * half-row RLE stream in O(runs) per row with zero heap allocations inside:
 *   - Scale factors sx_x100, sy_x100 in [9500, 10500] (95.00% .. 105.00%; 10000 = 100.00%).
 *   - Scales around the plate/stream center (SG_LCD_W/2, SG_LCD_H/2). Since all 6 targets
 *     have SG_STREAM_MIRX=1 and SG_STREAM_MIRY=1 (180 deg), stream center == plate center.
 *   - X axis: joins the two MXM_HALFPX half-rows into one run list and scales in 48.16 fixed-point:
 *       * aa == 1 (Area AA, default): exact box-filter area resampling on run boundary pixels,
 *         O(1) whole-run emission for interior pixels. Preserves slicer AA gradients and gives
 *         sub-pixel edge accuracy even on binary layers.
 *       * aa == 0 (Nearest): snaps edges to whole pixels, never introduces new gray levels.
 *   - Y axis: nearest-row mapping around center; consecutive output rows mapping to the same
 *     source row reuse the already X-scaled output via memcpy (O(1) per duplicated row).
 *   - Clipping detection: sets *out_clipped = 1 if any non-black source pixel is pushed outside
 *     [0, SG_LCD_W) x [0, SG_LCD_H).
 */
#ifndef SGXYALG_H
#define SGXYALG_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "sgmxmask.h"

#define XY_SCALE_MIN  9500
#define XY_SCALE_MAX  10500
#define XY_FP_SHIFT   24
#define XY_FP_ONE     (1LL << XY_FP_SHIFT)
#define XY_FP_HALF    (1LL << (XY_FP_SHIFT - 1))

struct xy_run {
    uint16_t start;
    uint16_t end;
    uint8_t  val;
};

struct xy_ws {
    struct xy_run runs[SG_LCD_W];
};

static inline size_t xy_run_bytes(unsigned px)
{
    if (!px)
        return 0;
    unsigned rem = px - 1u;
    return 1u + rem / MXM_MAXRUN + ((rem % MXM_MAXRUN) ? 1u : 0u);
}

static inline int xy_half_is_black(const uint8_t *s, size_t len)
{
    return len == MXM_BLACKLEN && s[0] == 0x80u;
}

/* Decode one full row y (half-rows 2*y and 2*y+1) into merged run list. Returns run count. */
static unsigned xy_decode_row(const uint8_t *s, const uint32_t *off, unsigned y, struct xy_run *runs)
{
    unsigned nr = 0;
    unsigned x = 0;
    for (unsigned side = 0; side < 2u; side++) {
        unsigned h = y * 2u + side;
        size_t i = off[h], end = off[h + 1u];
        while (i < end) {
            uint8_t val = s[i++];
            unsigned cnt = 1u;
            while (i < end && s[i] < 0x80u)
                cnt += s[i++];
            if (nr > 0 && runs[nr - 1u].val == val) {
                runs[nr - 1u].end = (uint16_t)(x + cnt);
            } else {
                runs[nr].start = (uint16_t)x;
                runs[nr].end = (uint16_t)(x + cnt);
                runs[nr].val = val;
                nr++;
            }
            x += cnt;
        }
    }
    return nr;
}

/* Streaming half-row encoder that automatically splits at MXM_HALFPX. */
struct xy_enc {
    uint8_t *out;
    size_t   cap;
    size_t   pos;
    unsigned x;
    uint8_t  pval;
    unsigned pcnt;
    int      overflow;
};

static inline void xy_enc_init(struct xy_enc *e, uint8_t *out, size_t cap)
{
    e->out = out;
    e->cap = cap;
    e->pos = 0;
    e->x = 0;
    e->pval = 0;
    e->pcnt = 0;
    e->overflow = 0;
}

static inline void xy_enc_flush(struct xy_enc *e)
{
    if (!e->pcnt || e->overflow)
        return;
    size_t need = xy_run_bytes(e->pcnt);
    if (e->pos + need > e->cap) {
        e->overflow = 1;
        e->pcnt = 0;
        return;
    }
    e->pos += mxm_emit_run(e->out + e->pos, e->pval, e->pcnt);
    e->pcnt = 0;
}

static inline void xy_enc_emit(struct xy_enc *e, uint8_t val, unsigned cnt)
{
    while (cnt > 0 && !e->overflow) {
        unsigned rem_half = (e->x < MXM_HALFPX) ? (MXM_HALFPX - e->x) : (SG_LCD_W - e->x);
        unsigned take = cnt < rem_half ? cnt : rem_half;
        if (e->pcnt && e->pval == val) {
            e->pcnt += take;
        } else {
            xy_enc_flush(e);
            if (e->overflow)
                return;
            e->pval = val;
            e->pcnt = take;
        }
        e->x += take;
        cnt -= take;
        if (e->x == MXM_HALFPX || e->x == SG_LCD_W)
            xy_enc_flush(e);
    }
}

/* Floor division of signed 64-bit a by positive b. */
static inline int64_t xy_div_floor(int64_t a, int64_t b)
{
    int64_t q = a / b;
    int64_t r = a % b;
    if (r < 0)
        q--;
    return q;
}

/* Ceil division of signed 64-bit a by positive b. */
static inline int64_t xy_div_ceil(int64_t a, int64_t b)
{
    int64_t q = a / b;
    int64_t r = a % b;
    if (r > 0)
        q++;
    return q;
}

/* Scale one full row in X into out[0..cap). Returns bytes written, or 0 on overflow. */
static size_t xy_scale_row_x(const struct xy_run *runs, unsigned nr,
                             int64_t inv_sx_fp, int aa,
                             uint8_t *out, size_t cap, int *clipped)
{
    const int64_t W = (int64_t)SG_LCD_W;
    const int64_t cx_fp = (int64_t)MXM_HALFPX << XY_FP_SHIFT;
    const int64_t u_origin = cx_fp - (int64_t)MXM_HALFPX * inv_sx_fp;  /* u_fp(0) */
    const int64_t u_end_all = u_origin + W * inv_sx_fp;                /* u_fp(W) */

    /* Check if any lit run extends outside [u_origin, u_end_all) when enlarging (sx > 1). */
    if (clipped && !*clipped) {
        if (u_origin > 0) {
            for (unsigned r = 0; r < nr; r++) {
                if ((int64_t)runs[r].start << XY_FP_SHIFT >= u_origin)
                    break;
                if (runs[r].val != 0x80u) {
                    *clipped = 1;
                    break;
                }
            }
        }
        if (!*clipped && u_end_all < (W << XY_FP_SHIFT)) {
            for (unsigned r = nr; r > 0; r--) {
                if ((int64_t)runs[r - 1u].end << XY_FP_SHIFT <= u_end_all)
                    break;
                if (runs[r - 1u].val != 0x80u) {
                    *clipped = 1;
                    break;
                }
            }
        }
    }

    struct xy_enc enc;
    xy_enc_init(&enc, out, cap);

    if (!aa) {
        /* Nearest mode: output pixel j samples u_mid(j) = u_origin + j*inv_sx_fp + inv_sx_fp/2 */
        int64_t u_mid0 = u_origin + (inv_sx_fp >> 1);
        unsigned j = 0;

        /* Left out-of-bounds pixels (u_mid < 0) */
        if (u_mid0 < 0) {
            int64_t j0 = xy_div_ceil(-u_mid0, inv_sx_fp);
            if (j0 > W) j0 = W;
            if (j0 > 0) {
                xy_enc_emit(&enc, 0x80u, (unsigned)j0);
                j = (unsigned)j0;
            }
        }

        for (unsigned r = 0; r < nr && j < SG_LCD_W && !enc.overflow; r++) {
            int64_t b_fp = (int64_t)runs[r].end << XY_FP_SHIFT;
            int64_t cur_mid = u_mid0 + (int64_t)j * inv_sx_fp;
            if (cur_mid >= b_fp)
                continue;
            int64_t j_end = xy_div_ceil(b_fp - u_mid0, inv_sx_fp);
            if (j_end > W) j_end = W;
            if (j_end > (int64_t)j) {
                xy_enc_emit(&enc, runs[r].val, (unsigned)(j_end - (int64_t)j));
                j = (unsigned)j_end;
            }
        }

        /* Right out-of-bounds pixels */
        if (j < SG_LCD_W && !enc.overflow)
            xy_enc_emit(&enc, 0x80u, SG_LCD_W - j);

        return enc.overflow ? 0 : enc.pos;
    }

    /* Area AA mode: output pixel j covers [u0, u1) = [u_origin + j*inv_sx_fp, u0 + inv_sx_fp). */
    unsigned j = 0;
    unsigned ri = 0;

    /* Fast-skip leading completely out-of-bounds pixels where u1 <= 0 */
    if (u_origin + inv_sx_fp <= 0) {
        int64_t j0 = xy_div_floor(-(u_origin + inv_sx_fp), inv_sx_fp) + 1;
        if (j0 > W) j0 = W;
        if (j0 > 0) {
            xy_enc_emit(&enc, 0x80u, (unsigned)j0);
            j = (unsigned)j0;
        }
    }

    while (j < SG_LCD_W && !enc.overflow) {
        int64_t u0 = u_origin + (int64_t)j * inv_sx_fp;
        int64_t u1 = u0 + inv_sx_fp;

        /* Trailing completely out-of-bounds pixels where u0 >= W */
        if (u0 >= (W << XY_FP_SHIFT)) {
            xy_enc_emit(&enc, 0x80u, SG_LCD_W - j);
            j = SG_LCD_W;
            break;
        }

        /* Advance ri to first run whose end > u0 */
        while (ri < nr && ((int64_t)runs[ri].end << XY_FP_SHIFT) <= u0)
            ri++;

        /* Fast path: [u0, u1) lies completely inside runs[ri] */
        if (ri < nr && u0 >= ((int64_t)runs[ri].start << XY_FP_SHIFT) &&
            u1 <= ((int64_t)runs[ri].end << XY_FP_SHIFT)) {
            int64_t b_fp = (int64_t)runs[ri].end << XY_FP_SHIFT;
            int64_t j_last = xy_div_floor(b_fp - inv_sx_fp - u_origin, inv_sx_fp);
            if (j_last >= W) j_last = W - 1;
            if (j_last < (int64_t)j) j_last = (int64_t)j;
            unsigned cnt = (unsigned)(j_last - (int64_t)j + 1);
            xy_enc_emit(&enc, runs[ri].val, cnt);
            j += cnt;
            continue;
        }

        /* Boundary pixel: integrate gray value over [u0, u1) */
        int64_t acc = 0;
        unsigned k = ri;
        while (k < nr) {
            int64_t rs = (int64_t)runs[k].start << XY_FP_SHIFT;
            if (rs >= u1)
                break;
            int64_t re = (int64_t)runs[k].end << XY_FP_SHIFT;
            int64_t lo = rs > u0 ? rs : u0;
            int64_t hi = re < u1 ? re : u1;
            if (hi > lo) {
                unsigned g = (unsigned)(runs[k].val & 0x7fu);
                if (g)
                    acc += (hi - lo) * (int64_t)g;
            }
            if (re >= u1)
                break;
            k++;
        }
        unsigned g_out = (unsigned)((acc + (inv_sx_fp >> 1)) / inv_sx_fp);
        if (g_out > 127u)
            g_out = 127u;
        xy_enc_emit(&enc, (uint8_t)(0x80u | g_out), 1u);
        j++;
    }

    return enc.overflow ? 0 : enc.pos;
}

/*
 * Transform full RLE layer stream with XY shrinkage compensation.
 * sx_x100, sy_x100: scale in 0.01% units (e.g. 10025 = 100.25%, 10000 = 100.00%).
 * aa: 1 = Area AA (box filter on run boundaries), 0 = Nearest.
 * Returns output length in bytes, or 0 on overflow / invalid args.
 */
static size_t xy_transform(const uint8_t *s, size_t n, const uint32_t *off,
                           int sx_x100, int sy_x100, int aa,
                           struct xy_ws *ws, uint8_t *out, size_t cap,
                           int *out_clipped)
{
    if (out_clipped)
        *out_clipped = 0;
    if (!s || !off || !ws || !out || sx_x100 < XY_SCALE_MIN || sx_x100 > XY_SCALE_MAX ||
        sy_x100 < XY_SCALE_MIN || sy_x100 > XY_SCALE_MAX)
        return 0;

    if (sx_x100 == 10000 && sy_x100 == 10000) {
        if (n > cap)
            return 0;
        memcpy(out, s, n);
        return n;
    }

    /* 40.24 fixed-point inverse scales: round(16777216 * 10000 / s_x100) */
    const int64_t inv_sx_fp = ((XY_FP_ONE * 10000LL) + (int64_t)(sx_x100 / 2)) / (int64_t)sx_x100;
    const int64_t inv_sy_fp = ((XY_FP_ONE * 10000LL) + (int64_t)(sy_x100 / 2)) / (int64_t)sy_x100;
    const int64_t cy_fp = ((int64_t)SG_LCD_H << (XY_FP_SHIFT - 1));   /* (H / 2) << 16 */
    const int64_t v_mid0 = cy_fp - ((int64_t)(SG_LCD_H / 2u) * inv_sy_fp) + (inv_sy_fp >> 1);

    int clipped = 0;

    /* Check Y clipping when enlarging in Y (sy > 10000) */
    if (sy_x100 > 10000) {
        int y_min = (int)xy_div_floor(v_mid0, XY_FP_ONE);
        int y_max = (int)xy_div_floor(v_mid0 + (int64_t)(SG_LCD_H - 1u) * inv_sy_fp, XY_FP_ONE);
        if (y_min < 0) y_min = 0;
        if (y_max >= (int)SG_LCD_H) y_max = (int)SG_LCD_H - 1;
        for (int y = 0; y < y_min; y++) {
            if (!xy_half_is_black(s + off[2u * (unsigned)y], off[2u * (unsigned)y + 1u] - off[2u * (unsigned)y]) ||
                !xy_half_is_black(s + off[2u * (unsigned)y + 1u], off[2u * (unsigned)y + 2u] - off[2u * (unsigned)y + 1u])) {
                clipped = 1;
                break;
            }
        }
        if (!clipped) {
            for (int y = y_max + 1; y < (int)SG_LCD_H; y++) {
                if (!xy_half_is_black(s + off[2u * (unsigned)y], off[2u * (unsigned)y + 1u] - off[2u * (unsigned)y]) ||
                    !xy_half_is_black(s + off[2u * (unsigned)y + 1u], off[2u * (unsigned)y + 2u] - off[2u * (unsigned)y + 1u])) {
                    clipped = 1;
                    break;
                }
            }
        }
    }

    size_t o = 0;
    int last_ys = -2;
    size_t last_off = 0, last_len = 0;

    for (unsigned yo = 0; yo < SG_LCD_H; yo++) {
        int ys = (int)xy_div_floor(v_mid0 + (int64_t)yo * inv_sy_fp, XY_FP_ONE);
        if (ys < 0 || ys >= (int)SG_LCD_H) {
            if (o + 2u * MXM_BLACKLEN > cap)
                return 0;
            o += mxm_black(out + o);
            o += mxm_black(out + o);
            continue;
        }
        if (ys == last_ys) {
            if (o + last_len > cap)
                return 0;
            memcpy(out + o, out + last_off, last_len);
            o += last_len;
            continue;
        }

        unsigned h0 = (unsigned)ys * 2u;
        size_t l0 = off[h0 + 1u] - off[h0];
        size_t l1 = off[h0 + 2u] - off[h0 + 1u];
        last_ys = ys;
        last_off = o;

        if (xy_half_is_black(s + off[h0], l0) && xy_half_is_black(s + off[h0 + 1u], l1)) {
            if (o + 2u * MXM_BLACKLEN > cap)
                return 0;
            o += mxm_black(out + o);
            o += mxm_black(out + o);
            last_len = 2u * MXM_BLACKLEN;
            continue;
        }

        if (sx_x100 == 10000) {
            /* Y-only scaling: copy both half-rows verbatim */
            if (o + l0 + l1 > cap)
                return 0;
            memcpy(out + o, s + off[h0], l0);
            o += l0;
            memcpy(out + o, s + off[h0 + 1u], l1);
            o += l1;
            last_len = l0 + l1;
            continue;
        }

        unsigned nr = xy_decode_row(s, off, (unsigned)ys, ws->runs);
        size_t wlen = xy_scale_row_x(ws->runs, nr, inv_sx_fp, aa, out + o, cap - o, &clipped);
        if (wlen == 0)
            return 0;
        o += wlen;
        last_len = wlen;
    }

    size_t tail = n - off[MXM_HALFROWS];
    if (o + tail > cap)
        return 0;
    if (tail)
        memcpy(out + o, s + off[MXM_HALFROWS], tail);
    o += tail;

    if (out_clipped)
        *out_clipped = clipped;
    return o;
}

#endif /* SGXYALG_H */
