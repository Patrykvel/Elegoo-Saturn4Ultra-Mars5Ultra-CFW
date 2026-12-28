/*
 * sglumen_goo.h - Compact Elegoo .goo V3.0 proxy writer for CFWLUM hybrid printing.
 * Matches header layout in mods/src/www/js/12_calibration.js (0x2FB95 bytes)
 * and tag conventions in sgmxmask.h:
 *   0x0c (32 B): "CFWLUM <8-hex-fingerprint>"
 *   0x2c (24 B): "1.0"
 */
#ifndef SGLUMEN_GOO_H
#define SGLUMEN_GOO_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "sglumen_meta.h"

#define SGL_GOO_HDR_SZ 0x2FB95u

static inline void sgl_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

static inline void sgl_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static inline void sgl_bef32(uint8_t *p, float v)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    sgl_be32(p, u);
}

/* Encode an all-black Elegoo .goo RLE payload (pixel count = total_px).
 * Format: run of 0..15 => [0x00 | n], 16..4095 => [0x10|(n>>8), n&0xff],
 *         4096..1048575 => [0x20|(n>>16), ...], larger => [0x30|...] */
static inline size_t sgl_goo_encode_black_rle(uint32_t total_px, uint8_t *out, size_t cap)
{
    size_t o = 0;
    uint32_t rem = total_px;
    while (rem > 0) {
        uint32_t chunk = rem > 0x0FFFFFFFu ? 0x0FFFFFFFu : rem;
        if (chunk <= 15u) {
            if (o + 1 > cap) return 0;
            out[o++] = (uint8_t)chunk;
        } else if (chunk <= 4095u) {
            if (o + 2 > cap) return 0;
            out[o++] = (uint8_t)(0x10u | (chunk >> 8));
            out[o++] = (uint8_t)(chunk & 0xFFu);
        } else if (chunk <= 1048575u) {
            if (o + 3 > cap) return 0;
            out[o++] = (uint8_t)(0x20u | (chunk >> 16));
            out[o++] = (uint8_t)((chunk >> 8) & 0xFFu);
            out[o++] = (uint8_t)(chunk & 0xFFu);
        } else {
            if (o + 4 > cap) return 0;
            out[o++] = (uint8_t)(0x30u | (chunk >> 24));
            out[o++] = (uint8_t)((chunk >> 16) & 0xFFu);
            out[o++] = (uint8_t)((chunk >> 8) & 0xFFu);
            out[o++] = (uint8_t)(chunk & 0xFFu);
        }
        rem -= chunk;
    }
    return o;
}

/* Draw a compact dark-navy + cyan-bordered "LUMEN" capsule badge in the top-left corner */
static inline void sgl_goo_stamp_pill(uint16_t *pix, unsigned w, unsigned h)
{
    const uint16_t bg = 0x08C4u;     /* deep navy (#081820) */
    const uint16_t bd = 0x067Fu;     /* Orbit cyan (#00CCFF) */
    const uint16_t fg = 0xFFFFu;     /* white */
    static const uint8_t glyph[5][5] = {
        /* L */ { 0x10, 0x10, 0x10, 0x10, 0x1F },
        /* U */ { 0x11, 0x11, 0x11, 0x11, 0x0E },
        /* M */ { 0x11, 0x1B, 0x15, 0x11, 0x11 },
        /* E */ { 0x1F, 0x10, 0x1E, 0x10, 0x1F },
        /* N */ { 0x11, 0x19, 0x15, 0x13, 0x11 }
    };
    unsigned scale = (w >= 200u) ? 3u : 2u;
    unsigned pad_x = (w >= 200u) ? 11u : 5u;
    unsigned pad_y = (w >= 200u) ? 7u : 4u;
    unsigned margin = (w >= 200u) ? 8u : 3u;
    unsigned gw = 5u * scale, gh = 5u * scale, gap = scale;
    unsigned tw = 5u * gw + 4u * gap;
    unsigned pw = tw + 2u * pad_x;
    unsigned ph = gh + 2u * pad_y;
    unsigned x0 = margin, y0 = margin;
    if (x0 + pw >= w || y0 + ph >= h)
        return;

    for (unsigned dy = 0; dy < ph; dy++) {
        for (unsigned dx = 0; dx < pw; dx++) {
            /* round the 4 corners */
            unsigned r = (w >= 200u) ? 3u : 2u;
            int corner = ((dx < r || dx + r >= pw) && (dy < r || dy + r >= ph));
            if (corner)
                continue;
            unsigned bw = (w >= 200u) ? 2u : 1u;
            int border = (dx < bw || dx + bw >= pw || dy < bw || dy + bw >= ph ||
                          (dx <= r && dy <= r) || (dx + r + 1u >= pw && dy <= r) ||
                          (dx <= r && dy + r + 1u >= ph) || (dx + r + 1u >= pw && dy + r + 1u >= ph));
            uint16_t c = border ? bd : bg;
            if (!border && dx >= pad_x && dx < pad_x + tw && dy >= pad_y && dy < pad_y + gh) {
                unsigned rx = dx - pad_x;
                unsigned ci = rx / (gw + gap);
                unsigned lx = rx % (gw + gap);
                if (ci < 5u && lx < gw) {
                    unsigned gx = lx / scale;
                    unsigned gy = (dy - pad_y) / scale;
                    if (glyph[ci][gy] & (1u << (4u - gx)))
                        c = fg;
                }
            }
            pix[(size_t)(y0 + dy) * w + (x0 + dx)] = c;
        }
    }
}

/* Aspect-preserving RGB888 -> RGB565 thumbnail with LUMEN pill badge overlay */
static inline void sgl_goo_rgb_to_thumb(const uint8_t *rgb, int sw, int sh,
                                        uint16_t *dst, unsigned dw, unsigned dh)
{
    const uint16_t bg = 0x10A4u;
    for (size_t i = 0; i < (size_t)dw * dh; i++)
        dst[i] = bg;
    if (!rgb || sw <= 0 || sh <= 0)
        return;
    /* Fit inside dw x dh preserving aspect ratio */
    unsigned tw = dw, th = dh;
    if ((uint64_t)sw * dh > (uint64_t)sh * dw) {
        th = (unsigned)(((uint64_t)sh * dw) / (uint64_t)sw);
        if (th < 1u) th = 1u;
    } else {
        tw = (unsigned)(((uint64_t)sw * dh) / (uint64_t)sh);
        if (tw < 1u) tw = 1u;
    }
    unsigned ox = (dw - tw) / 2u;
    unsigned oy = (dh - th) / 2u;
    for (unsigned y = 0; y < th; y++) {
        unsigned sy = (unsigned)(((uint64_t)y * (uint64_t)sh) / th);
        if ((int)sy >= sh) sy = (unsigned)(sh - 1);
        for (unsigned x = 0; x < tw; x++) {
            unsigned sx = (unsigned)(((uint64_t)x * (uint64_t)sw) / tw);
            if ((int)sx >= sw) sx = (unsigned)(sw - 1);
            const uint8_t *p = rgb + ((size_t)sy * (size_t)sw + sx) * 3u;
            uint16_t c = (uint16_t)((((uint16_t)p[0] & 0xF8u) << 8) |
                                    (((uint16_t)p[1] & 0xFCu) << 3) |
                                    ((uint16_t)p[2] >> 3));
            dst[(size_t)(oy + y) * dw + (ox + x)] = c;
        }
    }
    sgl_goo_stamp_pill(dst, dw, dh);
}

/* Render a crisp dark-slate RGB565 card with cyan border & LUMEN monogram fallback */
static inline void sgl_goo_fill_fallback_thumb(uint8_t *dst, unsigned w, unsigned h)
{
    const uint16_t bg = 0x10A4u;     /* dark slate (#101420) */
    const uint16_t bd = 0x067Fu;     /* Orbit cyan (#00CCFF) */
    const uint16_t fg = 0xFFFFu;     /* white */
    static const uint8_t glyph[5][5] = {
        /* L */ { 0x10, 0x10, 0x10, 0x10, 0x1F },
        /* U */ { 0x11, 0x11, 0x11, 0x11, 0x0E },
        /* M */ { 0x11, 0x1B, 0x15, 0x11, 0x11 },
        /* E */ { 0x1F, 0x10, 0x1E, 0x10, 0x1F },
        /* N */ { 0x11, 0x19, 0x15, 0x13, 0x11 }
    };
    unsigned scale = (w >= 200u) ? 7u : 3u;
    unsigned gw = 5u * scale, gh = 5u * scale, gap = scale;
    unsigned tot_w = 5u * gw + 4u * gap;
    unsigned ox = (w - tot_w) / 2u;
    unsigned oy = (h - gh) / 2u;
    unsigned bw = (w >= 200u) ? 6u : 3u;

    for (unsigned y = 0; y < h; y++) {
        for (unsigned x = 0; x < w; x++) {
            uint16_t c = bg;
            if (x < bw || x + bw >= w || y < bw || y + bw >= h)
                c = bd;
            else if (y >= oy && y < oy + gh && x >= ox && x < ox + tot_w) {
                unsigned rx = x - ox;
                unsigned ci = rx / (gw + gap);
                unsigned lx = rx % (gw + gap);
                if (ci < 5u && lx < gw) {
                    unsigned gx = lx / scale;
                    unsigned gy = (y - oy) / scale;
                    if (glyph[ci][gy] & (1u << (4u - gx)))
                        c = fg;
                }
            }
            sgl_be16(dst + ((size_t)y * w + x) * 2u, c);
        }
    }
}

/* Fill header bytes (caller provides zeroed SGL_GOO_HDR_SZ buffer). */
static inline void sgl_goo_fill_header(uint8_t *hdr, const sgl_head_t *hd,
                                       const sgl_meta_t *m, uint32_t fp32,
                                       const char *machine_name,
                                       const uint16_t *thumb116,
                                       const uint16_t *thumb290)
{
    static const uint8_t magic_tail[8] = { 0x07,0x00,0x00,0x00,0x44,0x4c,0x50,0x00 };
    static const char hex[] = "0123456789abcdef";
    memset(hdr, 0, SGL_GOO_HDR_SZ);
    memcpy(hdr, "V3.0", 4);
    memcpy(hdr + 4, magic_tail, 8);

    /* Software Info: "CFWLUM <8-hex-fp>" */
    char tag[24];
    memcpy(tag, "CFWLUM ", 7);
    for (int i = 0; i < 8; i++)
        tag[7 + i] = hex[(fp32 >> ((7 - i) * 4)) & 0xFu];
    tag[15] = '\0';
    memcpy(hdr + 0x0c, tag, 16);
    memcpy(hdr + 0x2c, "1.0", 3);

    /* File Time at 0x44 (24 B): prefer current wall clock so newly uploaded files sort to top */
    {
        time_t now_t = time(NULL);
        time_t ts = (now_t >= 1577836800) ? now_t
                  : ((hd->created_unix_sec >= 1577836800ULL) ? (time_t)hd->created_unix_sec : now_t);
        struct tm tm;
        if (gmtime_r(&ts, &tm)) {
            char tstr[80];
            snprintf(tstr, sizeof tstr, "%04d-%02d-%02dT%02d:%02d:%02d.000Z",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                     tm.tm_hour, tm.tm_min, tm.tm_sec);
            memcpy(hdr + 0x44, tstr, 24);
        }
    }

    const char *mname = (machine_name && machine_name[0]) ? machine_name : "Elegoo Saturn 4 Ultra";
    size_t mlen = strlen(mname);
    if (mlen > 31) mlen = 31;
    memcpy(hdr + 0x5c, mname, mlen);
    memcpy(hdr + 0x7c, mname, mlen);
    memcpy(hdr + 0x9c, "LUMEN v1.0", 10);

    if (thumb116) {
        for (size_t i = 0; i < 116u * 116u; i++)
            sgl_be16(hdr + 0xc2 + i * 2u, thumb116[i]);
    } else {
        sgl_goo_fill_fallback_thumb(hdr + 0xc2, 116u, 116u);
    }
    hdr[0x69e2] = 0x0d; hdr[0x69e3] = 0x0a;
    if (thumb290) {
        for (size_t i = 0; i < 290u * 290u; i++)
            sgl_be16(hdr + 0x69e4 + i * 2u, thumb290[i]);
    } else {
        sgl_goo_fill_fallback_thumb(hdr + 0x69e4, 290u, 290u);
    }
    hdr[0x2faec] = 0x0d; hdr[0x2faed] = 0x0a;

    sgl_be32(hdr + 0x2faee, hd->total_layers);
    sgl_be16(hdr + 0x2faf2, (uint16_t)hd->display_width_px);
    sgl_be16(hdr + 0x2faf4, (uint16_t)hd->display_height_px);
    hdr[0x2faf6] = 0; hdr[0x2faf7] = 1;
    sgl_bef32(hdr + 0x2faf8, (float)hd->build_width_um / 1000.0f);
    sgl_bef32(hdr + 0x2fafc, (float)hd->build_depth_um / 1000.0f);
    sgl_bef32(hdr + 0x2fb00, (float)hd->build_height_um / 1000.0f);
    sgl_bef32(hdr + 0x2fb04, (float)m->layer_height_um / 1000.0f);
    sgl_bef32(hdr + 0x2fb08, (float)m->normal_exposure_ms / 1000.0f);
    hdr[0x2fb0c] = 1;
    sgl_bef32(hdr + 0x2fb19, (float)m->bottom_wait_before_ms / 1000.0f);
    sgl_bef32(hdr + 0x2fb25, (float)m->wait_before_ms / 1000.0f);
    sgl_bef32(hdr + 0x2fb29, (float)m->bottom_exposure_ms / 1000.0f);
    sgl_be32(hdr + 0x2fb2d, (uint32_t)m->bottom_layer_count);
    sgl_be16(hdr + 0x2fb71, (uint16_t)m->light_pwm);
    sgl_be16(hdr + 0x2fb73, (uint16_t)m->bottom_light_pwm);
    uint32_t est_s = m->has_est_time_sec ? (uint32_t)m->est_time_sec
                     : (uint32_t)(hd->total_layers * (((float)m->normal_exposure_ms + (float)m->wait_before_ms) / 1000.0f + 4.0f));
    sgl_be32(hdr + 0x2fb76, est_s);
    memcpy(hdr + 0x2fb86, "USD", 3);
    sgl_be32(hdr + 0x2fb8e, SGL_GOO_HDR_SZ);
    hdr[0x2fb92] = 1;
    sgl_be16(hdr + 0x2fb93, (uint16_t)m->transition_layer_count);
}

/* Check if a .goo V3.0 header carries a CFWLUM tag and parse its 32-bit fingerprint. */
static inline int sgl_goo_parse_cfwlum(const uint8_t *hdr, size_t len, uint32_t *fp_out)
{
    if (len < 0x44)
        return 0;
    if (memcmp(hdr, "V3.0", 4) != 0 || hdr[4] != 0x07)
        return 0;
    if (memcmp(hdr + 0x0c, "CFWLUM ", 7) != 0)
        return 0;
    uint32_t fp = 0;
    for (int i = 0; i < 8; i++) {
        uint8_t c = hdr[0x0c + 7 + i];
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else return 0;
        fp = (fp << 4) | d;
    }
    if (fp_out) *fp_out = fp;
    return 1;
}

#endif /* SGLUMEN_GOO_H */
