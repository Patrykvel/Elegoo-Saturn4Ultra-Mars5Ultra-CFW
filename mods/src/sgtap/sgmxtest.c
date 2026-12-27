/* host test of sgmxmask.h: gcc -O2 -o /tmp/sgmxtest sgmxtest.c && /tmp/sgmxtest DUMP.bin OUTPREFIX
 * writes OUTPREFIX_<litmask>.bin for every litmask 0..15; tools/analysis/mx_mask_check.py decodes and checks them. */
#include <stdio.h>
#include <stdlib.h>
#include "sgmxmask.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
static void plan_tests(void)
{
    double dt[4], tq1[4] = {5, 10, 15, 20}, tq2[4] = {3, 3, 8, 8}, tq3[4] = {20, 5, 5, 12};
    unsigned lit[4];
    int n = mxm_plan(tq1, 15, dt, lit);
    CHECK(n == 4 && dt[0] == 5 && dt[1] == 5 && dt[2] == 5 && dt[3] == 5, "plan 1: n %d", n);
    CHECK(lit[0] == 15 && lit[1] == 14 && lit[2] == 12 && lit[3] == 8, "plan 1 lit %x %x %x %x", lit[0], lit[1], lit[2], lit[3]);
    n = mxm_plan(tq2, 15, dt, lit);                       /* ties share a stage */
    CHECK(n == 2 && dt[0] == 3 && dt[1] == 5 && lit[0] == 15 && lit[1] == 12, "plan 2: n %d lit %x %x", n, lit[0], lit[1]);
    n = mxm_plan(tq3, 15, dt, lit);
    CHECK(n == 3 && dt[0] == 5 && dt[1] == 7 && dt[2] == 8 && lit[0] == 15 && lit[1] == 9 && lit[2] == 1, "plan 3: n %d lit %x %x %x", n, lit[0], lit[1], lit[2]);
    n = mxm_plan(tq1, 13, dt, lit);                       /* quadrant 1 (10 s) empty: no stage for it */
    CHECK(n == 3 && dt[0] == 5 && dt[1] == 10 && dt[2] == 5 && lit[0] == 13 && lit[1] == 12 && lit[2] == 8, "plan 4: n %d lit %x %x %x", n, lit[0], lit[1], lit[2]);
    n = mxm_plan(tq1, 0, dt, lit);
    CHECK(n == 0, "plan 5: n %d", n);
    n = mxm_plan(tq1, 8, dt, lit);                        /* only the 20 s quadrant: one stage, 20 s */
    CHECK(n == 1 && dt[0] == 20 && lit[0] == 8, "plan 6: n %d", n);
    CHECK(mxm_quad(0) == 0 && mxm_quad(1) == 1 && mxm_quad(MXM_HALFROWS / 2u - 1u) == 1 &&
          mxm_quad(MXM_HALFROWS / 2u) == 2 && mxm_quad(MXM_HALFROWS - 1u) == 3 &&
          mxm_quad(MXM_HALFROWS / 2u + 1u) == 3, "quad map");
    printf("plan tests: %s\n", fails ? "FAILED" : "ok");
}

static void zone6_tests(void)
{
    double dt[6], t6[6] = {1.5, 1.7, 1.9, 2.1, 2.3, 2.5};
    unsigned lit[6];
    int n = mxm_plan6(t6, 0x3f, dt, lit);
    CHECK(n == 6 && lit[0] == 0x3f && lit[1] == 0x3e && lit[2] == 0x3c && lit[3] == 0x38 && lit[4] == 0x30 && lit[5] == 0x20,
          "plan6: n %d lit %x %x %x %x %x %x", n, lit[0], lit[1], lit[2], lit[3], lit[4], lit[5]);
    /* Build a synthetic full-screen white RLE stream and verify mxm_build6 + mxm_parse + mxm_content6 */
    size_t cap = (size_t)MXM_HALFROWS * (MXM_BLACKLEN + 16u);
    uint8_t *raw = malloc(cap), *out = malloc(cap + (size_t)MXM_HALFROWS * 4u);
    uint32_t *off = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    uint32_t *off2 = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    size_t raw_len = 0;
    for (unsigned h = 0; h < MXM_HALFROWS; h++)
        raw_len += mxm_emit_run(raw + raw_len, 0xff, MXM_HALFPX);
    CHECK(mxm_parse(raw, raw_len, off) == 0, "zone6 raw parse");
    CHECK(mxm_content6(raw, off) == 0x3fu, "zone6 raw content %x", mxm_content6(raw, off));
    static const unsigned masks[] = {0x3f, 0x3e, 0x3c, 0x38, 0x30, 0x20, 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x15, 0x2a};
    for (size_t i = 0; i < sizeof masks / sizeof masks[0]; i++) {
        unsigned m = masks[i];
        size_t olen = mxm_build6(raw, raw_len, off, m, out);
        CHECK(mxm_parse(out, olen, off2) == 0, "zone6 build6 mask 0x%02x parse", m);
        CHECK(mxm_content6(out, off2) == m, "zone6 build6 mask 0x%02x got content 0x%02x", m, mxm_content6(out, off2));
    }
    free(raw); free(out); free(off); free(off2);
    printf("zone6 tests: %s\n", fails ? "FAILED" : "ok");
}

static void zone8_tests(void)
{
    double dt[8], t8[8] = {1.4, 1.6, 1.8, 2.0, 2.2, 2.4, 2.6, 2.8};
    unsigned lit[8];
    int n = mxm_plan8(t8, 0xff, dt, lit);
    CHECK(n == 8 && lit[0] == 0xff && lit[1] == 0xfe && lit[2] == 0xfc && lit[3] == 0xf8 &&
          lit[4] == 0xf0 && lit[5] == 0xe0 && lit[6] == 0xc0 && lit[7] == 0x80,
          "plan8: n %d lit %x %x %x %x %x %x %x %x", n, lit[0], lit[1], lit[2], lit[3], lit[4], lit[5], lit[6], lit[7]);
    size_t cap = (size_t)MXM_HALFROWS * (MXM_BLACKLEN + 16u);
    uint8_t *raw = malloc(cap), *out = malloc(cap + (size_t)MXM_HALFROWS * 4u);
    uint32_t *off = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    uint32_t *off2 = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
    size_t raw_len = 0;
    for (unsigned h = 0; h < MXM_HALFROWS; h++)
        raw_len += mxm_emit_run(raw + raw_len, 0xff, MXM_HALFPX);
    CHECK(mxm_parse(raw, raw_len, off) == 0, "zone8 raw parse");
    CHECK(mxm_content8(raw, off) == 0xffu, "zone8 raw content %x", mxm_content8(raw, off));
    static const unsigned masks[] = {0xff, 0xfe, 0xfc, 0xf8, 0xf0, 0xe0, 0xc0, 0x80, 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x55, 0xaa};
    for (size_t i = 0; i < sizeof masks / sizeof masks[0]; i++) {
        unsigned m = masks[i];
        size_t olen = mxm_build8(raw, raw_len, off, m, out);
        CHECK(mxm_parse(out, olen, off2) == 0, "zone8 build8 mask 0x%02x parse", m);
        CHECK(mxm_content8(out, off2) == m, "zone8 build8 mask 0x%02x got content 0x%02x", m, mxm_content8(out, off2));
    }
    free(raw); free(out); free(off); free(off2);
    printf("zone8 tests: %s\n", fails ? "FAILED" : "ok");
}

static void goo_hdr_tests(void)
{
    uint8_t hdr[0x44];
    int nz = 0, cz[6];
    double t[8];
    /* Non-CFW .goo header must be rejected */
    memset(hdr, 0, sizeof hdr);
    memcpy(hdr, "V3.0", 4);
    memcpy(hdr + 8, "DLP", 3);
    memcpy(hdr + 0x0c, "CHITUBOX", 8);
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 0, "reject stock goo mx");
    CHECK(mxm_parse_goo_efc(hdr, sizeof hdr, cz) == 0, "reject stock goo efc");

    /* 4-zone MX */
    memset(hdr + 0x0c, 0, 56);
    memcpy(hdr + 0x0c, "CFWMX4 1.50 2.00 2.50 3.00", 26);
    memcpy(hdr + 0x2c, "1.49", 4);
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 1 && nz == 4 &&
          t[0] == 1.5 && t[1] == 2.0 && t[2] == 2.5 && t[3] == 3.0, "parse mx4");

    /* 6-zone MX */
    memset(hdr + 0x0c, 0, 56);
    memcpy(hdr + 0x0c, "CFWMX6 1.25 1.50 1.75 2.00", 26);
    memcpy(hdr + 0x2c, "2.25 2.50", 9);
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 1 && nz == 6 &&
          t[0] == 1.25 && t[3] == 2.0 && t[4] == 2.25 && t[5] == 2.5, "parse mx6");

    /* 8-zone MX with max 5-char numbers (59.95, capped at 60 s) */
    memset(hdr + 0x0c, 0, 56);
    memcpy(hdr + 0x0c, "CFWMX8 10.25 12.50 15.75 20.00", 30);
    memcpy(hdr + 0x2c, "25.50 30.00 45.25 59.95", 23);
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 1 && nz == 8 &&
          t[0] == 10.25 && t[4] == 25.5 && t[7] > 59.94 && t[7] < 59.96, "parse mx8");

    /* Invalid MX: out of range (< 0.1 or > 60.0) or truncated second field */
    memset(hdr + 0x0c, 0, 56);
    memcpy(hdr + 0x0c, "CFWMX6 0.05 1.50 1.75 2.00", 26);
    memcpy(hdr + 0x2c, "2.25 2.50", 9);
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 0, "reject mx < 0.1");
    memset(hdr + 0x0c, 0, 56);
    memcpy(hdr + 0x0c, "CFWMX6 1.25 1.50 1.75 60.50", 27);
    memcpy(hdr + 0x2c, "2.25 2.50", 9);
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 0, "reject mx > 60.0");
    memcpy(hdr + 0x0c, "CFWMX8 1.50 1.60 1.70 1.80", 26);
    memcpy(hdr + 0x2c, "1.90 2.00", 9);
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 0, "reject mx8 missing 2 times");

    /* 6-zone EFC */
    memset(hdr + 0x0c, 0, 56);
    memcpy(hdr + 0x0c, "CFWEFC 0 100 200 300", 20);
    memcpy(hdr + 0x2c, "400 500", 7);
    CHECK(mxm_parse_goo_efc(hdr, sizeof hdr, cz) == 1 &&
          cz[0] == 0 && cz[1] == 100 && cz[2] == 200 && cz[3] == 300 && cz[4] == 400 && cz[5] == 500,
          "parse efc6");
    CHECK(mxm_parse_goo_mx(hdr, sizeof hdr, &nz, t) == 0, "efc header is not mx");

    /* Invalid EFC: out of range or fractional */
    memset(hdr + 0x0c, 0, 56);
    memcpy(hdr + 0x0c, "CFWEFC 0 100 200 1001", 21);
    memcpy(hdr + 0x2c, "400 500", 7);
    CHECK(mxm_parse_goo_efc(hdr, sizeof hdr, cz) == 0, "reject efc > 1000");

    printf("goo_hdr tests: %s\n", fails ? "FAILED" : "ok");
}

int main(int argc, char **argv)
{
    plan_tests();
    zone6_tests();
    zone8_tests();
    goo_hdr_tests();
    if (fails)
        return 1;
    if (argc < 3)
        return 0;
    static uint32_t off[MXM_HALFROWS + 1];
    FILE *f;
    long n;
    uint8_t *s, *o;
    f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    s = malloc((size_t)n); o = malloc((size_t)n);
    if (fread(s, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);
    if (mxm_parse(s, (size_t)n, off)) {
        puts("parse: REJECTED");
        return 1;
    }
    printf("parse: ok, tail %ld B, content mask %x\n", n - (long)off[MXM_HALFROWS], mxm_content(s, off));
    for (unsigned m = 0; m < 16; m++) {
        char fn[300];
        size_t k = mxm_build(s, (size_t)n, off, m, o);
        if (k > (size_t)n) { printf("mask %u: output longer (%zu > %ld)\n", m, k, n); return 1; }
        snprintf(fn, sizeof fn, "%s_%u.bin", argv[2], m);
        f = fopen(fn, "wb"); fwrite(o, 1, k, f); fclose(f);
        printf("mask %2u: %zu bytes\n", m, k);
    }
    return 0;
}
