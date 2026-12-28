/*
 * sglumen_ree.h - Streaming LUMEN v1.0 REE decoder (tags 0x00, 0x01, 0x02, 0x03).
 *
 * Emits (gray_u8, run_len_u32) tuples directly to a callback sink in strictly
 * increasing pixel order without ever allocating a full-frame raster buffer.
 * Zero external dependencies, glibc-2.28-safe, host-testable.
 */
#ifndef SGLUMEN_REE_H
#define SGLUMEN_REE_H

#include <stdint.h>
#include <stddef.h>

/* Callback receiving contiguous (gray, len) pixel runs summing to total_pixels. */
typedef int (*sgl_ree_emit_fn)(void *ctx, uint8_t gray, uint32_t len);

typedef struct {
    const uint8_t *p;
    const uint8_t *end;
} sgl_cur_t;

static inline int sgl_cur_u8(sgl_cur_t *c, uint8_t *out)
{
    if (c->p >= c->end)
        return -1;
    *out = *c->p++;
    return 0;
}

static inline int sgl_cur_bytes(sgl_cur_t *c, size_t n, const uint8_t **out)
{
    if ((size_t)(c->end - c->p) < n)
        return -1;
    *out = c->p;
    c->p += n;
    return 0;
}

/* Protobuf-style unsigned varint, max 10 bytes, canonical shortest form. */
static inline int sgl_cur_varint(sgl_cur_t *c, uint64_t *out)
{
    uint64_t v = 0;
    unsigned shift = 0;
    for (unsigned i = 0; i < 10; i++) {
        uint8_t b;
        if (sgl_cur_u8(c, &b) != 0)
            return -1;
        if (i == 9 && b > 1u)
            return -1;
        v |= (uint64_t)(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) {
            /* reject overlong encoding */
            if (i > 0 && b == 0u)
                return -1;
            *out = v;
            return 0;
        }
        shift += 7u;
    }
    return -1;
}

/* Significance planes (§5.3.1): 4 plane lengths followed by concatenated bytes. */
typedef struct {
    const uint8_t *ptr[4];
    const uint8_t *end[4];
} sgl_planes_t;

static int sgl_read_planes(sgl_cur_t *c, sgl_planes_t *pl)
{
    uint64_t plen[4];
    for (int i = 0; i < 4; i++) {
        if (sgl_cur_varint(c, &plen[i]) != 0)
            return -1;
        if (plen[i] > (uint64_t)(c->end - c->p))
            return -1;
    }
    for (int i = 0; i < 4; i++) {
        pl->ptr[i] = c->p;
        pl->end[i] = c->p + plen[i];
        c->p += plen[i];
    }
    return 0;
}

/* Read next varint from significance planes (max 4 bytes = 28 bits). */
static inline int sgl_planes_next(sgl_planes_t *pl, uint32_t *out)
{
    uint32_t v = 0;
    for (int j = 0; j < 4; j++) {
        if (pl->ptr[j] >= pl->end[j])
            return -1;
        uint8_t b = *pl->ptr[j]++;
        v |= (uint32_t)(b & 0x7Fu) << (j * 7);
        if ((b & 0x80u) == 0) {
            if (j > 0 && b == 0u)
                return -1; /* overlong */
            *out = v;
            return 0;
        }
    }
    return -1; /* continued past plane 3 */
}

static inline int sgl_planes_at_end(const sgl_planes_t *pl)
{
    for (int j = 0; j < 4; j++) {
        if (pl->ptr[j] != pl->end[j])
            return 0;
    }
    return 1;
}

static inline int32_t sgl_unzigzag(uint32_t u)
{
    return (int32_t)((u >> 1) ^ (uint32_t)(-(int32_t)(u & 1u)));
}

/* Helper to emit only non-zero runs. */
static inline int sgl_emit_nz(sgl_ree_emit_fn emit, void *ctx, uint8_t gray, uint32_t len)
{
    if (len == 0)
        return 0;
    return emit(ctx, gray, len);
}

/* Tag 0x00: Binary REE */
static int sgl_ree_decode_binary(sgl_cur_t *c, uint32_t total_pixels,
                                 sgl_ree_emit_fn emit, void *ctx)
{
    uint8_t first_val;
    uint64_t run_count;
    if (sgl_cur_u8(c, &first_val) != 0)
        return -1;
    if (first_val != 0x00u && first_val != 0xFFu)
        return -1;
    if (sgl_cur_varint(c, &run_count) != 0)
        return -1;
    if (run_count > (uint64_t)total_pixels)
        return -1;
    if (run_count == 0) {
        /* non-canonical all-black; optional empty planes header */
        if (c->p < c->end) {
            sgl_planes_t pl;
            if (sgl_read_planes(c, &pl) != 0 || !sgl_planes_at_end(&pl))
                return -1;
        }
        return sgl_emit_nz(emit, ctx, 0x00u, total_pixels);
    }
    sgl_planes_t pl;
    if (sgl_read_planes(c, &pl) != 0)
        return -1;
    uint32_t start = 0;
    uint8_t val = first_val;
    for (uint64_t i = 0; i < run_count; i++) {
        uint32_t len;
        if (i + 1u == run_count) {
            if (start >= total_pixels)
                return -1;
            len = total_pixels - start;
        } else {
            if (sgl_planes_next(&pl, &len) != 0 || len == 0 || len > total_pixels - start)
                return -1;
        }
        if (emit(ctx, val, len) != 0)
            return -1;
        start += len;
        val = (uint8_t)(255u - val);
    }
    if (start != total_pixels || !sgl_planes_at_end(&pl))
        return -1;
    return 0;
}

/* Tag 0x01: Grayscale REE */
static int sgl_ree_decode_gray(sgl_cur_t *c, uint32_t total_pixels,
                               sgl_ree_emit_fn emit, void *ctx)
{
    uint64_t run_count;
    if (sgl_cur_varint(c, &run_count) != 0)
        return -1;
    if (run_count > (uint64_t)total_pixels)
        return -1;
    if (run_count == 0) {
        if (c->p < c->end) {
            sgl_planes_t pl;
            if (sgl_read_planes(c, &pl) != 0 || !sgl_planes_at_end(&pl))
                return -1;
        }
        return sgl_emit_nz(emit, ctx, 0x00u, total_pixels);
    }
    const uint8_t *vals = NULL;
    if (sgl_cur_bytes(c, (size_t)run_count, &vals) != 0)
        return -1;
    sgl_planes_t pl;
    if (sgl_read_planes(c, &pl) != 0)
        return -1;
    uint32_t start = 0;
    for (uint64_t i = 0; i < run_count; i++) {
        uint32_t len;
        if (i + 1u == run_count) {
            if (start >= total_pixels)
                return -1;
            len = total_pixels - start;
        } else {
            if (sgl_planes_next(&pl, &len) != 0 || len == 0 || len > total_pixels - start)
                return -1;
        }
        if (emit(ctx, vals[i], len) != 0)
            return -1;
        start += len;
    }
    if (start != total_pixels || !sgl_planes_at_end(&pl))
        return -1;
    return 0;
}

/* Tag 0x02: Split REE + sparse AA overlay (lockstep O(1) RAM streaming) */
static int sgl_ree_decode_split(sgl_cur_t *c, uint32_t total_pixels,
                                sgl_ree_emit_fn emit, void *ctx)
{
    uint8_t first_val;
    uint64_t run_count, aa_count;
    if (sgl_cur_u8(c, &first_val) != 0)
        return -1;
    if (first_val != 0x00u && first_val != 0xFFu)
        return -1;
    if (sgl_cur_varint(c, &run_count) != 0 || run_count > (uint64_t)total_pixels)
        return -1;

    sgl_planes_t len_pl;
    if (sgl_read_planes(c, &len_pl) != 0)
        return -1;

    if (sgl_cur_varint(c, &aa_count) != 0 || aa_count > (uint64_t)total_pixels)
        return -1;

    sgl_planes_t pos_pl;
    if (sgl_read_planes(c, &pos_pl) != 0)
        return -1;

    const uint8_t *aa_vals = NULL;
    if (sgl_cur_bytes(c, (size_t)aa_count, &aa_vals) != 0)
        return -1;

    uint64_t aa_idx = 0;
    uint32_t aa_pos = 0;
    int has_aa = 0;
    if (aa_idx < aa_count) {
        if (sgl_planes_next(&pos_pl, &aa_pos) != 0 || aa_pos >= total_pixels)
            return -1;
        has_aa = 1;
    }

    uint32_t start = 0;
    uint64_t eff_runs = (run_count == 0) ? 1u : run_count;
    uint8_t val = (run_count == 0) ? 0x00u : first_val;

    for (uint64_t i = 0; i < eff_runs; i++) {
        uint32_t len;
        if (i + 1u == eff_runs) {
            if (start >= total_pixels)
                return -1;
            len = total_pixels - start;
        } else {
            if (sgl_planes_next(&len_pl, &len) != 0 || len == 0 || len > total_pixels - start)
                return -1;
        }
        uint32_t end_pos = start + len;
        uint32_t cur = start;
        while (has_aa && aa_pos < end_pos) {
            if (aa_pos < cur)
                return -1;
            if (aa_pos > cur) {
                if (emit(ctx, val, aa_pos - cur) != 0)
                    return -1;
            }
            if (emit(ctx, aa_vals[aa_idx], 1u) != 0)
                return -1;
            cur = aa_pos + 1u;
            aa_idx++;
            if (aa_idx < aa_count) {
                uint32_t d;
                if (sgl_planes_next(&pos_pl, &d) != 0 || d == 0 || d >= total_pixels - aa_pos)
                    return -1;
                aa_pos += d;
            } else {
                has_aa = 0;
            }
        }
        if (cur < end_pos) {
            if (emit(ctx, val, end_pos - cur) != 0)
                return -1;
        }
        start = end_pos;
        val = (uint8_t)(255u - val);
    }

    if (start != total_pixels || has_aa || aa_idx != aa_count)
        return -1;
    if (!sgl_planes_at_end(&len_pl) || !sgl_planes_at_end(&pos_pl))
        return -1;
    return 0;
}

/* Tag 0x03: Attached REE (parity-split delta lengths + attachment bits + escapes) */
static int sgl_ree_decode_attached(sgl_cur_t *c, uint32_t total_pixels,
                                   sgl_ree_emit_fn emit, void *ctx)
{
    uint8_t first_val;
    uint64_t run_count, aa_count, esc_count;
    if (sgl_cur_u8(c, &first_val) != 0)
        return -1;
    if (first_val != 0x00u && first_val != 0xFFu)
        return -1;
    if (sgl_cur_varint(c, &run_count) != 0 || run_count > (uint64_t)total_pixels)
        return -1;

    sgl_planes_t even_pl, odd_pl;
    if (sgl_read_planes(c, &even_pl) != 0) return -1;
    if (sgl_read_planes(c, &odd_pl) != 0) return -1;

    if (sgl_cur_varint(c, &aa_count) != 0 || aa_count > (uint64_t)total_pixels)
        return -1;

    size_t bits_len = (size_t)((run_count + 3u) / 4u);
    const uint8_t *bits = NULL;
    if (sgl_cur_bytes(c, bits_len, &bits) != 0)
        return -1;

    /* Check unused trailing bits in attach_bits are zero per §5.6 */
    if (run_count > 0 && (run_count & 3u) != 0) {
        unsigned used_bits = (unsigned)((run_count & 3u) * 2u);
        uint8_t mask = (uint8_t)(0xFFu << used_bits);
        if (bits[bits_len - 1] & mask)
            return -1;
    }

    if (sgl_cur_varint(c, &esc_count) != 0 || esc_count > aa_count)
        return -1;

    sgl_planes_t esc_pl, val_pl;
    if (sgl_read_planes(c, &esc_pl) != 0) return -1;
    if (sgl_read_planes(c, &val_pl) != 0) return -1;

    uint64_t esc_idx = 0;
    uint32_t esc_pos = 0;
    int has_esc = 0;
    if (esc_idx < esc_count) {
        if (sgl_planes_next(&esc_pl, &esc_pos) != 0 || esc_pos >= total_pixels)
            return -1;
        has_esc = 1;
    }

    uint64_t val_idx = 0;
    int32_t cur_aa_val = 0;
    uint32_t last_len[2] = { 0, 0 };
    uint32_t start = 0;

    if (run_count == 0) {
        /* Non-canonical empty core: every AA pixel is an escape over all-black */
        uint32_t cur = 0;
        while (has_esc) {
            if (esc_pos < cur)
                return -1;
            if (esc_pos > cur) {
                if (emit(ctx, 0x00u, esc_pos - cur) != 0) return -1;
            }
            uint32_t raw;
            if (val_idx >= aa_count || sgl_planes_next(&val_pl, &raw) != 0)
                return -1;
            if (val_idx == 0) cur_aa_val = (int32_t)raw;
            else cur_aa_val += sgl_unzigzag(raw);
            if (cur_aa_val < 0 || cur_aa_val > 255) return -1;
            val_idx++;
            if (emit(ctx, (uint8_t)cur_aa_val, 1u) != 0) return -1;
            cur = esc_pos + 1u;
            esc_idx++;
            if (esc_idx < esc_count) {
                uint32_t d;
                if (sgl_planes_next(&esc_pl, &d) != 0 || d == 0 || d >= total_pixels - esc_pos)
                    return -1;
                esc_pos += d;
            } else {
                has_esc = 0;
            }
        }
        if (cur < total_pixels) {
            if (emit(ctx, 0x00u, total_pixels - cur) != 0) return -1;
        }
        if (val_idx != aa_count || esc_idx != esc_count)
            return -1;
        if (!sgl_planes_at_end(&even_pl) || !sgl_planes_at_end(&odd_pl) ||
            !sgl_planes_at_end(&esc_pl) || !sgl_planes_at_end(&val_pl))
            return -1;
        return 0;
    }

    uint8_t core_val = first_val;
    for (uint64_t r = 0; r < run_count; r++) {
        uint32_t len;
        if (r + 1u == run_count) {
            if (start >= total_pixels)
                return -1;
            len = total_pixels - start;
        } else {
            unsigned parity = (unsigned)(r & 1u);
            uint32_t stored;
            if (sgl_planes_next(parity ? &odd_pl : &even_pl, &stored) != 0)
                return -1;
            if (r < 2u) {
                len = stored;
            } else {
                int64_t next_l = (int64_t)last_len[parity] + (int64_t)sgl_unzigzag(stored);
                if (next_l <= 0 || next_l > (int64_t)(total_pixels - start))
                    return -1;
                len = (uint32_t)next_l;
            }
            if (len == 0 || len > total_pixels - start)
                return -1;
            last_len[parity] = len;
        }
        uint32_t end_pos = start + len;
        uint8_t bpair = (uint8_t)((bits[r >> 2] >> ((r & 3u) * 2u)) & 3u);
        int f_bit = (bpair & 1u) != 0;
        int l_bit = (bpair & 2u) != 0;
        if (len == 1u && l_bit)
            return -1; /* 1-px run may not set second bit */

        uint32_t cur = start;
        if (f_bit) {
            uint32_t raw;
            if (val_idx >= aa_count || sgl_planes_next(&val_pl, &raw) != 0)
                return -1;
            if (val_idx == 0) cur_aa_val = (int32_t)raw;
            else cur_aa_val += sgl_unzigzag(raw);
            if (cur_aa_val < 0 || cur_aa_val > 255) return -1;
            val_idx++;
            if (emit(ctx, (uint8_t)cur_aa_val, 1u) != 0) return -1;
            cur++;
        }

        uint32_t inner_end = l_bit ? (end_pos - 1u) : end_pos;
        while (has_esc && esc_pos < end_pos) {
            /* escapes must lie strictly inside (start, end_pos - 1) */
            if (esc_pos <= start || esc_pos >= end_pos - 1u || esc_pos < cur)
                return -1;
            if (esc_pos > cur) {
                if (emit(ctx, core_val, esc_pos - cur) != 0) return -1;
            }
            uint32_t raw;
            if (val_idx >= aa_count || sgl_planes_next(&val_pl, &raw) != 0)
                return -1;
            if (val_idx == 0) cur_aa_val = (int32_t)raw;
            else cur_aa_val += sgl_unzigzag(raw);
            if (cur_aa_val < 0 || cur_aa_val > 255) return -1;
            val_idx++;
            if (emit(ctx, (uint8_t)cur_aa_val, 1u) != 0) return -1;
            cur = esc_pos + 1u;
            esc_idx++;
            if (esc_idx < esc_count) {
                uint32_t d;
                if (sgl_planes_next(&esc_pl, &d) != 0 || d == 0 || d >= total_pixels - esc_pos)
                    return -1;
                esc_pos += d;
            } else {
                has_esc = 0;
            }
        }

        if (cur < inner_end) {
            if (emit(ctx, core_val, inner_end - cur) != 0) return -1;
        }
        if (l_bit) {
            uint32_t raw;
            if (val_idx >= aa_count || sgl_planes_next(&val_pl, &raw) != 0)
                return -1;
            if (val_idx == 0) cur_aa_val = (int32_t)raw;
            else cur_aa_val += sgl_unzigzag(raw);
            if (cur_aa_val < 0 || cur_aa_val > 255) return -1;
            val_idx++;
            if (emit(ctx, (uint8_t)cur_aa_val, 1u) != 0) return -1;
        }

        start = end_pos;
        core_val = (uint8_t)(255u - core_val);
    }

    if (start != total_pixels || has_esc || esc_idx != esc_count || val_idx != aa_count)
        return -1;
    if (!sgl_planes_at_end(&even_pl) || !sgl_planes_at_end(&odd_pl) ||
        !sgl_planes_at_end(&esc_pl) || !sgl_planes_at_end(&val_pl))
        return -1;
    return 0;
}

/* Dispatch a single (layer, sector) slice. len == 0 means canonical all-black layer. */
static int sgl_ree_decode_slice(const uint8_t *slice, size_t len,
                                uint32_t total_pixels,
                                sgl_ree_emit_fn emit, void *ctx)
{
    if (len == 0)
        return sgl_emit_nz(emit, ctx, 0x00u, total_pixels);
    sgl_cur_t c = { slice, slice + len };
    uint8_t tag;
    if (sgl_cur_u8(&c, &tag) != 0)
        return -1;
    int rc = -1;
    switch (tag) {
    case 0x00: rc = sgl_ree_decode_binary(&c, total_pixels, emit, ctx); break;
    case 0x01: rc = sgl_ree_decode_gray(&c, total_pixels, emit, ctx); break;
    case 0x02: rc = sgl_ree_decode_split(&c, total_pixels, emit, ctx); break;
    case 0x03: rc = sgl_ree_decode_attached(&c, total_pixels, emit, ctx); break;
    default: return -1;
    }
    if (rc != 0)
        return -1;
    /* Reject trailing garbage bytes inside slice */
    return (c.p == c.end) ? 0 : -1;
}

#endif /* SGLUMEN_REE_H */
