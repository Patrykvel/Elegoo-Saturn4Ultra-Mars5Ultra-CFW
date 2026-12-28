/*
 * sglumen_rle.h - Streaming REE (gray, run) -> Elegoo FPGA half-row RLE converter.
 * Matches chitu image_fpga_compress() (docs/exposure_lcd_pipeline.txt) and sgmxmask.h:
 *   - 2 * lcd_h independent half-rows of (lcd_w / 2) pixels each
 *   - gray value byte: 0x80 | (((g >> 1) * 124) / 127)  (black=0x80, white=0xFC)
 *   - run bytes: 1..max_run (72 on 16K, 125 on 12K/M5U)
 * Zero full-frame allocation; O(1) state.
 */
#ifndef SGLUMEN_RLE_H
#define SGLUMEN_RLE_H

#include <stdint.h>
#include <stddef.h>

typedef int (*sgl_rle_write_fn)(void *ctx, const uint8_t *data, size_t len);

typedef struct {
    uint32_t half_px;       /* SG_LCD_W / 2 */
    uint32_t half_rows;     /* SG_LCD_H * 2 */
    uint32_t max_run;       /* SG_RLE_MAXRUN (72 or 125) */
    uint32_t cur_hr;        /* current half-row index 0..half_rows */
    uint32_t cur_px;        /* pixels emitted so far in current half-row */
    int has_pending;
    uint8_t pend_byte;      /* encoded 0x80 | gray7 */
    uint32_t pend_len;      /* >= 1 */
    uint64_t total_px;
    uint64_t lit_px;        /* pixels with gray7 > 0 */
    uint64_t out_bytes;
    uint8_t buf[4096];
    size_t buf_len;
    sgl_rle_write_fn write;
    void *wctx;
    int err;
} sgl_rle_enc_t;

static inline uint8_t sgl_gray8_to_fpga(uint8_t g8)
{
    return (uint8_t)(0x80u | ((((uint32_t)g8 >> 1) * 124u) / 127u));
}

static inline void sgl_rle_init(sgl_rle_enc_t *e, uint32_t lcd_w, uint32_t lcd_h,
                                uint32_t max_run, sgl_rle_write_fn wfn, void *wctx)
{
    e->half_px = lcd_w / 2u;
    e->half_rows = lcd_h * 2u;
    e->max_run = max_run ? max_run : 72u;
    e->cur_hr = 0;
    e->cur_px = 0;
    e->has_pending = 0;
    e->pend_byte = 0x80u;
    e->pend_len = 0;
    e->total_px = 0;
    e->lit_px = 0;
    e->out_bytes = 0;
    e->buf_len = 0;
    e->write = wfn;
    e->wctx = wctx;
    e->err = 0;
}

static inline int sgl_rle_flush_buf(sgl_rle_enc_t *e)
{
    if (e->buf_len == 0)
        return 0;
    if (e->write && e->write(e->wctx, e->buf, e->buf_len) != 0) {
        e->err = -1;
        return -1;
    }
    e->buf_len = 0;
    return 0;
}

static inline int sgl_rle_put(sgl_rle_enc_t *e, uint8_t b)
{
    e->buf[e->buf_len++] = b;
    e->out_bytes++;
    if (e->buf_len == sizeof(e->buf))
        return sgl_rle_flush_buf(e);
    return 0;
}

static int sgl_rle_flush_pending(sgl_rle_enc_t *e)
{
    if (!e->has_pending)
        return 0;
    if (sgl_rle_put(e, e->pend_byte) != 0)
        return -1;
    uint32_t rem = e->pend_len - 1u; /* value byte itself encodes 1 pixel */
    while (rem > 0) {
        uint32_t chunk = (rem > e->max_run) ? e->max_run : rem;
        if (sgl_rle_put(e, (uint8_t)chunk) != 0)
            return -1;
        rem -= chunk;
    }
    e->has_pending = 0;
    e->pend_len = 0;
    return 0;
}

/* Callback matching sgl_ree_emit_fn */
static int sgl_rle_emit(void *ctx, uint8_t gray8, uint32_t len)
{
    sgl_rle_enc_t *e = (sgl_rle_enc_t *)ctx;
    if (e->err || len == 0)
        return e->err;
    uint8_t vb = sgl_gray8_to_fpga(gray8);
    if (vb != 0x80u)
        e->lit_px += len;
    e->total_px += len;

    while (len > 0) {
        if (e->cur_hr >= e->half_rows) {
            e->err = -1;
            return -1;
        }
        uint32_t room = e->half_px - e->cur_px;
        uint32_t take = (len < room) ? len : room;
        if (e->has_pending && e->pend_byte == vb) {
            e->pend_len += take;
        } else {
            if (sgl_rle_flush_pending(e) != 0)
                return -1;
            e->has_pending = 1;
            e->pend_byte = vb;
            e->pend_len = take;
        }
        e->cur_px += take;
        len -= take;
        if (e->cur_px == e->half_px) {
            if (sgl_rle_flush_pending(e) != 0)
                return -1;
            e->cur_px = 0;
            e->cur_hr++;
        }
    }
    return 0;
}

static inline int sgl_rle_finish(sgl_rle_enc_t *e)
{
    if (e->err)
        return -1;
    if (sgl_rle_flush_pending(e) != 0)
        return -1;
    if (e->cur_hr != e->half_rows || e->cur_px != 0) {
        e->err = -1;
        return -1;
    }
    return sgl_rle_flush_buf(e);
}

#endif /* SGLUMEN_RLE_H */
