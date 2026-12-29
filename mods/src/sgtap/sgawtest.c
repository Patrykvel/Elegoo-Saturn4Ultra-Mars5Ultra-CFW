/* Offline CPU benchmark. No SPI, display, motion, UV or printer settings.
 * Host: gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -DSGTAP_TARGET_S4U12K_REVB sgawtest.c -o /tmp/sgawtest
 * ARM: AW_TEST=1 WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh */
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <assert.h>
#include "sgaddr.h"
#include "sgawprobe.h"

#define CAP (5u << 20)
static struct aw_axis axis;
static uint8_t src[CAP], out[CAP];
static uint8_t prev_ws[MXM_HALFROWS * (MXM_BLACKLEN + 4)];
static uint32_t si[MXM_HALFROWS + 1], so[MXM_HALFROWS + 1];
static uint8_t chunk4k[4096], chunk2k[2048];

struct cmp_ctx {
    const uint8_t *expect;
    size_t expect_len;
    size_t pos;
    int fail_at;
    int calls;
};

static int flush_cmp(const uint8_t *data, size_t len, void *arg)
{
    struct cmp_ctx *ctx = arg;
    ctx->calls++;
    if (ctx->fail_at > 0 && ctx->calls == ctx->fail_at)
        return -1;
    if (ctx->expect) {
        assert(len <= ctx->expect_len - ctx->pos);
        assert(memcmp(data, ctx->expect + ctx->pos, len) == 0);
    }
    ctx->pos += len;
    return 0;
}

static void decode(const uint8_t *s, unsigned n, uint8_t *line)
{
    unsigned x = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (s[i] >= 128)
            line[x++] = s[i];
        else {
            assert(x && s[i] && s[i] <= MXM_MAXRUN);
            memset(line + x, line[x - 1], s[i]);
            x += s[i];
        }
    }
    assert(x == MXM_HALFPX);
}

static void check(size_t n, unsigned um, unsigned phase, unsigned stages, int save)
{
    unsigned w = um * SG_LCD_W / (1000.0 * SG_LCD_MM_W) + 0.5;
    unsigned h = um * SG_LCD_H / (1000.0 * SG_LCD_MM_H) + 0.5;
    if (stages == 3 && w < 3) w = 3;
    if (stages == 3 && h < 3) h = 3;
    assert(mxm_parse(src, n, si) == 0);
    printf("%u stages %u um %ux%u phase=%u input=%zu", stages, um, w, h, phase, n);
    struct aw_plan plan;
    clock_t pf0 = clock();
    assert(aw_preflight(NULL, 0, src, n, w, h, phase, stages, &axis, 0, &plan));
    double pf_ms = (clock() - pf0) * 1000.0 / CLOCKS_PER_SEC;
    printf(" preflight=%.1fms transfer=%zu", pf_ms, plan.transfer);
    for (unsigned p = 0; p < stages; ++p) {
        if (plan.payload[p] > CAP) {
            struct cmp_ctx sc = { NULL, 0, 0, 0, 0 };
            clock_t st0 = clock();
            size_t sz = aw_split_stream(NULL, 0, src, n, w, h, phase, stages, p,
                                        &axis, chunk4k, sizeof chunk4k, 0, flush_cmp, &sc);
            double sms = (clock() - st0) * 1000.0 / CLOCKS_PER_SEC;
            assert(sz == plan.payload[p] && sc.pos == sz);
            printf(" pass%u=%zu(stream)/%.1fms", p, sz, sms);
            continue;
        }
        clock_t start = clock();
        size_t z = aw_mask(src, n, w, h, phase, stages, p, &axis, out, CAP);
        double ms = (clock() - start) * 1000.0 / CLOCKS_PER_SEC;
        assert(z && z == plan.payload[p]);
        assert(mxm_parse(out, z, so) == 0 && so[MXM_HALFROWS] == z);

        /* Verify streaming output matches aw_mask byte-for-byte at 4096 B and 2048 B chunks. */
        struct cmp_ctx c4 = { out, z, 0, 0, 0 };
        size_t s4 = aw_split_stream(NULL, 0, src, n, w, h, phase, stages, p,
                                    &axis, chunk4k, sizeof chunk4k, 0, flush_cmp, &c4);
        assert(s4 == z && c4.pos == z);
        struct cmp_ctx c2 = { out, z, 0, 0, 0 };
        size_t s2 = aw_split_stream(NULL, 0, src, n, w, h, phase, stages, p,
                                    &axis, chunk2k, sizeof chunk2k, 0, flush_cmp, &c2);
        assert(s2 == z && c2.pos == z);

        uint8_t a[MXM_HALFPX], b[MXM_HALFPX];
        uint8_t xgap[SG_LCD_W];
        uint64_t lit_cnt = 0;
        for (unsigned j = 0; j < SG_LCD_W; ++j) {
            unsigned x = (SG_STREAM_MIRX ? SG_LCD_W - 1 - j : j) + phase * (w / 2);
            xgap[j] = stages == 2 ? (x / w) % 2 : x % w >= w - (w + 1) / 3;
        }
        for (unsigned r = 0; r < MXM_HALFROWS; ++r) {
            decode(src + si[r], si[r + 1] - si[r], a);
            decode(out + so[r], so[r + 1] - so[r], b);
            unsigned y = SG_STREAM_MIRY ? SG_LCD_H - 1 - r / 2 : r / 2;
            y += phase * (h / 2);
            unsigned ygap = stages == 2 ? (y / h) % 2 : y % h >= h - (h + 1) / 3;
            for (unsigned j = 0; j < MXM_HALFPX; ++j) {
                unsigned gx = xgap[j + (r % 2) * MXM_HALFPX];
                unsigned owner = stages == 2 ? gx ^ ygap : gx + ygap;
                assert(b[j] == (owner == p ? a[j] : 0x80));
                if (b[j] != 0x80)
                    lit_cnt++;
            }
        }
        assert(lit_cnt == plan.lit[p]);
        if (save) {
            char path[32];
            snprintf(path, sizeof path, "aw3%u.bin", p);
            FILE *f = fopen(path, "wbx");
            uint8_t hdr[48] = {0x1d, 1, 0xfd, 0x12};
            for (unsigned j = 0; j < 4; ++j)
                hdr[4 + j] = (z + 48) >> (8 * j);
            hdr[8] = SG_LCD_W & 255;
            hdr[9] = SG_LCD_W >> 8;
            hdr[10] = SG_LCD_H & 255;
            hdr[11] = SG_LCD_H >> 8;
            assert(f && fwrite(hdr, 1, 48, f) == 48 && fwrite(out, 1, z, f) == z);
            assert(!fclose(f));
        }
        printf(" pass%u=%zu/%.1fms", p, z, ms);
    }
    puts(" OK");
}

/* The first 37 pixels of each half-row have no support. The next ones
 * have a different AA value, which must not change the current gray. */
static void check_support(size_t n)
{
    size_t pn = 0;
    for (unsigned r = 0; r < MXM_HALFROWS; ++r) {
        pn += mxm_emit_run(prev_ws + pn, 0x80, 37);
        pn += mxm_emit_run(prev_ws + pn, 0x98, MXM_HALFPX - 37);
    }
    struct aw_plan plan;
    assert(!aw_preflight(prev_ws, pn - 1, src, n, 53, 42, 0, 3, &axis, 0, &plan));
    assert(aw_preflight(prev_ws, pn, src, n, 53, 42, 0, 3, &axis, 0, &plan));
    assert(!aw_split(prev_ws, pn - 1, src, n, 53, 42, 0, 3, 0, &axis, out, CAP));
    for (unsigned p = 0; p < 3; ++p) {
        if (plan.payload[p] > CAP) {
            struct cmp_ctx sc = { NULL, 0, 0, 0, 0 };
            size_t sz = aw_split_stream(prev_ws, pn, src, n, 53, 42, 0, 3, p,
                                        &axis, chunk4k, sizeof chunk4k, 0, flush_cmp, &sc);
            assert(sz == plan.payload[p] && sc.pos == sz);
            continue;
        }
        size_t z = aw_split(prev_ws, pn, src, n, 53, 42, 0, 3, p, &axis, out, CAP);
        assert(z && z == plan.payload[p] && !mxm_parse(out, z, so));
        struct cmp_ctx c4 = { out, z, 0, 0, 0 };
        size_t s4 = aw_split_stream(prev_ws, pn, src, n, 53, 42, 0, 3, p,
                                    &axis, chunk4k, sizeof chunk4k, 0, flush_cmp, &c4);
        assert(s4 == z && c4.pos == z);
        uint64_t lit_cnt = 0;
        for (unsigned r = 0; r < MXM_HALFROWS; ++r) {
            uint8_t b[MXM_HALFPX];
            decode(out + so[r], so[r + 1] - so[r], b);
            unsigned y = SG_STREAM_MIRY ? SG_LCD_H - 1 - r / 2 : r / 2;
            for (unsigned j = 0; j < MXM_HALFPX; ++j) {
                unsigned x = j + (r % 2) * MXM_HALFPX;
                if (SG_STREAM_MIRX) x = SG_LCD_W - 1 - x;
                unsigned owner = j < 37 ? 2 : (x % 53 >= 35) + (y % 42 >= 28);
                assert(b[j] == (owner == p ? src[r * MXM_BLACKLEN] : 0x80));
                if (b[j] != 0x80)
                    lit_cnt++;
            }
        }
        assert(lit_cnt == plan.lit[p]);
    }
    /* Mid-stream abort test */
    struct cmp_ctx failc = { NULL, 0, 0, 2, 0 };
    assert(aw_split_stream(prev_ws, pn, src, n, 53, 42, 0, 3, 2,
                           &axis, chunk4k, sizeof chunk4k, 0, flush_cmp, &failc) == 0);
    assert(failc.calls == 2);
    /* max_bytes cap abort test */
    struct cmp_ctx capc = { NULL, 0, 0, 0, 0 };
    assert(aw_split_stream(prev_ws, pn, src, n, 53, 42, 0, 3, 2,
                           &axis, chunk4k, sizeof chunk4k, plan.payload[2] - 1, flush_cmp, &capc) == 0);
    puts("previous-layer support, AA, streaming & abort OK");
}

static void check_empty_and_overhang(size_t coupon_n)
{
    size_t pn = 0;
    for (unsigned r = 0; r < MXM_HALFROWS; ++r)
        pn += mxm_black(prev_ws + pn);
    struct aw_plan plan;
    /* All-black frame: every pass has lit == 0 */
    assert(aw_preflight(NULL, 0, prev_ws, pn, 53, 42, 0, 3, &axis, CAP, &plan));
    assert(plan.lit[0] == 0 && plan.lit[1] == 0 && plan.lit[2] == 0);
    /* Overhang-only coupon (prev all black): only final pass has lit > 0 */
    assert(aw_preflight(prev_ws, pn, src, coupon_n, 53, 42, 0, 3, &axis, CAP, &plan));
    assert(plan.lit[0] == 0 && plan.lit[1] == 0 && plan.lit[2] > 0);
    puts("empty & overhang-only OK");
}

static void bench_streaming_large(size_t solid_n)
{
    unsigned w = 300.0 * SG_LCD_W / (1000.0 * SG_LCD_MM_W) + 0.5;
    unsigned h = 300.0 * SG_LCD_H / (1000.0 * SG_LCD_MM_H) + 0.5;
    if (w < 3) w = 3;
    if (h < 3) h = 3;
    struct aw_plan plan;
    clock_t t0 = clock();
    assert(aw_preflight(NULL, 0, src, solid_n, w, h, 0, 3, &axis, 0, &plan));
    double pf_ms = (clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    assert(plan.payload[1] > 0);
    if (SG_LCD_W >= 11520u)
        assert(plan.payload[1] > CAP);
    struct cmp_ctx c = { NULL, 0, 0, 0, 0 };
    clock_t s0 = clock();
    size_t sz = aw_split_stream(NULL, 0, src, solid_n, w, h, 0, 3, 1,
                                &axis, chunk4k, sizeof chunk4k, 0, flush_cmp, &c);
    double s_ms = (clock() - s0) * 1000.0 / CLOCKS_PER_SEC;
    assert(sz == plan.payload[1] && c.pos == sz);
    printf("stream >5MiB 300um %ux%u: preflight=%.1fms pass1=%zuB/%.1fms chunks=%d transfer=%zu OK\n",
           w, h, pf_ms, sz, s_ms, c.calls, plan.transfer);
}

static void bench_with_history(const char *label, size_t n)
{
    assert(n <= sizeof prev_ws);
    memcpy(prev_ws, src, n);
    unsigned w = SG_LCD_W / SG_LCD_MM_W + 0.5;
    unsigned h = SG_LCD_H / SG_LCD_MM_H + 0.5;
    if (w < 3) w = 3;
    if (h < 3) h = 3;
    struct aw_plan plan;
    clock_t t0 = clock();
    assert(aw_preflight(prev_ws, n, src, n, w, h, 1, 3, &axis, 0, &plan));
    double pf_ms = (clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    double stream_ms = 0.0;
    for (unsigned p = 0; p < 3; ++p) {
        struct cmp_ctx c = { NULL, 0, 0, 0, 0 };
        clock_t s0 = clock();
        size_t sz = aw_split_stream(prev_ws, n, src, n, w, h, 1, 3, p,
                                    &axis, chunk4k, sizeof chunk4k, 0, flush_cmp, &c);
        stream_ms += (clock() - s0) * 1000.0 / CLOCKS_PER_SEC;
        assert(sz == plan.payload[p] && c.pos == sz);
    }
    printf("history 1mm %s: preflight=%.1fms stream3=%.1fms total=%.1fms transfer=%zu OK\n",
           label, pf_ms, stream_ms, pf_ms + stream_ms, plan.transfer);
}

static int still_waiting(void *ctx)
{
    int *remaining = ctx;
    return (*remaining)-- > 0;
}

static void test_rehearsal(size_t n)
{
    struct aw_plan plan;
    int ticks;
    for (ticks = 0; ticks < 5; ++ticks) {
        int left = ticks;
        assert(aw_rehearse(src, n, &axis, out, CAP, &plan, still_waiting, &left) == AW_INTERRUPTED);
        assert(!plan.transfer && !plan.payload[0] && !plan.payload[1] && !plan.payload[2]);
    }
    ticks = 5;
    assert(aw_rehearse(src, n - 1, &axis, out, CAP, &plan, still_waiting, &ticks) == AW_INVALID);
    assert(!plan.transfer);
    ticks = 5;
    clock_t start = clock();
    assert(aw_rehearse(src, n, &axis, out, CAP, &plan, still_waiting, &ticks) == AW_COMPLETE);
    assert(plan.transfer && ticks == 0);
    printf("rehearsal OK %.1f ms CPU incl. preflight, %zu bytes\n",
           (clock() - start) * 1000.0 / CLOCKS_PER_SEC, plan.transfer);
}

int main(int argc, char **argv)
{
    size_t n = 0;
    for (unsigned r = 0; r < MXM_HALFROWS; ++r)
        n += mxm_emit_run(src + n, 0xfc, MXM_HALFPX);
    assert(!aw_mask(src, n - 1, 50, 40, 0, 2, 0, &axis, out, CAP));
    assert(!aw_mask(src, n, 50, 40, 0, 2, 0, &axis, out, 1));
    assert(!aw_mask(src, n, 0, 40, 0, 2, 0, &axis, out, CAP));
    assert(!aw_mask(src, n, 3, 3, 0, 2, 0, &axis, out, CAP));
    assert(!aw_split_stream(NULL, 0, src, n, 50, 40, 0, 2, 0, &axis, chunk4k, 64, 0, flush_cmp, NULL));
    struct aw_plan plan;
    unsigned w1 = SG_LCD_W / SG_LCD_MM_W + 0.5;
    unsigned h1 = SG_LCD_H / SG_LCD_MM_H + 0.5;
    assert(aw_preflight(NULL, 0, src, n, w1, h1, 0, 3, &axis, 0, &plan));
    size_t peak = plan.payload[1];
    assert(peak > plan.payload[0] && peak > plan.payload[2]);
    assert(aw_preflight(NULL, 0, src, n, w1, h1, 0, 3, &axis, peak, &plan));
    assert(!aw_preflight(NULL, 0, src, n, w1, h1, 0, 3, &axis, peak - 1, &plan));
    assert(!plan.transfer && !plan.payload[0] && !plan.payload[1] && !plan.payload[2]);
    assert(!aw_preflight(NULL, 0, src, n, w1, h1, 0, 4, &axis, CAP, &plan));
    puts("preflight OK");
    puts("solid");
    if (peak <= CAP)
        test_rehearsal(n);
    else
        printf("rehearsal skipped (1mm solid peak=%zu > %u)\n", peak, CAP);
    bench_streaming_large(n);
    bench_with_history("solid", n);
    if (argc == 2 && !strcmp(argv[1], "--export-solid")) {
        check(n, 1000, 0, 3, 1);
        return 0;
    }
    for (unsigned um = 500; um <= 1500; um += 500)
        check(n, um, 0, 2, 0);
    assert(!aw_mask(src, n, 16, 13, 0, 3, 1, &axis, out, CAP));
    assert(!aw_mask(src, n, w1, h1, 0, 3, 3, &axis, out, CAP));
    check(n, 1000, 0, 3, 0);
    /* 60 x 40 mm coupon. Include a gray pixel on both sides of the split. */
    n = 0;
    unsigned dx = 30000.0 * SG_LCD_W / (1000 * SG_LCD_MM_W) + 0.5;
    unsigned dy = 20000.0 * SG_LCD_H / (1000 * SG_LCD_MM_H) + 0.5;
    for (unsigned r = 0; r < MXM_HALFROWS; ++r) {
        if (r / 2 < SG_LCD_H / 2 - dy || r / 2 >= SG_LCD_H / 2 + dy) {
            n += mxm_black(src + n);
            continue;
        }
        if (!(r & 1)) n += mxm_emit_run(src + n, 0x80, MXM_HALFPX - dx);
        if (r & 1) src[n++] = 0xac;
        n += mxm_emit_run(src + n, 0xfc, dx - 1);
        if (!(r & 1)) src[n++] = 0xac;
        if (r & 1) n += mxm_emit_run(src + n, 0x80, MXM_HALFPX - dx);
    }
    puts("coupon");
    check_empty_and_overhang(n);
    test_rehearsal(n);
    bench_with_history("coupon", n);
    check(n, 300, 0, 3, argc == 2 && !strcmp(argv[1], "--export"));
    if (argc == 2 && !strcmp(argv[1], "--export")) return 0;
    n = 0;
    for (unsigned r = 0; r < MXM_HALFROWS; ++r)
        n += mxm_black(src + n);
    for (unsigned r = 0; r < MXM_HALFROWS; ++r)
        src[r * MXM_BLACKLEN] = 0x80 + r % 125;
    puts("grayscale");
    check(n, 1000, 1, 2, 0);
    check(n, 1000, 1, 3, 0);
    check_support(n);
    for (int k = 1; k < argc; ++k) {
        FILE *f = fopen(argv[k], "rb");
        uint8_t hdr[48];
        assert(f && fread(hdr, 1, 48, f) == 48);
        assert(hdr[8] + 256u * hdr[9] == SG_LCD_W && hdr[10] + 256u * hdr[11] == SG_LCD_H);
        n = fread(src, 1, CAP, f);
        assert(n && feof(f) && !ferror(f));
        fclose(f);
        if (!src[0]) src[0] = 0x80; /* stock file initial black marker */
        puts(argv[k]);
        check(n, 1000, 0, 3, 0);
    }
    return 0;
}
