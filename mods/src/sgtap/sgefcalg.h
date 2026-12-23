/*
 * sgefcalg.h - Pure C isotropic bitmask RLE erosion & edge-dimming engine for
 * Elephant Foot Compensation (host-testable: sgefctest.c).
 *
 * #included by sgefc.c (after sgmxmask.h). Operates directly on the printer's
 * compressed half-row RLE stream using a 64-row 1-bit sliding window (~125 KB
 * workspace on 16K, 0 heap allocations inside). Supports:
 *   - Isotropic elliptical kernel accounting for non-square pixels
 *     (16K: 14x19 um, 12K: 19x24 um, M5U: 18x18 um).
 *   - Erosion (dim_pct == 0): blanks edge pixels within `inset_mm` of contour.
 *     Used both for 1-stage Erosion and for Stage 2 of 2-Stage Core+Edge.
 *   - Edge Dimming (dim_pct 1..99): scales 7-bit gray of edge pixels to dim_pct%.
 *   - 6-Zone Calibration (3 cols x 2 rows, matching sgmxmask.h): each zone gets
 *     its own `inset_mm[z]` in a single print.
 */
#ifndef SGEFCALG_H
#define SGEFCALG_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "sgmxmask.h"

#ifndef SG_LCD_MM_W
#define SG_LCD_MM_W   211.68
#define SG_LCD_MM_H   118.37
#endif

#define EFC_MAX_RY    56u                      /* covers >= 1.00 mm on all 6 targets (M5U 18um -> 1.008 mm) */
#define EFC_WIN       (2u * EFC_MAX_RY + 1u)   /* 63 rows */
#define EFC_NWORDS    ((SG_LCD_W + 63u) / 64u)
#define EFC_LAST_MASK ((SG_LCD_W & 63u) ? ((1ULL << (SG_LCD_W & 63u)) - 1ULL) : ~0ULL)

/* GOO tiles and compressed half-rows share raster order on all supported targets.
 * The physical panel orientation applies equally to the label and its mask. */
static inline void efc_calibration_insets(const int cz_um[6], double scale, double z_mm[6])
{
    for (int i = 0; i < 6; i++)
        z_mm[i] = ((double)cz_um[i] / 1000.0) * scale;
}

struct efc_ws {
    uint64_t ring[EFC_WIN][EFC_NWORDS];
    uint8_t  has_lit[EFC_WIN];
    uint64_t acc[EFC_NWORDS];
    uint64_t pair[EFC_NWORDS];
    uint64_t tmp[EFC_NWORDS];
    uint64_t zone_acc[EFC_NWORDS];
};

struct efc_kernel {
    unsigned ry;
    unsigned dx[EFC_MAX_RY + 1u];
};

static double efc_sqrt(double x)
{
    if (x <= 0.0)
        return 0.0;
    double g = x > 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 16; i++)
        g = 0.5 * (g + x / g);
    return g;
}

/* Precompute isotropic ellipse half-widths dx[dy] for radius r_mm. */
static void efc_make_kernel(double r_mm, struct efc_kernel *k)
{
    double px_x = SG_LCD_MM_W / (double)SG_LCD_W;
    double px_y = SG_LCD_MM_H / (double)SG_LCD_H;
    memset(k, 0, sizeof *k);
    if (r_mm <= 0.0)
        return;
    unsigned ry = (unsigned)(r_mm / px_y + 1e-9);
    if (ry > EFC_MAX_RY)
        ry = EFC_MAX_RY;
    k->ry = ry;
    for (unsigned dy = 0; dy <= ry; dy++) {
        double y_mm = (double)dy * px_y;
        double rem = r_mm * r_mm - y_mm * y_mm;
        if (rem < 0.0)
            rem = 0.0;
        k->dx[dy] = (unsigned)(efc_sqrt(rem) / px_x + 1e-9);
    }
}

/* Set bits [x0, x1) in bitmask `bits` (0 <= x0 < x1 <= SG_LCD_W). */
static inline void efc_set_bits(uint64_t *bits, unsigned x0, unsigned x1)
{
    unsigned w0 = x0 >> 6, w1 = (x1 - 1u) >> 6;
    uint64_t m0 = ~0ULL << (x0 & 63u);
    uint64_t m1 = ((x1 & 63u) == 0u) ? ~0ULL : ((1ULL << (x1 & 63u)) - 1ULL);
    if (w0 == w1) {
        bits[w0] |= (m0 & m1);
    } else {
        bits[w0] |= m0;
        for (unsigned w = w0 + 1u; w < w1; w++)
            bits[w] = ~0ULL;
        bits[w1] |= m1;
    }
}

/* Decode one full row y (half-rows 2*y and 2*y+1) into 1-bit lit mask. Returns 1 if any pixel is lit. */
static int efc_decode_row_mask(const uint8_t *s, const uint32_t *off, unsigned y, uint64_t *bits)
{
    int any = 0;
    memset(bits, 0, EFC_NWORDS * sizeof(uint64_t));
    for (unsigned side = 0; side < 2u; side++) {
        unsigned h = y * 2u + side;
        unsigned base_x = side ? MXM_HALFPX : 0u;
        size_t i = off[h], end = off[h + 1u];
        unsigned px = 0;
        while (i < end) {
            uint8_t val = s[i++];
            unsigned cnt = 1;
            while (i < end && s[i] < 0x80u)
                cnt += s[i++];
            if (val != 0x80u) {
                efc_set_bits(bits, base_x + px, base_x + px + cnt);
                any = 1;
            }
            px += cnt;
        }
    }
    return any;
}

/* Shift bitmask right by `sh` pixels (dst[x] = src[x + sh], 0 outside [0, SG_LCD_W)).
 * Operates on word range [w0, w1] inclusive. */
static void efc_shift_down(const uint64_t *src, uint64_t *dst, unsigned sh, unsigned w0, unsigned w1)
{
    unsigned ws = sh >> 6, bs = sh & 63u;
    for (unsigned w = w0; w <= w1; w++) {
        unsigned sw = w + ws;
        uint64_t v = 0;
        if (sw < EFC_NWORDS) {
            v = src[sw] >> bs;
            if (bs && sw + 1u < EFC_NWORDS)
                v |= src[sw + 1u] << (64u - bs);
        }
        dst[w] = v;
    }
}

/* Shift bitmask left by `sh` pixels (dst[x] = src[x - sh], 0 outside [0, SG_LCD_W)). */
static void efc_shift_up(const uint64_t *src, uint64_t *dst, unsigned sh, unsigned w0, unsigned w1)
{
    unsigned ws = sh >> 6, bs = sh & 63u;
    for (unsigned w = w0; w <= w1; w++) {
        uint64_t v = 0;
        if (w >= ws) {
            unsigned sw = w - ws;
            v = src[sw] << bs;
            if (bs && sw > 0)
                v |= src[sw - 1u] >> (64u - bs);
        }
        dst[w] = v;
    }
}

/* Horizontal 1D erosion of `buf` by radius `k` pixels in O(log k) shifts:
 * out[x] = 1 iff in[x-k .. x+k] are all 1. Uses `tmp` as scratch.
 * Computes exact result on words [w0, w1] inclusive (reads up to halo `k` pixels around). */
static void efc_erode_h(uint64_t *buf, uint64_t *tmp, unsigned k, unsigned w0, unsigned w1)
{
    if (k == 0)
        return;
    unsigned halo = (k + 63u) >> 6;
    unsigned hw0 = w0 > halo ? w0 - halo : 0u;
    unsigned hw1 = w1 + halo < EFC_NWORDS ? w1 + halo : EFC_NWORDS - 1u;

    /* Phase 1: buf[x] = AND_{j=0..k} in[x + j] */
    unsigned rem = k, step = 1;
    while (rem > 0) {
        unsigned s = step < rem ? step : rem;
        efc_shift_down(buf, tmp, s, hw0, hw1);
        for (unsigned w = hw0; w <= hw1; w++)
            buf[w] &= tmp[w];
        rem -= s;
        step <<= 1;
    }
    /* Phase 2: buf[x] = AND_{j=0..k} phase1[x - j] = AND_{j=-k..+k} in[x + j] */
    rem = k;
    step = 1;
    while (rem > 0) {
        unsigned s = step < rem ? step : rem;
        efc_shift_up(buf, tmp, s, hw0, hw1);
        for (unsigned w = hw0; w <= hw1; w++)
            buf[w] &= tmp[w];
        rem -= s;
        step <<= 1;
    }
    buf[EFC_NWORDS - 1u] &= EFC_LAST_MASK;
}

/* Compute elliptical erosion for row `y` on word range [w0, w1] into `out_acc[w0..w1]`. */
static void efc_erode_row_range(struct efc_ws *ws, unsigned y, const struct efc_kernel *k,
                                unsigned w0, unsigned w1, uint64_t *out_acc)
{
    unsigned ry = k->ry;
    if (ry == 0 && k->dx[0] == 0) {
        const uint64_t *cur = ws->ring[y % EFC_WIN];
        for (unsigned w = w0; w <= w1; w++)
            out_acc[w] = cur[w];
        return;
    }
    /* If y is within ry of top or bottom edge, out-of-bounds rows are black -> all 0. */
    if (y < ry || y + ry >= SG_LCD_H) {
        for (unsigned w = w0; w <= w1; w++)
            out_acc[w] = 0;
        return;
    }
    /* Fast reject: if any row in [y-ry, y+ry] has no lit pixels at all, entire row is 0. */
    for (unsigned dy = 0; dy <= ry; dy++) {
        if (!ws->has_lit[(y - dy) % EFC_WIN] || !ws->has_lit[(y + dy) % EFC_WIN]) {
            for (unsigned w = w0; w <= w1; w++)
                out_acc[w] = 0;
            return;
        }
    }

    unsigned max_halo = (k->dx[0] + 63u) >> 6;
    unsigned hw0 = w0 > max_halo ? w0 - max_halo : 0u;
    unsigned hw1 = w1 + max_halo < EFC_NWORDS ? w1 + max_halo : EFC_NWORDS - 1u;

    /* dy = 0 */
    {
        const uint64_t *cur = ws->ring[y % EFC_WIN];
        for (unsigned w = hw0; w <= hw1; w++)
            ws->pair[w] = cur[w];
        efc_erode_h(ws->pair, ws->tmp, k->dx[0], w0, w1);
        for (unsigned w = w0; w <= w1; w++)
            out_acc[w] = ws->pair[w];
    }

    /* dy = 1 .. ry (symmetric pairs share dx[dy]) */
    for (unsigned dy = 1; dy <= ry; dy++) {
        const uint64_t *ra = ws->ring[(y - dy) % EFC_WIN];
        const uint64_t *rb = ws->ring[(y + dy) % EFC_WIN];
        unsigned d = k->dx[dy];
        unsigned h = (d + 63u) >> 6;
        unsigned cw0 = w0 > h ? w0 - h : 0u;
        unsigned cw1 = w1 + h < EFC_NWORDS ? w1 + h : EFC_NWORDS - 1u;
        uint64_t any = 0;
        for (unsigned w = cw0; w <= cw1; w++) {
            uint64_t p = ra[w] & rb[w];
            ws->pair[w] = p;
            any |= p;
        }
        if (!any) {
            for (unsigned w = w0; w <= w1; w++)
                out_acc[w] = 0;
            return;
        }
        efc_erode_h(ws->pair, ws->tmp, d, w0, w1);
        any = 0;
        for (unsigned w = w0; w <= w1; w++) {
            out_acc[w] &= ws->pair[w];
            any |= out_acc[w];
        }
        if (!any)
            return;
    }
}

static inline size_t efc_run_bytes(unsigned px)
{
    if (!px)
        return 0;
    unsigned rem = px - 1u;
    return 1u + rem / MXM_MAXRUN + ((rem % MXM_MAXRUN) ? 1u : 0u);
}

/* Re-encode one half-row applying interior bitmask (1 = keep orig, 0 = erode or dim).
 * Returns bytes written, or 0 on output buffer overflow. */
static size_t efc_encode_half(const uint8_t *s, size_t len, unsigned base_x,
                              const uint64_t *interior, int dim_pct,
                              uint8_t *out, size_t cap)
{
    size_t i = 0, o = 0;
    unsigned px = 0;
    uint8_t pend_val = 0;
    unsigned pend_cnt = 0;

    while (i < len) {
        uint8_t val = s[i++];
        unsigned cnt = 1;
        while (i < len && s[i] < 0x80u)
            cnt += s[i++];

        if (val == 0x80u) {
            if (pend_cnt && pend_val == 0x80u) {
                pend_cnt += cnt;
            } else {
                if (pend_cnt) {
                    size_t need = efc_run_bytes(pend_cnt);
                    if (o + need > cap)
                        return 0;
                    o += mxm_emit_run(out + o, pend_val, pend_cnt);
                }
                pend_val = 0x80u;
                pend_cnt = cnt;
            }
            px += cnt;
            continue;
        }

        uint8_t dim_val = 0x80u;
        if (dim_pct > 0) {
            unsigned g = (unsigned)(val & 0x7fu);
            unsigned dg = (g * (unsigned)dim_pct + 50u) / 100u;
            if (dg < 1u)
                dg = 1u;
            if (dg > 127u)
                dg = 127u;
            dim_val = (uint8_t)(0x80u | dg);
        }

        unsigned x = base_x + px;
        unsigned end_x = x + cnt;
        while (x < end_x) {
            unsigned w = x >> 6, b = x & 63u;
            int in = (int)((interior[w] >> b) & 1ULL);
            /* Scan contiguous bits with the same `in` state up to end_x */
            unsigned x0 = x;
            while (x < end_x) {
                unsigned cw = x >> 6, cb = x & 63u;
                uint64_t word = interior[cw] >> cb;
                unsigned avail = 64u - cb;
                if (avail > end_x - x)
                    avail = end_x - x;
                if (in) {
                    uint64_t inv = ~word;
                    if (avail < 64u)
                        inv &= (1ULL << avail) - 1ULL;
                    if (inv == 0) {
                        x += avail;
                    } else {
                        x += (unsigned)__builtin_ctzll(inv);
                        break;
                    }
                } else {
                    uint64_t cur = word;
                    if (avail < 64u)
                        cur &= (1ULL << avail) - 1ULL;
                    if (cur == 0) {
                        x += avail;
                    } else {
                        x += (unsigned)__builtin_ctzll(cur);
                        break;
                    }
                }
            }
            unsigned sub = x - x0;
            uint8_t nv = in ? val : dim_val;
            if (pend_cnt && pend_val == nv) {
                pend_cnt += sub;
            } else {
                if (pend_cnt) {
                    size_t need = efc_run_bytes(pend_cnt);
                    if (o + need > cap)
                        return 0;
                    o += mxm_emit_run(out + o, pend_val, pend_cnt);
                }
                pend_val = nv;
                pend_cnt = sub;
            }
        }
        px += cnt;
    }

    if (pend_cnt) {
        size_t need = efc_run_bytes(pend_cnt);
        if (o + need > cap)
            return 0;
        o += mxm_emit_run(out + o, pend_val, pend_cnt);
    }
    return o;
}

/*
 * Transform a validated RLE stream `s` (length `n`, parsed `off[0..MXM_HALFROWS]`) into `out` (capacity `out_cap`).
 * - Single-zone: pass z_mm = NULL, inset_mm > 0.
 * - 6-zone calibration: pass z_mm[6] (stream order: 0..2 top L/M/R, 3..5 bottom L/M/R).
 * - dim_pct == 0: erosion (edge pixels -> black 0x80).
 * - dim_pct 1..99: edge dimming (edge pixels scaled to dim_pct %).
 * Returns output byte length, or 0 on overflow/invalid input.
 */
static size_t efc_transform(const uint8_t *s, size_t n, const uint32_t *off,
                            double inset_mm, const double z_mm[6], int dim_pct,
                            struct efc_ws *ws, uint8_t *out, size_t out_cap)
{
    struct efc_kernel ksingle, kz[6];
    unsigned max_ry = 0;
    int cal6 = (z_mm != NULL);

    if (cal6) {
        int any_pos = 0;
        for (int z = 0; z < 6; z++) {
            efc_make_kernel(z_mm[z], &kz[z]);
            if (kz[z].ry > max_ry)
                max_ry = kz[z].ry;
            if (kz[z].ry > 0 || kz[z].dx[0] > 0)
                any_pos = 1;
        }
        if (!any_pos) {
            if (n > out_cap)
                return 0;
            memcpy(out, s, n);
            return n;
        }
    } else {
        efc_make_kernel(inset_mm, &ksingle);
        max_ry = ksingle.ry;
        if (ksingle.ry == 0 && ksingle.dx[0] == 0) {
            if (n > out_cap)
                return 0;
            memcpy(out, s, n);
            return n;
        }
    }

    /* Pre-fill sliding window for rows 0 .. min(max_ry, H-1) */
    unsigned loaded = 0;
    unsigned pre = max_ry + 1u;
    if (pre > SG_LCD_H)
        pre = SG_LCD_H;
    while (loaded < pre) {
        ws->has_lit[loaded % EFC_WIN] = (uint8_t)efc_decode_row_mask(s, off, loaded, ws->ring[loaded % EFC_WIN]);
        loaded++;
    }

    /* 6-zone column boundaries in pixels and words */
    const unsigned col_x1 = MXM_COLW;
    const unsigned col_x2 = SG_LCD_W - MXM_COLW;
    const unsigned cw[3][2] = {
        { 0u,              (col_x1 - 1u) >> 6 },
        { col_x1 >> 6,     (col_x2 - 1u) >> 6 },
        { col_x2 >> 6,     EFC_NWORDS - 1u    },
    };
    const uint64_t split1_lo = (col_x1 & 63u) ? ((1ULL << (col_x1 & 63u)) - 1ULL) : ~0ULL;
    const uint64_t split2_lo = (col_x2 & 63u) ? ((1ULL << (col_x2 & 63u)) - 1ULL) : ~0ULL;

    size_t o = 0;
    for (unsigned y = 0; y < SG_LCD_H; y++) {
        /* Advance lookahead window to cover y + max_ry */
        while (loaded < SG_LCD_H && loaded <= y + max_ry) {
            ws->has_lit[loaded % EFC_WIN] = (uint8_t)efc_decode_row_mask(s, off, loaded, ws->ring[loaded % EFC_WIN]);
            loaded++;
        }

        if (!ws->has_lit[y % EFC_WIN]) {
            /* Entire row is black: copy both half-rows untouched */
            size_t len = off[y * 2u + 2u] - off[y * 2u];
            if (o + len > out_cap)
                return 0;
            memcpy(out + o, s + off[y * 2u], len);
            o += len;
            continue;
        }

        if (!cal6) {
            efc_erode_row_range(ws, y, &ksingle, 0u, EFC_NWORDS - 1u, ws->acc);
        } else {
            unsigned rh = (y >= SG_LCD_H / 2u) ? 1u : 0u;
            memset(ws->acc, 0, EFC_NWORDS * sizeof(uint64_t));
            for (unsigned c = 0; c < 3u; c++) {
                unsigned z = rh * 3u + c;
                efc_erode_row_range(ws, y, &kz[z], cw[c][0], cw[c][1], ws->zone_acc);
                for (unsigned w = cw[c][0]; w <= cw[c][1]; w++) {
                    uint64_t mask = ~0ULL;
                    if (c == 0 && w == (col_x1 >> 6) && (col_x1 & 63u))
                        mask &= split1_lo;
                    if (c == 1 && w == (col_x1 >> 6) && (col_x1 & 63u))
                        mask &= ~split1_lo;
                    if (c == 1 && w == (col_x2 >> 6) && (col_x2 & 63u))
                        mask &= split2_lo;
                    if (c == 2 && w == (col_x2 >> 6) && (col_x2 & 63u))
                        mask &= ~split2_lo;
                    ws->acc[w] |= (ws->zone_acc[w] & mask);
                }
            }
        }

        for (unsigned side = 0; side < 2u; side++) {
            unsigned h = y * 2u + side;
            size_t r = efc_encode_half(s + off[h], off[h + 1u] - off[h],
                                       side ? MXM_HALFPX : 0u,
                                       ws->acc, dim_pct,
                                       out + o, out_cap - o);
            if (r == 0)
                return 0;
            o += r;
        }
    }

    /* Copy zero-padding tail unchanged */
    size_t tail = n - off[MXM_HALFROWS];
    if (o + tail > out_cap)
        return 0;
    memcpy(out + o, s + off[MXM_HALFROWS], tail);
    o += tail;
    return o;
}

#endif
