/* Checkerboard or disjoint cores / bridges / fill in plate coordinates. No hardware access.
 * Caller owns disjoint buffers. On failure discard the entire output. */
#ifndef SGAWALG_H
#define SGAWALG_H
#include "sgmxmask.h"

/* Precompute X spans once per pass. The two axes independently alternate
 * between core and gap. Zero, one or two gap coordinates select the stage.
 * For a checkerboard both intervals are the same size, use parity instead. */
struct aw_axis {
    uint16_t span[SG_LCD_W];
    uint8_t gap[SG_LCD_W];
};

typedef int (*aw_flush_fn)(const uint8_t *data, size_t len, void *ctx);

static int aw_valid_args(const uint8_t *prev, size_t pn, const uint8_t *src, size_t n,
                         unsigned cw, unsigned ch, unsigned phase, unsigned stages,
                         unsigned pass, int check_pass)
{
    if (!src || !n || (!prev && pn) || !cw || !ch || cw > SG_LCD_W || ch > SG_LCD_H ||
        phase > 1 || (stages != 2 && stages != 3) || (check_pass && pass >= stages) ||
        (stages == 3 && (cw < 3 || ch < 3)))
        return 0;
    return 1;
}

static void aw_axis_init(struct aw_axis *axis, unsigned cw, unsigned ch,
                         unsigned phase, unsigned stages, unsigned *out_height)
{
    unsigned period = stages == 2 ? 2 * cw : cw;
    unsigned core = stages == 2 ? cw : (2 * cw + 1) / 3;
    *out_height = stages == 2 ? ch : (2 * ch + 1) / 3;
    for (unsigned x = 0; x < SG_LCD_W; ++x) {
        unsigned px = SG_STREAM_MIRX ? SG_LCD_W - 1 - x : x;
        unsigned pos = (px + phase * (cw / 2)) % period;
        axis->gap[x] = (uint8_t)(pos >= core);
        axis->span[x] = (uint16_t)(SG_STREAM_MIRX
            ? pos + 1 - (pos >= core ? core : 0)
            : (pos >= core ? period : core) - pos);
    }
}

/* Consume exactly one gray run without crossing a half-row. */
static unsigned aw_run(const uint8_t *src, size_t n, size_t *i, unsigned left,
                       uint8_t *gray)
{
    if (*i == n || src[*i] < 0x80)
        return 0;
    *gray = src[(*i)++];
    unsigned len = 1;
    while (*i < n && src[*i] < 0x80 && len < left) {
        if (!src[*i] || src[*i] > MXM_MAXRUN)
            return 0;
        len += src[(*i)++];
    }
    return len <= left ? len : 0;
}

static inline size_t aw_run_bytes(unsigned count)
{
    return 1u + (count - 1u + MXM_MAXRUN - 1u) / MXM_MAXRUN;
}

/* The same run boundaries feed the size check and the encoder. */
static int aw_emit(uint8_t *dst, size_t cap, size_t *o, uint8_t gray, unsigned count)
{
    size_t bytes = aw_run_bytes(count);
    if (bytes > cap - *o)
        return 0;
    *o += dst ? mxm_emit_run(dst + *o, gray, count) : bytes;
    return 1;
}

static int aw_stream_emit(uint8_t *chunk, size_t chunk_cap, size_t *pos,
                          size_t *total, size_t max_bytes, aw_flush_fn flush,
                          void *ctx, uint8_t gray, unsigned count)
{
    size_t bytes = aw_run_bytes(count);
    if (max_bytes) {
        if (bytes > max_bytes - *total)
            return 0;
    } else if (bytes > SIZE_MAX - *total) {
        return 0;
    }
    if (bytes <= chunk_cap - *pos) {
        mxm_emit_run(chunk + *pos, gray, count);
        *pos += bytes;
        *total += bytes;
        if (*pos == chunk_cap) {
            if (flush(chunk, chunk_cap, ctx) != 0)
                return 0;
            *pos = 0;
        }
        return 1;
    }
    uint8_t tmp[128];
    if (bytes > sizeof tmp)
        return 0;
    mxm_emit_run(tmp, gray, count);
    size_t off = 0;
    while (off < bytes) {
        size_t take = chunk_cap - *pos;
        if (take > bytes - off)
            take = bytes - off;
        memcpy(chunk + *pos, tmp + off, take);
        *pos += take;
        off += take;
        if (*pos == chunk_cap) {
            if (flush(chunk, chunk_cap, ctx) != 0)
                return 0;
            *pos = 0;
        }
    }
    *total += bytes;
    return 1;
}

/* Optional previous frame must represent the same XY transform. Unsupported
 * pixels go to the last pass at their original gray. Never bitwise-AND AA. */
static size_t aw_split(const uint8_t *prev, size_t pn,
                       const uint8_t *src, size_t n, unsigned cw, unsigned ch,
                       unsigned phase, unsigned stages, unsigned pass,
                       struct aw_axis *axis, uint8_t *dst, size_t cap)
{
    size_t i = 0, j = 0, o = 0;
    unsigned height;
    if (!aw_valid_args(prev, pn, src, n, cw, ch, phase, stages, pass, 1) || !axis)
        return 0;
    aw_axis_init(axis, cw, ch, phase, stages, &height);
    for (unsigned h = 0; h < MXM_HALFROWS; ++h) {
        unsigned y = SG_STREAM_MIRY ? SG_LCD_H - 1 - h / 2 : h / 2;
        y += phase * (ch / 2);
        unsigned row = stages == 2 ? (y / ch) & 1 : y % ch >= height;
        unsigned x = 0, count = 0;
        uint8_t last = 0;
        unsigned remaining = 0;
        uint8_t support = 0xfc;
        while (x < MXM_HALFPX) {
            uint8_t gray;
            unsigned len = aw_run(src, n, &i, MXM_HALFPX - x, &gray);
            if (!len)
                return 0;
            while (len) {
                if (prev && !remaining) {
                    remaining = aw_run(prev, pn, &j, MXM_HALFPX - x, &support);
                    if (!remaining)
                        return 0;
                }
                unsigned sx = (h & 1) * MXM_HALFPX + x;
                unsigned take = axis->span[sx];
                if (take > len || gray == 0x80)
                    take = len;
                unsigned stage = row + axis->gap[sx];
                if (stages == 2)
                    stage &= 1;
                if (prev) {
                    if (take > remaining)
                        take = remaining;
                    remaining -= take;
                    if (support == 0x80)
                        stage = stages - 1;
                }
                uint8_t val = stage == pass ? gray : 0x80;
                if (val != last && count) {
                    if (!aw_emit(dst, cap, &o, last, count))
                        return 0;
                    count = 0;
                }
                last = val;
                count += take;
                x += take;
                len -= take;
            }
        }
        if (!aw_emit(dst, cap, &o, last, count))
            return 0;
    }
    while (i < n)
        if (src[i++] != 0)
            return 0;
    while (j < pn)
        if (prev[j++] != 0)
            return 0;
    return o;
}

/* Streaming sink encoder: emits masked RLE directly into a small chunk buffer
 * (e.g. 2048 B or 4096 B) so arbitrarily large frames never need a full output buffer. */
static size_t aw_split_stream(const uint8_t *prev, size_t pn,
                              const uint8_t *src, size_t n, unsigned cw, unsigned ch,
                              unsigned phase, unsigned stages, unsigned pass,
                              struct aw_axis *axis, uint8_t *chunk, size_t chunk_cap,
                              size_t max_bytes, aw_flush_fn flush, void *ctx)
{
    size_t i = 0, j = 0, pos = 0, total = 0;
    unsigned height;
    if (!aw_valid_args(prev, pn, src, n, cw, ch, phase, stages, pass, 1) ||
        !axis || !chunk || chunk_cap < 128u || !flush)
        return 0;
    aw_axis_init(axis, cw, ch, phase, stages, &height);
    for (unsigned h = 0; h < MXM_HALFROWS; ++h) {
        unsigned y = SG_STREAM_MIRY ? SG_LCD_H - 1 - h / 2 : h / 2;
        y += phase * (ch / 2);
        unsigned row = stages == 2 ? (y / ch) & 1 : y % ch >= height;
        unsigned x = 0, count = 0;
        uint8_t last = 0;
        unsigned remaining = 0;
        uint8_t support = 0xfc;
        while (x < MXM_HALFPX) {
            uint8_t gray;
            unsigned len = aw_run(src, n, &i, MXM_HALFPX - x, &gray);
            if (!len)
                return 0;
            while (len) {
                if (prev && !remaining) {
                    remaining = aw_run(prev, pn, &j, MXM_HALFPX - x, &support);
                    if (!remaining)
                        return 0;
                }
                unsigned sx = (h & 1) * MXM_HALFPX + x;
                unsigned take = axis->span[sx];
                if (take > len || gray == 0x80)
                    take = len;
                unsigned stage = row + axis->gap[sx];
                if (stages == 2)
                    stage &= 1;
                if (prev) {
                    if (take > remaining)
                        take = remaining;
                    remaining -= take;
                    if (support == 0x80)
                        stage = stages - 1;
                }
                uint8_t val = stage == pass ? gray : 0x80;
                if (val != last && count) {
                    if (!aw_stream_emit(chunk, chunk_cap, &pos, &total, max_bytes,
                                        flush, ctx, last, count))
                        return 0;
                    count = 0;
                }
                last = val;
                count += take;
                x += take;
                len -= take;
            }
        }
        if (!aw_stream_emit(chunk, chunk_cap, &pos, &total, max_bytes,
                            flush, ctx, last, count))
            return 0;
    }
    while (i < n)
        if (src[i++] != 0)
            return 0;
    while (j < pn)
        if (prev[j++] != 0)
            return 0;
    if (pos > 0 && flush(chunk, pos, ctx) != 0)
        return 0;
    return total;
}

struct aw_plan {
    size_t payload[3];    /* RLE bytes per pass */
    uint64_t lit[3];      /* non-black pixels per pass (skip pass when 0) */
    size_t transfer;      /* total image transfer bytes (4096 B raw pad or 0x3c/0x4c framed) */
};

/* Single-pass preflight: validates both inputs, counts payload bytes and lit pixels
 * for every stage in one scan. cap == 0 means no per-pass RAM buffer cap (streaming mode).
 * Excludes command/reset frames and retries. Failure invalidates every pass. */
static int aw_preflight(const uint8_t *prev, size_t pn, const uint8_t *src, size_t n,
                        unsigned cw, unsigned ch, unsigned phase, unsigned stages,
                        struct aw_axis *axis, size_t cap, struct aw_plan *plan)
{
    struct aw_plan candidate = {0};
    size_t i = 0, j = 0;
    size_t bytes[3] = {0, 0, 0};
    uint64_t lit[3] = {0, 0, 0};
    unsigned height;
    if (!plan)
        return 0;
    *plan = candidate;
    if (!aw_valid_args(prev, pn, src, n, cw, ch, phase, stages, 0, 0) || !axis)
        return 0;
    aw_axis_init(axis, cw, ch, phase, stages, &height);
    for (unsigned h = 0; h < MXM_HALFROWS; ++h) {
        unsigned y = SG_STREAM_MIRY ? SG_LCD_H - 1 - h / 2 : h / 2;
        y += phase * (ch / 2);
        unsigned row = stages == 2 ? (y / ch) & 1 : y % ch >= height;
        unsigned x = 0;
        unsigned count[3] = {0, 0, 0};
        uint8_t last[3] = {0, 0, 0};
        unsigned remaining = 0;
        uint8_t support = 0xfc;
        while (x < MXM_HALFPX) {
            uint8_t gray;
            unsigned len = aw_run(src, n, &i, MXM_HALFPX - x, &gray);
            if (!len)
                return 0;
            while (len) {
                if (prev && !remaining) {
                    remaining = aw_run(prev, pn, &j, MXM_HALFPX - x, &support);
                    if (!remaining)
                        return 0;
                }
                unsigned sx = (h & 1) * MXM_HALFPX + x;
                unsigned take = axis->span[sx];
                if (take > len || gray == 0x80)
                    take = len;
                unsigned stage = row + axis->gap[sx];
                if (stages == 2)
                    stage &= 1;
                if (prev) {
                    if (take > remaining)
                        take = remaining;
                    remaining -= take;
                    if (support == 0x80)
                        stage = stages - 1;
                }
                for (unsigned p = 0; p < stages; ++p) {
                    uint8_t val = stage == p ? gray : 0x80;
                    if (val != 0x80)
                        lit[p] += take;
                    if (val != last[p] && count[p]) {
                        size_t b = aw_run_bytes(count[p]);
                        if (cap && b > cap - bytes[p])
                            return 0;
                        bytes[p] += b;
                        count[p] = 0;
                    }
                    last[p] = val;
                    count[p] += take;
                }
                x += take;
                len -= take;
            }
        }
        for (unsigned p = 0; p < stages; ++p) {
            size_t b = aw_run_bytes(count[p]);
            if (cap && b > cap - bytes[p])
                return 0;
            bytes[p] += b;
        }
    }
    while (i < n)
        if (src[i++] != 0)
            return 0;
    while (j < pn)
        if (prev[j++] != 0)
            return 0;
    for (unsigned p = 0; p < stages; ++p) {
        size_t z = bytes[p];
        if (!z)
            return 0;
        candidate.payload[p] = z;
        candidate.lit[p] = lit[p];
#if SG_SPI_RAW_STREAM
        candidate.transfer += ((z + 4095) / 4096) * 4096;
#else
        candidate.transfer += z + (z + 2047) / 2048 + 8 * 2048;
#endif
    }
    *plan = candidate;
    return 1;
}

static size_t aw_mask(const uint8_t *src, size_t n, unsigned cw, unsigned ch,
                      unsigned phase, unsigned stages, unsigned pass,
                      struct aw_axis *axis, uint8_t *dst, size_t cap)
{
    return aw_split(NULL, 0, src, n, cw, ch, phase, stages, pass, axis, dst, cap);
}
#endif
