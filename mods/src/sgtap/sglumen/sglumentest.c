/*
 * sglumentest.c - Host unit tests for sglumen_{crc,json,ree,rle,meta,goo}.h.
 * Compile: gcc -O2 -Wall -Wextra -Werror -o /tmp/sglumentest mods/src/sgtap/sglumen/sglumentest.c && /tmp/sglumentest
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "sglumen_crc.h"
#include "sglumen_json.h"
#include "sglumen_ree.h"
#include "sglumen_rle.h"
#include "sglumen_meta.h"
#include "sglumen_goo.h"

typedef struct {
    uint8_t pix[128];
    size_t n;
    size_t cap;
} pixbuf_t;

static int emit_pix(void *ctx, uint8_t gray, uint32_t len)
{
    pixbuf_t *pb = (pixbuf_t *)ctx;
    if (pb->n + len > pb->cap) return -1;
    memset(pb->pix + pb->n, gray, len);
    pb->n += len;
    return 0;
}

typedef struct {
    uint8_t *buf;
    size_t len;
    size_t cap;
} vec_t;

static int vec_write(void *ctx, const uint8_t *data, size_t len)
{
    vec_t *v = (vec_t *)ctx;
    if (v->len + len > v->cap) return -1;
    memcpy(v->buf + v->len, data, len);
    v->len += len;
    return 0;
}

static void test_crc_and_sha256(void)
{
    const char *s = "123456789";
    assert(sgl_crc32c(s, 9) == 0xE3069283u);

    uint8_t h[32];
    sgl_sha256("abc", 3, h);
    static const uint8_t expect_abc[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
    };
    assert(memcmp(h, expect_abc, 32) == 0);
    printf("  [ok] CRC-32C + SHA-256\n");
}

static void test_ree_all_tags(void)
{
    /* Tag 0x00: Binary REE - 10 px: 0x00 x 3, 0xFF x 4, 0x00 x 3 */
    static const uint8_t bin_stream[] = {
        0x00, /* tag */
        0x00, /* first_value */
        0x03, /* run_count = 3 */
        0x02, 0x00, 0x00, 0x00, /* PLANES lengths: 2,0,0,0 */
        0x03, 0x04 /* run lengths 3, 4 (final 3 implicit) */
    };
    pixbuf_t pb = { {0}, 0, sizeof(pb.pix) };
    assert(sgl_ree_decode_slice(bin_stream, sizeof(bin_stream), 10, emit_pix, &pb) == 0);
    assert(pb.n == 10);
    for (int i = 0; i < 10; i++)
        assert(pb.pix[i] == ((i >= 3 && i < 7) ? 0xFF : 0x00));

    /* Tag 0x01: Grayscale REE - 6 px: 10x2, 200x1, 50x3 */
    static const uint8_t gray_stream[] = {
        0x01, 0x03,
        10, 200, 50,
        0x02, 0x00, 0x00, 0x00,
        2, 1
    };
    memset(&pb, 0, sizeof(pb)); pb.cap = sizeof(pb.pix);
    assert(sgl_ree_decode_slice(gray_stream, sizeof(gray_stream), 6, emit_pix, &pb) == 0);
    assert(pb.n == 6 && pb.pix[0] == 10 && pb.pix[1] == 10 && pb.pix[2] == 200 && pb.pix[3] == 50 && pb.pix[5] == 50);

    /* Tag 0x02: Split REE - 8 px: core 00x4 FFx4, AA at idx 3 (0x60), idx 4 (0x90) */
    static const uint8_t split_stream[] = {
        0x02, 0x00, 0x02,
        0x01, 0x00, 0x00, 0x00, 0x04, /* core lengths: [4] */
        0x02,                         /* aa_count = 2 */
        0x02, 0x00, 0x00, 0x00, 0x03, 0x01, /* aa_pos deltas: [3, +1] -> idx 3, 4 */
        0x60, 0x90
    };
    memset(&pb, 0, sizeof(pb)); pb.cap = sizeof(pb.pix);
    assert(sgl_ree_decode_slice(split_stream, sizeof(split_stream), 8, emit_pix, &pb) == 0);
    assert(pb.n == 8 && pb.pix[2] == 0x00 && pb.pix[3] == 0x60 && pb.pix[4] == 0x90 && pb.pix[5] == 0xFF);

    /* Tag 0x03: Exact worked example from LUMEN v1.0 §5.6 (12 px) */
    static const uint8_t att_stream[] = {
        0x03, 0xFF, 0x05,
        0x02, 0x00, 0x00, 0x00, 0x01, 0x06,
        0x02, 0x00, 0x00, 0x00, 0x03, 0x01,
        0x04,
        0x21, 0x01,
        0x01,
        0x01, 0x00, 0x00, 0x00, 0x06,
        0x04, 0x01, 0x00, 0x00, 0xC0, 0x5F, 0x1F, 0x60, 0x01
    };
    static const uint8_t expect_att[12] = {
        0xC0, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x90, 0x80, 0x00, 0x00, 0xB0, 0xFF
    };
    memset(&pb, 0, sizeof(pb)); pb.cap = sizeof(pb.pix);
    assert(sgl_ree_decode_slice(att_stream, sizeof(att_stream), 12, emit_pix, &pb) == 0);
    assert(pb.n == 12 && memcmp(pb.pix, expect_att, 12) == 0);

    printf("  [ok] REE tags 0x00, 0x01, 0x02, 0x03 (§5.6 worked example)\n");
}

static void test_rle_geometry(void)
{
    /* Verify half-row encoding & exact pixel count on 16K/12K/M5U dims */
    const uint32_t dims[3][3] = {
        { 15120u, 6230u, 72u },
        { 11520u, 5120u, 125u },
        { 8520u,  4320u, 125u }
    };
    uint8_t *out = (uint8_t *)malloc(2 * 1024 * 1024);
    assert(out != NULL);
    for (int t = 0; t < 3; t++) {
        uint32_t w = dims[t][0], h = dims[t][1], mr = dims[t][2];
        vec_t v = { out, 0, 2 * 1024 * 1024 };
        sgl_rle_enc_t e;
        sgl_rle_init(&e, w, h, mr, vec_write, &v);
        assert(sgl_rle_emit(&e, 0x00, w * h) == 0);
        assert(sgl_rle_finish(&e) == 0);
        uint32_t half_px = w / 2u;
        uint32_t full = (half_px - 1u) / mr;
        uint32_t rem = (half_px - 1u) % mr;
        uint32_t expected_hr = 1u + full + (rem ? 1u : 0u);
        assert(v.len == (size_t)expected_hr * (h * 2u));
        assert(out[0] == 0x80u);
    }
    free(out);
    assert(sgl_gray8_to_fpga(0) == 0x80u);
    assert(sgl_gray8_to_fpga(255) == 0xFCu);
    printf("  [ok] FPGA half-row RLE (16K/12K/M5U)\n");
}

static void test_meta_blend_and_goo_tag(void)
{
    const char *mj = "{"
        "\"meta_version\":1,"
        "\"normal_exposure_ms\":2000,"
        "\"bottom_exposure_ms\":20000,"
        "\"bottom_layer_count\":2,"
        "\"transition_layer_count\":2,"
        "\"layer_height_um\":50,"
        "\"lift_slow_distance_um\":5000,"
        "\"lift_slow_speed_um_min\":60000,"
        "\"retract_fast_distance_um\":5000,"
        "\"retract_fast_speed_um_min\":150000,"
        "\"light_pwm\":240,"
        "\"bottom_light_pwm\":255"
        "}";
    sgl_meta_t m, ov;
    assert(sgl_parse_meta(mj, strlen(mj), &m) == 0);
    sgl_layer_params_t lp;
    sgl_resolve_layer(&m, 0, NULL, &lp);
    assert(lp.exposure_ms == 20000 && lp.light_pwm == 255);
    /* Transition k=1, N=3: (20000*2 + 2000*1)/3 = 14000 */
    sgl_resolve_layer(&m, 2, NULL, &lp);
    assert(lp.exposure_ms == 14000 && lp.light_pwm == 240);
    /* Normal layer + LROV override */
    const char *lj = "{\"normal_exposure_ms\":3333,\"light_pwm\":180}";
    assert(sgl_parse_lrov(lj, strlen(lj), &ov) == 0);
    sgl_resolve_layer(&m, 4, &ov, &lp);
    assert(lp.exposure_ms == 3333 && lp.light_pwm == 180);

    /* CFWLUM header tag round-trip */
    uint8_t *hdr = (uint8_t *)calloc(1, SGL_GOO_HDR_SZ);
    sgl_head_t hd;
    memset(&hd, 0, sizeof(hd));
    hd.display_width_px = 11520; hd.display_height_px = 5120;
    hd.total_layers = 10;
    sgl_goo_fill_header(hdr, &hd, &m, 0xDEADBEEFu, "Elegoo Saturn 4 Ultra", NULL, NULL);
    uint32_t fp = 0;
    assert(sgl_goo_parse_cfwlum(hdr, SGL_GOO_HDR_SZ, &fp) == 1 && fp == 0xDEADBEEFu);
    free(hdr);

    printf("  [ok] META §8 blending, LROV overrides, CFWLUM header\n");
}

int main(void)
{
    printf("sglumentest:\n");
    test_crc_and_sha256();
    test_ree_all_tags();
    test_rle_geometry();
    test_meta_blend_and_goo_tag();
    printf("ALL PASSED\n");
    return 0;
}
