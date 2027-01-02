/*
 * sgmxmask.h - MULTI EXPOSURE stream masker (pure functions, no printer access; host test: sgmxtest.c + tools/analysis/mx_mask_check.py).
 * #included by sgmx.c. The layer image the app sends to the display board is a compressed stream of 12460 HALF ROWS of exactly 7560 px
 * (a 15120 px row = left half, right half; 6230 rows): per half row one value byte (bit 7 set, = ONE pixel) followed by run bytes
 * (1..72, bit 7 clear, each adds that many pixels of the same value); a new value byte starts when the gray value changes. The
 * quadrants of the screen are whole half rows (split x = 7560, y = row 3115), so a quadrant is blanked by replacing its half rows by a
 * black half row: 0x80, 104 x 72, 71 (= 1 + 7488 + 71 = 7560 px, 106 bytes). The minimum size of any half row is 106 bytes, so the
 * masked stream is never longer than the original. Quadrant numbers as the stream reaches the board: 0 TL, 1 TR, 2 BL, 3 BR (the
 * mirror switches of the card map them to the slicer view).
 */
#ifndef SGMXMASK_H
#define SGMXMASK_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifndef SG_LCD_W
#define SG_LCD_W      15120u
#define SG_LCD_H      6230u
#define SG_RLE_MAXRUN 72u
#endif
#define MXM_HALFROWS  (SG_LCD_H * 2u)
#define MXM_HALFPX    (SG_LCD_W / 2u)
#define MXM_COLW      (SG_LCD_W / 3u)           /* exact on all 6 targets: 16K=5040, 12K=3840, M5U=2840 */
#define MXM_QTRPX     (MXM_HALFPX / 2u)         /* exact on all 6 targets: 16K=3780, 12K=2880, M5U=2130 */
#define MXM_MAXRUN    SG_RLE_MAXRUN
#define MXM_FULLRUNS  ((MXM_HALFPX - 1u) / MXM_MAXRUN)
#define MXM_REMRUN    ((MXM_HALFPX - 1u) % MXM_MAXRUN)
#define MXM_BLACKLEN  (1u + MXM_FULLRUNS + (MXM_REMRUN ? 1u : 0u))

/* half row h -> quadrant 0..3 (0 TL, 1 TR, 2 BL, 3 BR) */
static inline unsigned mxm_quad(unsigned h)
{
    return ((h >> 1) >= MXM_HALFROWS / 4u ? 2u : 0u) + (h & 1u);
}

/* Strict parse: off[0..12460] = start of every half row, off[12460] = end of the last one. Returns 0 if the stream is exactly 12460
 * half rows of 7560 px, each starting with a value byte, with run bytes 1..127 (the app's streams only use <= 72; a longer run is accepted
 * here because the masker copies it unchanged); -1 otherwise. The tail after the last half row (zero padding) is left to the caller. */
static inline int mxm_parse(const uint8_t *s, size_t n, uint32_t *off)
{
    size_t i = 0;
    for (unsigned h = 0; h < MXM_HALFROWS; h++) {
        unsigned px = 1;
        if (i >= n || s[i] < 0x80)
            return -1;
        off[h] = (uint32_t)i;
        i++;
        while (px < MXM_HALFPX) {
            if (i >= n)
                return -1;
            if (s[i] >= 0x80)
                px += 1;
            else if (s[i] == 0)
                return -1;
            else
                px += s[i];
            i++;
        }
        if (px != MXM_HALFPX)
            return -1;
        if (i < n && s[i] < 0x80 && s[i] != 0)     /* a run byte straight after a complete half row = misparse */
            return -1;
    }
    off[MXM_HALFROWS] = (uint32_t)i;
    return 0;
}

static inline size_t mxm_black(uint8_t *o)
{
    o[0] = 0x80;
    memset(o + 1, (int)MXM_MAXRUN, MXM_FULLRUNS);
    if (MXM_REMRUN)
        o[1 + MXM_FULLRUNS] = MXM_REMRUN;
    return MXM_BLACKLEN;
}

/* Build the stage stream: litmask bit q (q = 0..3) = quadrant q keeps its pixels, the others become black. out needs n bytes.
 * Returns the output length (<= n). The zero tail of the input is copied unchanged. off = result of mxm_parse. */
static inline size_t mxm_build(const uint8_t *s, size_t n, const uint32_t *off, unsigned litmask, uint8_t *out)
{
    size_t o = 0;
    for (unsigned h = 0; h < MXM_HALFROWS; h++) {
        size_t len = off[h + 1] - off[h];
        if (litmask & (1u << mxm_quad(h))) {
            memcpy(out + o, s + off[h], len);
            o += len;
        } else {
            o += mxm_black(out + o);
        }
    }
    memcpy(out + o, s + off[MXM_HALFROWS], n - off[MXM_HALFROWS]);
    o += n - off[MXM_HALFROWS];
    return o;
}

/* Which quadrants have any non-black pixel in this layer (bit q): a quadrant that is black everywhere in the layer gets no stage. A half row
 * is black when it is one value byte 0x80 followed only by run bytes (all pixels = 0x80). */
static inline unsigned mxm_content(const uint8_t *s, const uint32_t *off)
{
    unsigned m = 0;
    for (unsigned h = 0; h < MXM_HALFROWS; h++) {
        unsigned q = mxm_quad(h);
        if (m & (1u << q))
            continue;
        for (uint32_t i = off[h]; i < off[h + 1]; i++)
            if (s[i] >= 0x80 && s[i] != 0x80) {
                m |= 1u << q;
                break;
            }
    }
    return m;
}

/* stages of the quadrants in `content` with the per-stream-quadrant times tq (s): dt[k] = UV-on of stage k, lit[k] = stream quadrants shown */
static inline int mxm_plan(const double tq[4], unsigned content, double dt[4], unsigned lit[4])
{
    int ord[4], na = 0, n = 0;
    double prev = 0;
    for (int q = 0; q < 4; q++)
        if (content >> q & 1)
            ord[na++] = q;
    for (int i = 1; i < na; i++)
        for (int j = i; j > 0 && tq[ord[j]] < tq[ord[j - 1]]; j--) {
            int t = ord[j];
            ord[j] = ord[j - 1];
            ord[j - 1] = t;
        }
    for (int i = 0; i < na; i++) {
        double t = tq[ord[i]];
        if (t > prev + 1e-9) {
            unsigned m = 0;
            for (int j = i; j < na; j++)
                m |= 1u << ord[j];
            dt[n] = t - prev;
            lit[n] = m;
            n++;
            prev = t;
        }
    }
    return n;
}

/* ---- 6-zone (3 cols x 2 rows) RLE masker ----
 * Zone indices in stream order: 0..2 top row (L, M, R), 3..5 bottom row (L, M, R).
 * Left half-row [0, HALFPX) splits at COLW:       [0, COLW) = col 0,         [COLW, HALFPX) = col 1.
 * Right half-row [0, HALFPX) splits at HALFPX-COLW: [0, HALFPX-COLW) = col 1, [HALFPX-COLW, HALFPX) = col 2. */
static inline size_t mxm_emit_run(uint8_t *o, uint8_t val, unsigned px)
{
    size_t k = 0;
    if (!px)
        return 0;
    o[k++] = (uint8_t)(val | 0x80u);
    px--;
    while (px >= MXM_MAXRUN) {
        o[k++] = (uint8_t)MXM_MAXRUN;
        px -= MXM_MAXRUN;
    }
    if (px)
        o[k++] = (uint8_t)px;
    return k;
}

static inline size_t mxm_build6_half(const uint8_t *s, size_t len, unsigned split, int keep_l, int keep_r, uint8_t *out)
{
    if (!keep_l && !keep_r)
        return mxm_black(out);
    if (keep_l && keep_r) {
        memcpy(out, s, len);
        return len;
    }
    size_t o = 0, i = 0;
    unsigned px = 0;
    if (keep_l) {
        while (i < len && px < split) {
            size_t r0 = i;
            uint8_t val = s[i++];
            unsigned cnt = 1;
            while (i < len && s[i] < 0x80)
                cnt += s[i++];
            if (px + cnt <= split) {
                memcpy(out + o, s + r0, i - r0);
                o += i - r0;
                px += cnt;
            } else {
                o += mxm_emit_run(out + o, val, split - px);
                px = split;
            }
        }
        o += mxm_emit_run(out + o, 0x80, MXM_HALFPX - split);
    } else {
        o += mxm_emit_run(out + o, 0x80, split);
        while (i < len && px < split) {
            uint8_t val = s[i++];
            unsigned cnt = 1;
            while (i < len && s[i] < 0x80)
                cnt += s[i++];
            if (px + cnt > split)
                o += mxm_emit_run(out + o, val, px + cnt - split);
            px += cnt;
        }
        if (i < len) {
            memcpy(out + o, s + i, len - i);
            o += len - i;
        }
    }
    return o;
}

/* Build 6-zone stage stream (litmask bits 0..5). Caller must size `out` >= n + MXM_HALFROWS * 4u. */
static inline size_t mxm_build6(const uint8_t *s, size_t n, const uint32_t *off, unsigned litmask, uint8_t *out)
{
    size_t o = 0;
    for (unsigned h = 0; h < MXM_HALFROWS; h++) {
        unsigned rh = ((h >> 1) >= SG_LCD_H / 2u) ? 1u : 0u;
        unsigned is_r = h & 1u;
        unsigned split = is_r ? (MXM_HALFPX - MXM_COLW) : MXM_COLW;
        unsigned zl = rh * 3u + (is_r ? 1u : 0u);
        unsigned zr = zl + 1u;
        o += mxm_build6_half(s + off[h], off[h + 1] - off[h], split,
                             (litmask >> zl) & 1u ? 1 : 0,
                             (litmask >> zr) & 1u ? 1 : 0,
                             out + o);
    }
    memcpy(out + o, s + off[MXM_HALFROWS], n - off[MXM_HALFROWS]);
    o += n - off[MXM_HALFROWS];
    return o;
}

/* Which of the 6 zones (bits 0..5) have any non-black pixel in this layer. */
static inline unsigned mxm_content6(const uint8_t *s, const uint32_t *off)
{
    unsigned m = 0;
    for (unsigned h = 0; h < MXM_HALFROWS && m != 0x3fu; h++) {
        unsigned rh = ((h >> 1) >= SG_LCD_H / 2u) ? 1u : 0u;
        unsigned is_r = h & 1u;
        unsigned split = is_r ? (MXM_HALFPX - MXM_COLW) : MXM_COLW;
        unsigned zl = rh * 3u + (is_r ? 1u : 0u);
        unsigned zr = zl + 1u;
        if ((m & (1u << zl)) && (m & (1u << zr)))
            continue;
        size_t i = off[h], end = off[h + 1];
        unsigned px = 0;
        while (i < end) {
            uint8_t val = s[i++];
            unsigned cnt = 1;
            while (i < end && s[i] < 0x80)
                cnt += s[i++];
            if (val != 0x80) {
                if (px < split)
                    m |= 1u << zl;
                if (px + cnt > split)
                    m |= 1u << zr;
            }
            px += cnt;
        }
    }
    return m;
}

static inline int mxm_plan6(const double tq[6], unsigned content, double dt[6], unsigned lit[6])
{
    int ord[6], na = 0, n = 0;
    double prev = 0;
    for (int q = 0; q < 6; q++)
        if (content >> q & 1)
            ord[na++] = q;
    for (int i = 1; i < na; i++)
        for (int j = i; j > 0 && tq[ord[j]] < tq[ord[j - 1]]; j--) {
            int t = ord[j];
            ord[j] = ord[j - 1];
            ord[j - 1] = t;
        }
    for (int i = 0; i < na; i++) {
        double t = tq[ord[i]];
        if (t > prev + 1e-9) {
            unsigned m = 0;
            for (int j = i; j < na; j++)
                m |= 1u << ord[j];
            dt[n] = t - prev;
            lit[n] = m;
            n++;
            prev = t;
        }
    }
    return n;
}

/* ---- 8-zone (4 cols x 2 rows) RLE masker ----
 * Zone indices in stream order: 0..3 top row (L, ML, MR, R), 4..7 bottom row (L, ML, MR, R).
 * Each half-row [0, HALFPX) splits cleanly at MXM_QTRPX = HALFPX / 2 (exact on all 6 targets). */
static inline size_t mxm_build8(const uint8_t *s, size_t n, const uint32_t *off, unsigned litmask, uint8_t *out)
{
    size_t o = 0;
    for (unsigned h = 0; h < MXM_HALFROWS; h++) {
        unsigned rh = ((h >> 1) >= SG_LCD_H / 2u) ? 1u : 0u;
        unsigned is_r = h & 1u;
        unsigned zl = rh * 4u + (is_r ? 2u : 0u);
        unsigned zr = zl + 1u;
        o += mxm_build6_half(s + off[h], off[h + 1] - off[h], MXM_QTRPX,
                             (litmask >> zl) & 1u ? 1 : 0,
                             (litmask >> zr) & 1u ? 1 : 0,
                             out + o);
    }
    memcpy(out + o, s + off[MXM_HALFROWS], n - off[MXM_HALFROWS]);
    o += n - off[MXM_HALFROWS];
    return o;
}

/* Which of the 8 zones (bits 0..7) have any non-black pixel in this layer. */
static inline unsigned mxm_content8(const uint8_t *s, const uint32_t *off)
{
    unsigned m = 0;
    for (unsigned h = 0; h < MXM_HALFROWS && m != 0xffu; h++) {
        unsigned rh = ((h >> 1) >= SG_LCD_H / 2u) ? 1u : 0u;
        unsigned is_r = h & 1u;
        unsigned zl = rh * 4u + (is_r ? 2u : 0u);
        unsigned zr = zl + 1u;
        if ((m & (1u << zl)) && (m & (1u << zr)))
            continue;
        size_t i = off[h], end = off[h + 1];
        unsigned px = 0;
        while (i < end) {
            uint8_t val = s[i++];
            unsigned cnt = 1;
            while (i < end && s[i] < 0x80)
                cnt += s[i++];
            if (val != 0x80) {
                if (px < MXM_QTRPX)
                    m |= 1u << zl;
                if (px + cnt > MXM_QTRPX)
                    m |= 1u << zr;
            }
            px += cnt;
        }
    }
    return m;
}

static inline int mxm_plan8(const double tq[8], unsigned content, double dt[8], unsigned lit[8])
{
    int ord[8], na = 0, n = 0;
    double prev = 0;
    for (int q = 0; q < 8; q++)
        if (content >> q & 1)
            ord[na++] = q;
    for (int i = 1; i < na; i++)
        for (int j = i; j > 0 && tq[ord[j]] < tq[ord[j - 1]]; j--) {
            int t = ord[j];
            ord[j] = ord[j - 1];
            ord[j - 1] = t;
        }
    for (int i = 0; i < na; i++) {
        double t = tq[ord[i]];
        if (t > prev + 1e-9) {
            unsigned m = 0;
            for (int j = i; j < na; j++)
                m |= 1u << ord[j];
            dt[n] = t - prev;
            lit[n] = m;
            n++;
            prev = t;
        }
    }
    return n;
}

/* ---- Embedded calibration metadata in .goo V3.0 header (0x0c..0x43) ----
 * Software Info (0x0c, 32 B) + Software Version (0x2c, 24 B) carry human-readable NUL-terminated tags:
 *   Exposure calibration:  0x0c: "CFWMX4 t0 t1 t2 t3" (or CFWMX6 / CFWMX8), 0x2c: "t4 .. t{nz-1}"
 *   EFC 6-zone calibration: 0x0c: "CFWEFC c0 c1 c2 c3",                      0x2c: "c4 c5"
 * Pure ASCII parser (no strtod/sscanf/atoi — glibc 2.28 safe and host-testable). */
static inline int mxm_parse_ascii_nums(const char *s, double *out, int max)
{
    int n = 0;
    const char *p = s;
    while (*p) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p)
            break;
        if (n >= max)
            return -1;
        if (*p < '0' || *p > '9')
            return -1;
        double v = 0.0;
        while (*p >= '0' && *p <= '9') {
            v = v * 10.0 + (double)(*p - '0');
            p++;
        }
        if (*p == '.') {
            double frac = 0.1;
            p++;
            if (*p < '0' || *p > '9')
                return -1;
            while (*p >= '0' && *p <= '9') {
                v += (double)(*p - '0') * frac;
                frac *= 0.1;
                p++;
            }
        }
        if (*p && *p != ' ' && *p != '\t')
            return -1;
        out[n++] = v;
    }
    return n;
}

static inline int mxm_is_goo_v3(const uint8_t *hdr, size_t len)
{
    return len >= 0x44u &&
           hdr[0] == 'V' && hdr[1] == '3' && hdr[2] == '.' && hdr[3] == '0' &&
           hdr[8] == 'D' && hdr[9] == 'L' && hdr[10] == 'P';
}

static inline int mxm_parse_goo_mx(const uint8_t *hdr, size_t len, int *nz_out, double t_out[8])
{
    char s1[33], s2[25];
    double v[8];
    int nz;
    if (!mxm_is_goo_v3(hdr, len))
        return 0;
    memcpy(s1, hdr + 0x0c, 32);
    s1[32] = 0;
    memcpy(s2, hdr + 0x2c, 24);
    s2[24] = 0;
    if (memcmp(s1, "CFWMX", 5) != 0 || (s1[5] != '4' && s1[5] != '6' && s1[5] != '8') || s1[6] != ' ')
        return 0;
    nz = s1[5] - '0';
    if (mxm_parse_ascii_nums(s1 + 7, v, 4) != 4)
        return 0;
    if (nz > 4 && mxm_parse_ascii_nums(s2, v + 4, nz - 4) != nz - 4)
        return 0;
    for (int i = 0; i < nz; i++)
        if (!(v[i] >= 0.1 && v[i] <= 60.0))
            return 0;
    for (int i = 0; i < nz; i++)
        t_out[i] = v[i];
    if (nz_out)
        *nz_out = nz;
    return 1;
}

static inline int mxm_parse_goo_efc(const uint8_t *hdr, size_t len, int cz_out[6])
{
    char s1[33], s2[25];
    double v[6];
    if (!mxm_is_goo_v3(hdr, len))
        return 0;
    memcpy(s1, hdr + 0x0c, 32);
    s1[32] = 0;
    memcpy(s2, hdr + 0x2c, 24);
    s2[24] = 0;
    if (memcmp(s1, "CFWEFC ", 7) != 0)
        return 0;
    if (mxm_parse_ascii_nums(s1 + 7, v, 4) != 4)
        return 0;
    if (mxm_parse_ascii_nums(s2, v + 4, 2) != 2)
        return 0;
    for (int i = 0; i < 6; i++)
        if (!(v[i] >= 0.0 && v[i] <= 1000.0) || v[i] != (double)(int)v[i])
            return 0;
    for (int i = 0; i < 6; i++)
        cz_out[i] = (int)v[i];
    return 1;
}
#endif
