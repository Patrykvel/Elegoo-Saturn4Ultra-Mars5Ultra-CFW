/*
 * sglumen_meta.h - LUMEN v1.0 container structs, HEAD/META/LROV parsing,
 * and §8 exact integer bottom/transition blending.
 * Zero external dependencies, glibc-2.28-safe, host-testable.
 */
#ifndef SGLUMEN_META_H
#define SGLUMEN_META_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "sglumen_json.h"

#define SGL_FLAG_MULTI_SECTOR (1u << 1)
#define SGL_FLAG_ENCRYPTED    (1u << 3)
#define SGL_FLAG_RETIRED_MASK ((1u << 0) | (1u << 2) | (1u << 4))
#define SGL_CHUNK_FLAG_ENC    (1u << 4)

static inline uint16_t sgl_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t sgl_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t sgl_le64(const uint8_t *p)
{
    return (uint64_t)sgl_le32(p) | ((uint64_t)sgl_le32(p + 4) << 32);
}

static inline int sgl_tag_eq(const uint8_t tag[4], const char *s)
{
    return tag[0] == (uint8_t)s[0] && tag[1] == (uint8_t)s[1] &&
           tag[2] == (uint8_t)s[2] && tag[3] == (uint8_t)s[3];
}

typedef struct {
    uint8_t type[4];
    uint64_t offset;
    uint64_t size_uncompressed;
    uint64_t size_compressed;
    uint32_t flags;
} sgl_chunk_t;

typedef struct {
    uint32_t version;
    uint64_t dir_offset;
    uint32_t chunk_count;
    uint32_t flags;
    uint64_t total_uncompressed_size;
} sgl_header_t;

typedef struct {
    uint32_t head_version;
    char encoder_name[257];
    uint64_t created_unix_sec;
    uint32_t display_width_px;
    uint32_t display_height_px;
    uint32_t build_width_um;
    uint32_t build_depth_um;
    uint32_t build_height_um;
    uint32_t layer_height_um;
    uint32_t total_layers;
} sgl_head_t;

typedef struct {
    uint32_t data_size;
    uint32_t first_lrov;
    uint32_t first_layr;
    uint32_t additional_sector_count;
    uint64_t data_offset;
    uint32_t sector_id;
} sgl_ltbl_entry_t;

/* Per-layer timing/motion fields (integer units per LUMEN §4.2 & §8) */
typedef struct {
    int has_normal_exposure_ms;
    int has_bottom_exposure_ms;
    int has_bottom_layer_count;
    int has_transition_layer_count;
    int has_layer_height_um;
    int has_lift_slow_distance_um;
    int has_lift_slow_speed_um_min;
    int has_lift_fast_distance_um;
    int has_lift_fast_speed_um_min;
    int has_retract_fast_distance_um;
    int has_retract_fast_speed_um_min;
    int has_retract_slow_distance_um;
    int has_retract_slow_speed_um_min;
    int has_bottom_lift_slow_distance_um;
    int has_bottom_lift_slow_speed_um_min;
    int has_bottom_lift_fast_distance_um;
    int has_bottom_lift_fast_speed_um_min;
    int has_bottom_retract_fast_distance_um;
    int has_bottom_retract_fast_speed_um_min;
    int has_bottom_retract_slow_distance_um;
    int has_bottom_retract_slow_speed_um_min;
    int has_wait_before_ms;
    int has_wait_after_cure_ms;
    int has_wait_after_lift_ms;
    int has_bottom_wait_before_ms;
    int has_bottom_wait_after_cure_ms;
    int has_bottom_wait_after_lift_ms;
    int has_light_pwm;
    int has_bottom_light_pwm;
    int has_vat_temp_c;
    int has_chamber_temp_c;
    int has_est_time_sec;
    int has_est_resin_ml;
    int err;

    uint64_t meta_version;
    uint64_t normal_exposure_ms;
    uint64_t bottom_exposure_ms;
    uint64_t bottom_layer_count;
    uint64_t transition_layer_count;
    uint64_t layer_height_um;

    uint64_t lift_slow_distance_um;
    uint64_t lift_slow_speed_um_min;
    uint64_t lift_fast_distance_um;
    uint64_t lift_fast_speed_um_min;
    uint64_t retract_fast_distance_um;
    uint64_t retract_fast_speed_um_min;
    uint64_t retract_slow_distance_um;
    uint64_t retract_slow_speed_um_min;

    uint64_t bottom_lift_slow_distance_um;
    uint64_t bottom_lift_slow_speed_um_min;
    uint64_t bottom_lift_fast_distance_um;
    uint64_t bottom_lift_fast_speed_um_min;
    uint64_t bottom_retract_fast_distance_um;
    uint64_t bottom_retract_fast_speed_um_min;
    uint64_t bottom_retract_slow_distance_um;
    uint64_t bottom_retract_slow_speed_um_min;

    uint64_t wait_before_ms;
    uint64_t wait_after_cure_ms;
    uint64_t wait_after_lift_ms;
    uint64_t bottom_wait_before_ms;
    uint64_t bottom_wait_after_cure_ms;
    uint64_t bottom_wait_after_lift_ms;

    uint64_t light_pwm;
    uint64_t bottom_light_pwm;

    double vat_temp_c;
    double chamber_temp_c;
    uint64_t est_time_sec;
    double est_resin_ml;
} sgl_meta_t;

typedef struct {
    uint32_t layer_height_um;
    uint32_t exposure_ms;
    uint32_t wait_before_ms;
    uint32_t wait_after_cure_ms;
    uint32_t wait_after_lift_ms;
    uint32_t lift_slow_dist_um;
    uint32_t lift_slow_speed_um_min;
    uint32_t lift_fast_dist_um;
    uint32_t lift_fast_speed_um_min;
    uint32_t retract_fast_dist_um;
    uint32_t retract_fast_speed_um_min;
    uint32_t retract_slow_dist_um;
    uint32_t retract_slow_speed_um_min;
    uint16_t light_pwm;
} sgl_layer_params_t;

static inline int sgl_parse_header(const uint8_t buf[32], sgl_header_t *h)
{
    if (!sgl_tag_eq(buf, "LUMN"))
        return -1;
    h->version = sgl_le32(buf + 4);
    h->dir_offset = sgl_le64(buf + 8);
    h->chunk_count = sgl_le32(buf + 16);
    h->flags = sgl_le32(buf + 20);
    h->total_uncompressed_size = sgl_le64(buf + 24);
    return 0;
}

static inline void sgl_parse_chunk_desc(const uint8_t buf[32], sgl_chunk_t *c)
{
    memcpy(c->type, buf, 4);
    c->offset = sgl_le64(buf + 4);
    c->size_uncompressed = sgl_le64(buf + 12);
    c->size_compressed = sgl_le64(buf + 20);
    c->flags = sgl_le32(buf + 28);
}

static inline int sgl_parse_head(const uint8_t *buf, size_t len, sgl_head_t *hd)
{
    memset(hd, 0, sizeof(*hd));
    if (len < 44)
        return -1;
    hd->head_version = sgl_le32(buf);
    if (hd->head_version != 1u)
        return -1;
    uint32_t nlen = sgl_le32(buf + 4);
    if (nlen > 256u || len != (size_t)(44u + nlen))
        return -1;
    memcpy(hd->encoder_name, buf + 8, nlen);
    hd->encoder_name[nlen] = '\0';
    size_t o = 8u + nlen;
    hd->created_unix_sec = sgl_le64(buf + o);
    hd->display_width_px = sgl_le32(buf + o + 8);
    hd->display_height_px = sgl_le32(buf + o + 12);
    hd->build_width_um = sgl_le32(buf + o + 16);
    hd->build_depth_um = sgl_le32(buf + o + 20);
    hd->build_height_um = sgl_le32(buf + o + 24);
    hd->layer_height_um = sgl_le32(buf + o + 28);
    hd->total_layers = sgl_le32(buf + o + 32);
    return 0;
}

static int sgl_meta_kv_cb(void *ctx, const char *k, size_t klen,
                          const char *v, size_t vlen)
{
    sgl_meta_t *m = (sgl_meta_t *)ctx;
    uint64_t u;
    double d;
#define SGL_U64(name, field, flag) \
    if (sgl_js_key_eq(k, klen, name)) { \
        if (sgl_js_parse_u64(v, vlen, &u) != 0) { m->err = -1; return -1; } \
        m->field = u; m->flag = 1; return 0; \
    }
#define SGL_U64_PWM(name, field, flag) \
    if (sgl_js_key_eq(k, klen, name)) { \
        if (sgl_js_parse_u64(v, vlen, &u) != 0 || u > 255u) { m->err = -2; return -2; } \
        m->field = u; m->flag = 1; return 0; \
    }

    if (sgl_js_key_eq(k, klen, "meta_version")) {
        if (sgl_js_parse_u64(v, vlen, &u) != 0) { m->err = -1; return -1; }
        m->meta_version = u;
        return 0;
    }
    SGL_U64("normal_exposure_ms", normal_exposure_ms, has_normal_exposure_ms)
    SGL_U64("bottom_exposure_ms", bottom_exposure_ms, has_bottom_exposure_ms)
    SGL_U64("bottom_layer_count", bottom_layer_count, has_bottom_layer_count)
    SGL_U64("transition_layer_count", transition_layer_count, has_transition_layer_count)
    SGL_U64("layer_height_um", layer_height_um, has_layer_height_um)
    SGL_U64("lift_slow_distance_um", lift_slow_distance_um, has_lift_slow_distance_um)
    SGL_U64("lift_slow_speed_um_min", lift_slow_speed_um_min, has_lift_slow_speed_um_min)
    SGL_U64("lift_fast_distance_um", lift_fast_distance_um, has_lift_fast_distance_um)
    SGL_U64("lift_fast_speed_um_min", lift_fast_speed_um_min, has_lift_fast_speed_um_min)
    SGL_U64("retract_fast_distance_um", retract_fast_distance_um, has_retract_fast_distance_um)
    SGL_U64("retract_fast_speed_um_min", retract_fast_speed_um_min, has_retract_fast_speed_um_min)
    SGL_U64("retract_slow_distance_um", retract_slow_distance_um, has_retract_slow_distance_um)
    SGL_U64("retract_slow_speed_um_min", retract_slow_speed_um_min, has_retract_slow_speed_um_min)

    SGL_U64("bottom_lift_slow_distance_um", bottom_lift_slow_distance_um, has_bottom_lift_slow_distance_um)
    SGL_U64("bottom_lift_slow_speed_um_min", bottom_lift_slow_speed_um_min, has_bottom_lift_slow_speed_um_min)
    SGL_U64("bottom_lift_fast_distance_um", bottom_lift_fast_distance_um, has_bottom_lift_fast_distance_um)
    SGL_U64("bottom_lift_fast_speed_um_min", bottom_lift_fast_speed_um_min, has_bottom_lift_fast_speed_um_min)
    SGL_U64("bottom_retract_fast_distance_um", bottom_retract_fast_distance_um, has_bottom_retract_fast_distance_um)
    SGL_U64("bottom_retract_fast_speed_um_min", bottom_retract_fast_speed_um_min, has_bottom_retract_fast_speed_um_min)
    SGL_U64("bottom_retract_slow_distance_um", bottom_retract_slow_distance_um, has_bottom_retract_slow_distance_um)
    SGL_U64("bottom_retract_slow_speed_um_min", bottom_retract_slow_speed_um_min, has_bottom_retract_slow_speed_um_min)

    SGL_U64("wait_time_before_cure_ms", wait_before_ms, has_wait_before_ms)
    SGL_U64("wait_time_after_cure_ms", wait_after_cure_ms, has_wait_after_cure_ms)
    SGL_U64("wait_time_after_lift_ms", wait_after_lift_ms, has_wait_after_lift_ms)
    SGL_U64("bottom_wait_time_before_cure_ms", bottom_wait_before_ms, has_bottom_wait_before_ms)
    SGL_U64("bottom_wait_time_after_cure_ms", bottom_wait_after_cure_ms, has_bottom_wait_after_cure_ms)
    SGL_U64("bottom_wait_time_after_lift_ms", bottom_wait_after_lift_ms, has_bottom_wait_after_lift_ms)

    SGL_U64_PWM("light_pwm", light_pwm, has_light_pwm)
    SGL_U64_PWM("bottom_light_pwm", bottom_light_pwm, has_bottom_light_pwm)
    SGL_U64("estimated_print_time_sec", est_time_sec, has_est_time_sec)

    if (sgl_js_key_eq(k, klen, "vat_temperature_c")) {
        if (vlen == 4 && memcmp(v, "null", 4) == 0) return 0;
        if (sgl_js_parse_double(v, vlen, &d) != 0) { m->err = -1; return -1; }
        m->vat_temp_c = d; m->has_vat_temp_c = 1; return 0;
    }
    if (sgl_js_key_eq(k, klen, "chamber_temperature_c")) {
        if (vlen == 4 && memcmp(v, "null", 4) == 0) return 0;
        if (sgl_js_parse_double(v, vlen, &d) != 0) { m->err = -1; return -1; }
        m->chamber_temp_c = d; m->has_chamber_temp_c = 1; return 0;
    }
    if (sgl_js_key_eq(k, klen, "estimated_resin_volume_ml")) {
        if (sgl_js_parse_double(v, vlen, &d) != 0) { m->err = -1; return -1; }
        m->est_resin_ml = d; m->has_est_resin_ml = 1; return 0;
    }
#undef SGL_U64
#undef SGL_U64_PWM
    return 0;
}

/* Parse META JSON. Returns 0 on success, -1 syntax/missing req, -2 pwm out of range. */
static inline int sgl_parse_meta(const char *json, size_t len, sgl_meta_t *m)
{
    memset(m, 0, sizeof(*m));
    m->light_pwm = 255u;
    m->bottom_light_pwm = 255u;
    if (sgl_js_iter_obj(json, len, sgl_meta_kv_cb, m) != 0)
        return m->err ? m->err : -1;
    if (m->meta_version != 1u ||
        !m->has_normal_exposure_ms || !m->has_bottom_exposure_ms ||
        !m->has_bottom_layer_count || !m->has_transition_layer_count ||
        !m->has_layer_height_um || !m->has_lift_slow_distance_um ||
        !m->has_lift_slow_speed_um_min || !m->has_retract_fast_distance_um ||
        !m->has_retract_fast_speed_um_min)
        return -1;
    /* Per §4.2 step 4: absent bottom_* inherits resolved normal value */
    if (!m->has_bottom_lift_slow_distance_um) m->bottom_lift_slow_distance_um = m->lift_slow_distance_um;
    if (!m->has_bottom_lift_slow_speed_um_min) m->bottom_lift_slow_speed_um_min = m->lift_slow_speed_um_min;
    if (!m->has_bottom_lift_fast_distance_um) m->bottom_lift_fast_distance_um = m->lift_fast_distance_um;
    if (!m->has_bottom_lift_fast_speed_um_min) m->bottom_lift_fast_speed_um_min = m->lift_fast_speed_um_min;
    if (!m->has_bottom_retract_fast_distance_um) m->bottom_retract_fast_distance_um = m->retract_fast_distance_um;
    if (!m->has_bottom_retract_fast_speed_um_min) m->bottom_retract_fast_speed_um_min = m->retract_fast_speed_um_min;
    if (!m->has_bottom_retract_slow_distance_um) m->bottom_retract_slow_distance_um = m->retract_slow_distance_um;
    if (!m->has_bottom_retract_slow_speed_um_min) m->bottom_retract_slow_speed_um_min = m->retract_slow_speed_um_min;
    if (!m->has_bottom_wait_before_ms) m->bottom_wait_before_ms = m->wait_before_ms;
    if (!m->has_bottom_wait_after_cure_ms) m->bottom_wait_after_cure_ms = m->wait_after_cure_ms;
    if (!m->has_bottom_wait_after_lift_ms) m->bottom_wait_after_lift_ms = m->wait_after_lift_ms;
    if (!m->has_bottom_light_pwm) m->bottom_light_pwm = m->light_pwm;
    return 0;
}

/* Parse sparse LROV delta JSON (no required fields). */
static inline int sgl_parse_lrov(const char *json, size_t len, sgl_meta_t *ov)
{
    memset(ov, 0, sizeof(*ov));
    if (sgl_js_iter_obj(json, len, sgl_meta_kv_cb, ov) != 0)
        return ov->err ? ov->err : -1;
    return 0;
}

/* §8 exact integer rounding: round((b * (N - k) + n * k) / N), half away from zero */
static inline uint32_t sgl_blend_u64(uint64_t b, uint64_t n, uint64_t k, uint64_t N)
{
    uint64_t num = b * (N - k) + n * k;
    return (uint32_t)((num + (N / 2u)) / N);
}

/* Resolve per-layer parameters using META + §8 blending + optional LROV delta. */
static inline void sgl_resolve_layer(const sgl_meta_t *m, uint32_t layer_idx,
                                     const sgl_meta_t *lrov, sgl_layer_params_t *out)
{
    uint64_t bot = m->bottom_layer_count;
    uint64_t trn = m->transition_layer_count;
    out->layer_height_um = (uint32_t)m->layer_height_um;

    if ((uint64_t)layer_idx < bot) {
        out->exposure_ms = (uint32_t)m->bottom_exposure_ms;
        out->wait_before_ms = (uint32_t)m->bottom_wait_before_ms;
        out->wait_after_cure_ms = (uint32_t)m->bottom_wait_after_cure_ms;
        out->wait_after_lift_ms = (uint32_t)m->bottom_wait_after_lift_ms;
        out->lift_slow_dist_um = (uint32_t)m->bottom_lift_slow_distance_um;
        out->lift_slow_speed_um_min = (uint32_t)m->bottom_lift_slow_speed_um_min;
        out->lift_fast_dist_um = (uint32_t)m->bottom_lift_fast_distance_um;
        out->lift_fast_speed_um_min = (uint32_t)m->bottom_lift_fast_speed_um_min;
        out->retract_fast_dist_um = (uint32_t)m->bottom_retract_fast_distance_um;
        out->retract_fast_speed_um_min = (uint32_t)m->bottom_retract_fast_speed_um_min;
        out->retract_slow_dist_um = (uint32_t)m->bottom_retract_slow_distance_um;
        out->retract_slow_speed_um_min = (uint32_t)m->bottom_retract_slow_speed_um_min;
        out->light_pwm = (uint16_t)m->bottom_light_pwm;
    } else if ((uint64_t)layer_idx < bot + trn) {
        uint64_t N = trn + 1u;
        uint64_t k = (uint64_t)layer_idx - bot + 1u;
        out->exposure_ms = sgl_blend_u64(m->bottom_exposure_ms, m->normal_exposure_ms, k, N);
        out->wait_before_ms = sgl_blend_u64(m->bottom_wait_before_ms, m->wait_before_ms, k, N);
        out->wait_after_cure_ms = sgl_blend_u64(m->bottom_wait_after_cure_ms, m->wait_after_cure_ms, k, N);
        out->wait_after_lift_ms = sgl_blend_u64(m->bottom_wait_after_lift_ms, m->wait_after_lift_ms, k, N);
        out->lift_slow_dist_um = sgl_blend_u64(m->bottom_lift_slow_distance_um, m->lift_slow_distance_um, k, N);
        out->lift_slow_speed_um_min = sgl_blend_u64(m->bottom_lift_slow_speed_um_min, m->lift_slow_speed_um_min, k, N);
        out->lift_fast_dist_um = sgl_blend_u64(m->bottom_lift_fast_distance_um, m->lift_fast_distance_um, k, N);
        out->lift_fast_speed_um_min = sgl_blend_u64(m->bottom_lift_fast_speed_um_min, m->lift_fast_speed_um_min, k, N);
        out->retract_fast_dist_um = sgl_blend_u64(m->bottom_retract_fast_distance_um, m->retract_fast_distance_um, k, N);
        out->retract_fast_speed_um_min = sgl_blend_u64(m->bottom_retract_fast_speed_um_min, m->retract_fast_speed_um_min, k, N);
        out->retract_slow_dist_um = sgl_blend_u64(m->bottom_retract_slow_distance_um, m->retract_slow_distance_um, k, N);
        out->retract_slow_speed_um_min = sgl_blend_u64(m->bottom_retract_slow_speed_um_min, m->retract_slow_speed_um_min, k, N);
        out->light_pwm = (uint16_t)m->light_pwm; /* PWM does not interpolate (§8) */
    } else {
        out->exposure_ms = (uint32_t)m->normal_exposure_ms;
        out->wait_before_ms = (uint32_t)m->wait_before_ms;
        out->wait_after_cure_ms = (uint32_t)m->wait_after_cure_ms;
        out->wait_after_lift_ms = (uint32_t)m->wait_after_lift_ms;
        out->lift_slow_dist_um = (uint32_t)m->lift_slow_distance_um;
        out->lift_slow_speed_um_min = (uint32_t)m->lift_slow_speed_um_min;
        out->lift_fast_dist_um = (uint32_t)m->lift_fast_distance_um;
        out->lift_fast_speed_um_min = (uint32_t)m->lift_fast_speed_um_min;
        out->retract_fast_dist_um = (uint32_t)m->retract_fast_distance_um;
        out->retract_fast_speed_um_min = (uint32_t)m->retract_fast_speed_um_min;
        out->retract_slow_dist_um = (uint32_t)m->retract_slow_distance_um;
        out->retract_slow_speed_um_min = (uint32_t)m->retract_slow_speed_um_min;
        out->light_pwm = (uint16_t)m->light_pwm;
    }

    if (lrov) {
        if (lrov->has_layer_height_um) out->layer_height_um = (uint32_t)lrov->layer_height_um;
        if (lrov->has_normal_exposure_ms) out->exposure_ms = (uint32_t)lrov->normal_exposure_ms;
        if (lrov->has_wait_before_ms) out->wait_before_ms = (uint32_t)lrov->wait_before_ms;
        if (lrov->has_wait_after_cure_ms) out->wait_after_cure_ms = (uint32_t)lrov->wait_after_cure_ms;
        if (lrov->has_wait_after_lift_ms) out->wait_after_lift_ms = (uint32_t)lrov->wait_after_lift_ms;
        if (lrov->has_lift_slow_distance_um) out->lift_slow_dist_um = (uint32_t)lrov->lift_slow_distance_um;
        if (lrov->has_lift_slow_speed_um_min) out->lift_slow_speed_um_min = (uint32_t)lrov->lift_slow_speed_um_min;
        if (lrov->has_lift_fast_distance_um) out->lift_fast_dist_um = (uint32_t)lrov->lift_fast_distance_um;
        if (lrov->has_lift_fast_speed_um_min) out->lift_fast_speed_um_min = (uint32_t)lrov->lift_fast_speed_um_min;
        if (lrov->has_retract_fast_distance_um) out->retract_fast_dist_um = (uint32_t)lrov->retract_fast_distance_um;
        if (lrov->has_retract_fast_speed_um_min) out->retract_fast_speed_um_min = (uint32_t)lrov->retract_fast_speed_um_min;
        if (lrov->has_retract_slow_distance_um) out->retract_slow_dist_um = (uint32_t)lrov->retract_slow_distance_um;
        if (lrov->has_retract_slow_speed_um_min) out->retract_slow_speed_um_min = (uint32_t)lrov->retract_slow_speed_um_min;
        if (lrov->has_light_pwm) out->light_pwm = (uint16_t)lrov->light_pwm;
    }
}

/* ---- MULTI_SECTOR per-sector META.sectors[] overrides (§4.2 & §8) ---- */
#define SGL_MAX_SECTORS 8u

typedef struct {
    uint32_t sector_id;
    sgl_meta_t meta;
} sgl_sector_entry_t;

typedef struct {
    uint32_t count;
    sgl_sector_entry_t items[SGL_MAX_SECTORS];
} sgl_sectors_t;

typedef struct {
    sgl_meta_t ov;
    int has_id;
    uint32_t id;
} sgl_sec_parse_t;

static int sgl_sec_kv_cb(void *ctx, const char *k, size_t klen,
                         const char *v, size_t vlen)
{
    sgl_sec_parse_t *sp = (sgl_sec_parse_t *)ctx;
    if (sgl_js_key_eq(k, klen, "sector_id")) {
        uint64_t u = 0;
        if (sgl_js_parse_u64(v, vlen, &u) != 0 || u < 1u || u > 0xFFFFFFFFu) {
            sp->ov.err = -1;
            return -1;
        }
        sp->id = (uint32_t)u;
        sp->has_id = 1;
        return 0;
    }
    return sgl_meta_kv_cb(&sp->ov, k, klen, v, vlen);
}

typedef struct {
    const sgl_meta_t *base;
    sgl_sectors_t *out;
    int err;
} sgl_secs_find_t;

static int sgl_secs_top_cb(void *ctx, const char *k, size_t klen,
                           const char *v, size_t vlen)
{
    sgl_secs_find_t *sf = (sgl_secs_find_t *)ctx;
    if (!sgl_js_key_eq(k, klen, "sectors"))
        return 0;
    const char *p = v, *end = v + vlen;
    sgl_js_ws(&p, end);
    if (p >= end || *p != '[') { sf->err = -1; return -1; }
    p++;
    sgl_js_ws(&p, end);
    if (p < end && *p == ']') return 0;
    for (;;) {
        sgl_js_ws(&p, end);
        const char *es = p;
        if (p >= end || *p != '{' || sgl_js_skip_val(&p, end, 1) != 0) {
            sf->err = -1; return -1;
        }
        if (sf->out->count >= SGL_MAX_SECTORS) {
            sf->err = -1; return -1;
        }
        sgl_sec_parse_t sp;
        memset(&sp, 0, sizeof sp);
        if (sgl_js_iter_obj(es, (size_t)(p - es), sgl_sec_kv_cb, &sp) != 0 || !sp.has_id) {
            sf->err = -1; return -1;
        }
        for (uint32_t i = 0; i < sf->out->count; i++) {
            if (sf->out->items[i].sector_id == sp.id) { sf->err = -1; return -1; }
        }
        /* Start from base META and overlay fields explicitly set in this sector */
        sgl_meta_t m = *sf->base;
        const sgl_meta_t *o = &sp.ov;
        if (o->has_normal_exposure_ms) m.normal_exposure_ms = o->normal_exposure_ms;
        if (o->has_bottom_exposure_ms) m.bottom_exposure_ms = o->bottom_exposure_ms;
        if (o->has_bottom_layer_count) m.bottom_layer_count = o->bottom_layer_count;
        if (o->has_transition_layer_count) m.transition_layer_count = o->transition_layer_count;
        if (o->has_layer_height_um) m.layer_height_um = o->layer_height_um;
        if (o->has_lift_slow_distance_um) m.lift_slow_distance_um = o->lift_slow_distance_um;
        if (o->has_lift_slow_speed_um_min) m.lift_slow_speed_um_min = o->lift_slow_speed_um_min;
        if (o->has_lift_fast_distance_um) m.lift_fast_distance_um = o->lift_fast_distance_um;
        if (o->has_lift_fast_speed_um_min) m.lift_fast_speed_um_min = o->lift_fast_speed_um_min;
        if (o->has_retract_fast_distance_um) m.retract_fast_distance_um = o->retract_fast_distance_um;
        if (o->has_retract_fast_speed_um_min) m.retract_fast_speed_um_min = o->retract_fast_speed_um_min;
        if (o->has_retract_slow_distance_um) m.retract_slow_distance_um = o->retract_slow_distance_um;
        if (o->has_retract_slow_speed_um_min) m.retract_slow_speed_um_min = o->retract_slow_speed_um_min;
        if (o->has_bottom_lift_slow_distance_um) m.bottom_lift_slow_distance_um = o->bottom_lift_slow_distance_um;
        else if (o->has_lift_slow_distance_um && !sf->base->has_bottom_lift_slow_distance_um) m.bottom_lift_slow_distance_um = m.lift_slow_distance_um;
        if (o->has_bottom_lift_slow_speed_um_min) m.bottom_lift_slow_speed_um_min = o->bottom_lift_slow_speed_um_min;
        else if (o->has_lift_slow_speed_um_min && !sf->base->has_bottom_lift_slow_speed_um_min) m.bottom_lift_slow_speed_um_min = m.lift_slow_speed_um_min;
        if (o->has_wait_before_ms) m.wait_before_ms = o->wait_before_ms;
        if (o->has_wait_after_cure_ms) m.wait_after_cure_ms = o->wait_after_cure_ms;
        if (o->has_wait_after_lift_ms) m.wait_after_lift_ms = o->wait_after_lift_ms;
        if (o->has_bottom_wait_before_ms) m.bottom_wait_before_ms = o->bottom_wait_before_ms;
        else if (o->has_wait_before_ms && !sf->base->has_bottom_wait_before_ms) m.bottom_wait_before_ms = m.wait_before_ms;
        if (o->has_light_pwm) m.light_pwm = o->light_pwm;
        if (o->has_bottom_light_pwm) m.bottom_light_pwm = o->bottom_light_pwm;
        else if (o->has_light_pwm && !sf->base->has_bottom_light_pwm) m.bottom_light_pwm = m.light_pwm;

        sf->out->items[sf->out->count].sector_id = sp.id;
        sf->out->items[sf->out->count].meta = m;
        sf->out->count++;

        sgl_js_ws(&p, end);
        if (p >= end) { sf->err = -1; return -1; }
        if (*p == ']') return 0;
        if (*p != ',') { sf->err = -1; return -1; }
        p++;
    }
}

static inline int sgl_parse_meta_sectors(const char *json, size_t len,
                                         const sgl_meta_t *base, sgl_sectors_t *out)
{
    memset(out, 0, sizeof *out);
    sgl_secs_find_t sf = { base, out, 0 };
    if (sgl_js_iter_obj(json, len, sgl_secs_top_cb, &sf) != 0 || sf.err)
        return -1;
    return 0;
}

static inline const sgl_meta_t *sgl_sector_meta(const sgl_meta_t *base,
                                                const sgl_sectors_t *secs,
                                                uint32_t sector_id)
{
    if (sector_id == 0 || !secs)
        return base;
    for (uint32_t i = 0; i < secs->count; i++)
        if (secs->items[i].sector_id == sector_id)
            return &secs->items[i].meta;
    return base;
}

#endif /* SGLUMEN_META_H */
