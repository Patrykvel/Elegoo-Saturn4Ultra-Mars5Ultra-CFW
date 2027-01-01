/*
 * sgaw.c - Active Anti-Warp (Per-Partes / Checkerboard) normal-layer partial exposure engine.
 * Included by sgefc.c right before sgawprobe.c (AA variant only).
 *
 * Streams masked RLE chunks directly over SPI (zero full-frame output buffer limit),
 * reuses efc_thread / efc_lock / efc_buf[2] / efc_out (for XY transform) / aw_axis_ws,
 * defaults OFF, preserves full unmodified layer geometry in sglayer.c, and enforces
 * fail-safe UV-off + pause on any transfer or PWM mismatch error.
 *
 * Settings file: <csvdir>/ANTIWARP
 * Commands: "aw on", "aw off", "aw set STAGES PITCH_UM PHASE DWELL_MS PREV FROM [EXPO_PCT]"
 * Kill switch: /customer/mod/sgaw_disable (or /customer/mod/sgefc_disable)
 * live.json key: "aw":{...}
 */
#include "sgawprobe.h"

#define AW_FILE            "ANTIWARP"
#define AW_MAX_PASS_BYTES  (16u << 20)
#define AW_MAX_TOTAL_BYTES (32u << 20)

static struct aw_axis aw_axis_ws;
static volatile int aw_avail;

/* Persisted settings (under efc_lock) */
static int aw_loaded;
static int aw_on;                      /* default OFF */
static int aw_stages = 3;              /* 2 = checkerboard, 3 = cores / bridges / fill */
static int aw_pitch_um = 1000;         /* 300..3000 um */
static int aw_phase = 1;               /* 0 = fixed, 1 = alternate half-cell by (layer & 1) */
static int aw_dwell_ms = 1000;         /* 0..5000 ms minimum dark interval incl. SPI swap */
static int aw_prev = 1;                /* 0|1 defer unsupported overhang pixels to last pass */
static int aw_from;                    /* 0 = auto after bot+trans, 1..1000 = 1-based start */
static int aw_expo_pct = 100;          /* 50..100% per-pass exposure scale (UV bleed offset) */

/* Previous complete transformed layer for overhang support (4 MiB, lazy) */
static uint8_t *aw_prev_buf;
static int aw_prev_layer = -1;
static int aw_prev_xy_x = 10000, aw_prev_xy_y = 10000, aw_prev_xy_aa = 1;
static size_t aw_prev_len;

/* Prepared layer handed from W_STATE==2 pre-swap to E_FLAG==1 multi-pass run */
static int aw_pre_layer = -1;
static int aw_pre_idx = -1;
static int aw_pre_npass;
static int aw_pre_stages;
static int aw_pre_dwell_ms;
static int aw_pre_expo_pct = 100;
static int aw_pre_use_prev;
static int aw_pre_ms;
static int aw_pre_tx0_ms;
static int aw_pre_xy_x = 10000, aw_pre_xy_y = 10000, aw_pre_xy_aa = 1;
static unsigned aw_pre_cw, aw_pre_ch, aw_pre_phase, aw_pre_passes[3];
static const uint8_t *aw_pre_src;
static size_t aw_pre_len, aw_pre_bytes;

/* Live status (under efc_lock) */
static int aw_st;                      /* 0=idle, 1=preparing, 2=exposing */
static int aw_cur_layer, aw_cur_pass, aw_last_ms, aw_last_tx_ms;
static unsigned aw_last_bytes, aw_cnt_ok, aw_cnt_skip, aw_cnt_fail;
static float aw_last_t[3];
static char aw_err[96];

static int aw_start_layer(int bot, int trans)
{
    int base = bot + trans;
    if (aw_from > 0 && aw_from - 1 > base)
        return aw_from - 1;
    return base;
}

static size_t aw_pass_transfer(size_t z)
{
#if SG_SPI_RAW_STREAM
    return ((z + 4095u) / 4096u) * 4096u;
#else
    return z + (z + 2047u) / 2048u + 8u * 2048u;
#endif
}

static void aw_save(void)              /* efc_lock held */
{
    char path[200], b[128];
    int n;
    if (!sg_csvdir[0])
        return;
    snprintf(path, sizeof path, "%s/" AW_FILE, sg_csvdir);
    n = snprintf(b, sizeof b, "%d %d %d %d %d %d %d %d\n",
                 aw_on, aw_stages, aw_pitch_um, aw_phase, aw_dwell_ms, aw_prev, aw_from, aw_expo_pct);
    if (n > 0)
        write_small(path, b, (size_t)n);
}

static void aw_load(void)              /* efc_lock held */
{
    char path[200], b[128];
    double v[9];
    int n;
    if (!sg_csvdir[0])
        return;
    snprintf(path, sizeof path, "%s/" AW_FILE, sg_csvdir);
    if (read_small(path, b, sizeof b) <= 0)
        return;
    n = parse_nums(b, v, 9);
    if (n < 7)
        return;
    aw_on = v[0] >= 0.5 ? 1 : 0;
    aw_stages = (int)v[1];
    if (aw_stages != 2 && aw_stages != 3) aw_stages = 3;
    aw_pitch_um = (int)v[2];
    if (aw_pitch_um < 300) aw_pitch_um = 300;
    if (aw_pitch_um > 3000) aw_pitch_um = 3000;
    aw_phase = v[3] >= 0.5 ? 1 : 0;
    aw_dwell_ms = (int)v[4];
    if (aw_dwell_ms < 0) aw_dwell_ms = 0;
    if (aw_dwell_ms > 5000) aw_dwell_ms = 5000;
    aw_prev = v[5] >= 0.5 ? 1 : 0;
    aw_from = (int)v[6];
    if (aw_from < 0) aw_from = 0;
    if (aw_from > 1000) aw_from = 1000;
    aw_expo_pct = n >= 8 ? (int)v[7] : 100;
    if (aw_expo_pct < 50) aw_expo_pct = 50;
    if (aw_expo_pct > 100) aw_expo_pct = 100;
}

static void aw_clear_prev(void)
{
    pthread_mutex_lock(&efc_lock);
    aw_prev_layer = -1;
    aw_prev_len = 0;
    aw_prev_xy_x = 10000;
    aw_prev_xy_y = 10000;
    aw_prev_xy_aa = 1;
    pthread_mutex_unlock(&efc_lock);
}

static void aw_save_prev(int layer, const uint8_t *src, size_t len, int xy_x, int xy_y, int xy_aa)
{
    pthread_mutex_lock(&efc_lock);
    if (aw_prev_buf && src && len > 0 && len <= EFC_BUF) {
        memcpy(aw_prev_buf, src, len);
        aw_prev_layer = layer;
        aw_prev_len = len;
        aw_prev_xy_x = xy_x;
        aw_prev_xy_y = xy_y;
        aw_prev_xy_aa = xy_aa;
    } else {
        aw_prev_layer = -1;
        aw_prev_len = 0;
    }
    pthread_mutex_unlock(&efc_lock);
}

static void aw_save_prev_if_needed(int layer, int bot, int trans,
                                   const uint8_t *src, size_t len,
                                   int xy_x, int xy_y, int xy_aa)
{
    if (aw_avail && aw_on && aw_prev && layer + 1 >= aw_start_layer(bot, trans))
        aw_save_prev(layer, src, len, xy_x, xy_y, xy_aa);
}

static void aw_clear_pre_locked(void)  /* efc_lock held */
{
    if (aw_pre_idx >= 0 && efc_busy == aw_pre_idx)
        efc_busy = -1;
    aw_pre_layer = -1;
    aw_pre_idx = -1;
    aw_pre_npass = 0;
    aw_pre_stages = 0;
    aw_pre_dwell_ms = 0;
    aw_pre_use_prev = 0;
    aw_pre_ms = 0;
    aw_pre_tx0_ms = 0;
    aw_pre_xy_x = 10000;
    aw_pre_xy_y = 10000;
    aw_pre_xy_aa = 1;
    aw_pre_cw = 0;
    aw_pre_ch = 0;
    aw_pre_phase = 0;
    aw_pre_passes[0] = aw_pre_passes[1] = aw_pre_passes[2] = 0;
    aw_pre_src = NULL;
    aw_pre_len = 0;
    aw_pre_bytes = 0;
}

static void aw_clear_pre(void)
{
    pthread_mutex_lock(&efc_lock);
    aw_clear_pre_locked();
    pthread_mutex_unlock(&efc_lock);
}

static void aw_seterr(const char *m)
{
    pthread_mutex_lock(&efc_lock);
    snprintf(aw_err, sizeof aw_err, "%s", m);
    pthread_mutex_unlock(&efc_lock);
}

struct aw_spi_ctx {
    uint8_t *pk;
};

static int aw_spi_flush(const uint8_t *data, size_t n, void *ctx)
{
    struct aw_spi_ctx *st = ctx;
#if SG_SPI_RAW_STREAM
    (void)data;
    if (n < 4096u)
        memset(st->pk + n, 0, 4096u - n);
    return dsp_frame(st->pk, 4096u);
#else
    (void)data;
    return dsp_frame(st->pk, n + 1u);
#endif
}

/* Stream one masked pass straight onto the display board under dsp_lock (1 retry on SPI error). */
static int aw_swap_pass(const uint8_t *prev, size_t pn,
                        const uint8_t *src, size_t src_len,
                        unsigned cw, unsigned ch, unsigned phase,
                        unsigned stages, unsigned pass, size_t expected_len)
{
    int err = 0;
    if (SG_READONLY)
        return -1;
#if SG_SPI_RAW_STREAM
    static uint8_t pk[4096];
    struct aw_spi_ctx st = { pk };
    dsp_lock(1);
    for (int attempt = 0; attempt < 2; attempt++) {
        err = dsp_reset_frames();
        if (!err) {
            size_t olen = aw_split_stream(prev, pn, src, src_len, cw, ch, phase,
                                          stages, pass, &aw_axis_ws, pk, 4096u,
                                          AW_MAX_PASS_BYTES, aw_spi_flush, &st);
            if (!olen || (expected_len && olen != expected_len))
                err = -1;
        }
        if (!err)
            err |= dsp_cmd2(0x08);
        if (!err)
            break;
    }
    dsp_lock(0);
#else
    static uint8_t pk[2049], z[2048];
    struct aw_spi_ctx st = { pk };
    dsp_lock(1);
    for (int attempt = 0; attempt < 2; attempt++) {
        err = dsp_reset_frames();
        pk[0] = 0x3c;
        if (!err) {
            size_t olen = aw_split_stream(prev, pn, src, src_len, cw, ch, phase,
                                          stages, pass, &aw_axis_ws, pk + 1, 2048u,
                                          AW_MAX_PASS_BYTES, aw_spi_flush, &st);
            if (!olen || (expected_len && olen != expected_len))
                err = -1;
        }
        memset(z, 0, sizeof z);
        z[0] = 0x4c;
        for (int i = 0; i < 8 && !err; i++)
            err |= dsp_frame(z, sizeof z);
        if (!err)
            err |= dsp_cmd4(0x29);
        if (!err)
            break;
    }
    dsp_lock(0);
#endif
    return err;
}

static void aw_calc_cells(int pitch_um, unsigned stages, unsigned *cw_out, unsigned *ch_out)
{
    unsigned cw = (unsigned)((double)pitch_um * (double)SG_LCD_W / (1000.0 * (double)SG_LCD_MM_W) + 0.5);
    unsigned ch = (unsigned)((double)pitch_um * (double)SG_LCD_H / (1000.0 * (double)SG_LCD_MM_H) + 0.5);
    unsigned min_c = stages == 3 ? 3u : 1u;
    if (cw < min_c) cw = min_c;
    if (ch < min_c) ch = min_c;
    if (cw > SG_LCD_W) cw = SG_LCD_W;
    if (ch > SG_LCD_H) ch = SG_LCD_H;
    *cw_out = cw;
    *ch_out = ch;
}

/* Pre-swap Pass 0 during Wait Before Print (W_STATE == 2, E_FLAG == 0).
 * Returns 1 when layer needs no further AW work (skip / fallback / failed),
 * or 0 when waiting for more data or waiting for E_FLAG == 1 (aw_pre_layer == layer). */
static int aw_prepare_layer(uintptr_t P, int layer, int xy_on, int xy_x, int xy_y, int xy_aa)
{
    int stages, pitch_um, phase_on, dwell_ms, use_prev_cfg;
    int idx, use_prev = 0, clipped = 0, npass = 0, hold_uv = 0;
    uint32_t len;
    unsigned seq, cw, ch, phase, passes[3] = {0, 0, 0};
    float orig = HF(P + E_EXPO), sw, raised = 0.0f;
    const uint8_t *src;
    size_t src_len, prev_len = 0, total_tx = 0;
    const uint8_t *prev_ptr = NULL;
    uint64_t t0, t1, tx0, tx1;
    struct aw_plan plan;

    if (HW(E_MODE) != 0xffffffffu || !mx_uvcode_ok() || !(orig >= 200.0f && orig < 3.6e6f))
        return 0;

    pthread_mutex_lock(&efc_lock);
    if (efc_inburst && now_us() - efc_last_us >= 100000u)
        efc_finish_burst();
    idx = efc_ready;
    len = efc_ready_len;
    seq = efc_ready_seq;
    if (!efc_cap || efc_inburst || efc_busy >= 0 || idx < 0 || seq == efc_used_seq || !efc_buf[idx] || !efc_off) {
        pthread_mutex_unlock(&efc_lock);
        return 0;
    }
    stages = aw_stages;
    pitch_um = aw_pitch_um;
    phase_on = aw_phase;
    dwell_ms = aw_dwell_ms;
    use_prev_cfg = aw_prev;
    aw_clear_pre_locked();
    efc_busy = idx;
    efc_used_seq = seq;
    aw_st = 1;
    aw_cur_layer = layer + 1;
    aw_cur_pass = 0;
    pthread_mutex_unlock(&efc_lock);

    efc_swapping = 1;
    sw = HF(P + W_WAIT);
    if (!sgcpl_is_active() && sw >= 0.0f && sw < 3.6e6f) {
        raised = sw + 15000.0f;
        HF(P + W_WAIT) = raised;
        __sync_synchronize();
    }

    t0 = mx_raw_us();
    if (len > 0 && efc_buf[idx][0] == 0x00u)
        efc_buf[idx][0] = 0x80u;
    if (mxm_parse(efc_buf[idx], len, efc_off) != 0) {
        pthread_mutex_lock(&efc_lock);
        if (efc_busy == idx) efc_busy = -1;
        aw_st = 0;
        aw_cnt_skip++;
        snprintf(aw_err, sizeof aw_err, "L%d: invalid RLE stream", layer + 1);
        pthread_mutex_unlock(&efc_lock);
        if (raised > 0.0f && HF(P + W_WAIT) == raised) {
            HF(P + W_WAIT) = sw;
            __sync_synchronize();
        }
        efc_swapping = 0;
        return 1;
    }

    src = efc_buf[idx];
    src_len = len;
    if (xy_on && efc_out && xy_ws) {
        uint64_t xt0 = mx_raw_us();
        size_t xylen = xy_transform(efc_buf[idx], len, efc_off, xy_x, xy_y, xy_aa,
                                    xy_ws, efc_out, EFC_OUT_BUF, &clipped);
        uint64_t xt1 = mx_raw_us();
        if (xylen > 0 && mxm_parse(efc_out, xylen, efc_off) == 0) {
            src = efc_out;
            src_len = xylen;
            pthread_mutex_lock(&efc_lock);
            xy_cnt_ok++;
            if (clipped) xy_cnt_clip++;
            xy_cur_layer = layer + 1;
            xy_last_ms = (int)((xt1 - xt0) / 1000u);
            pthread_mutex_unlock(&efc_lock);
        } else {
            pthread_mutex_lock(&efc_lock);
            xy_sk_fail++;
            snprintf(xy_err, sizeof xy_err, "L%d: XY+AW overflow (unscaled)", layer + 1);
            pthread_mutex_unlock(&efc_lock);
            xy_x = 10000;
            xy_y = 10000;
        }
    } else {
        xy_x = 10000;
        xy_y = 10000;
    }

    aw_calc_cells(pitch_um, (unsigned)stages, &cw, &ch);
    phase = phase_on ? ((unsigned)layer & 1u) : 0u;

    pthread_mutex_lock(&efc_lock);
    if (use_prev_cfg && aw_prev_buf && aw_prev_len > 0 && aw_prev_layer == layer - 1 &&
        aw_prev_xy_x == xy_x && aw_prev_xy_y == xy_y && aw_prev_xy_aa == xy_aa) {
        prev_ptr = aw_prev_buf;
        prev_len = aw_prev_len;
        use_prev = 1;
    }
    pthread_mutex_unlock(&efc_lock);

    int ok_pf = aw_preflight(prev_ptr, prev_len, src, src_len, cw, ch, phase, (unsigned)stages,
                             &aw_axis_ws, 0, &plan);
    if (ok_pf) {
        for (int p = 0; p < stages; p++) {
            if (plan.lit[p] == 0)
                continue;
            if (plan.payload[p] > AW_MAX_PASS_BYTES) {
                ok_pf = 0;
                break;
            }
            size_t pt = aw_pass_transfer(plan.payload[p]);
            if (pt > AW_MAX_TOTAL_BYTES - total_tx) {
                ok_pf = 0;
                break;
            }
            total_tx += pt;
            passes[npass++] = (unsigned)p;
        }
    }
    t1 = mx_raw_us();

    if (!ok_pf || npass <= 1) {
        /* Single pass / empty / oversized: keep full/XY frame without partial exposure */
        aw_save_prev(layer, src, src_len, xy_x, xy_y, xy_aa);
        if (src == efc_out && HB(P + E_FLAG) == 0) {
            if (mx_swap(src, src_len) != 0) {
                int restored = (HB(P + E_FLAG) == 0 && mx_swap(efc_buf[idx], len) == 0);
                pthread_mutex_lock(&efc_lock);
                xy_sk_fail++;
                snprintf(xy_err, sizeof xy_err, "L%d: XY swap failed (%s)", layer + 1,
                         restored ? "restored original" : "restore failed, UV blocked");
                pthread_mutex_unlock(&efc_lock);
                if (!restored) {
                    char amsg[96], araw[104];
                    hold_uv = 1;
                    HF(P + E_EXPO) = 0.0f;
                    if (sw >= 0.0f && sw < 3.6e6f)
                        HF(P + W_WAIT) = sw + 30000.0f;
                    __sync_synchronize();
                    snprintf(amsg, sizeof amsg, "XY LCD frame swap failed on layer %d — UV blocked, pause requested", layer + 1);
                    snprintf(araw, sizeof araw, "aw_xy_swap_fail L%d (len=%u)", layer + 1, (unsigned)src_len);
                    alert_add(6, "efc", amsg, araw);
                    sg_sdcp_action("pause", layer + 1, "xy_swap_fail");
                }
            }
        }
        pthread_mutex_lock(&efc_lock);
        if (efc_busy == idx) efc_busy = -1;
        aw_st = 0;
        aw_cnt_skip++;
        aw_last_ms = (int)((t1 - t0) / 1000u);
        aw_last_bytes = (unsigned)total_tx;
        if (!ok_pf)
            snprintf(aw_err, sizeof aw_err, "L%d: preflight/cap exceeded (full layer)", layer + 1);
        else
            aw_err[0] = 0;
        pthread_mutex_unlock(&efc_lock);
        if (!hold_uv && raised > 0.0f && HF(P + W_WAIT) == raised) {
            HF(P + W_WAIT) = sw;
            __sync_synchronize();
        }
        efc_swapping = 0;
        return 1;
    }

    if (HB(P + E_FLAG) != 0) {
        /* UV already started before Pass 0 swap: leave unmodified full image on LCD */
        aw_save_prev(layer, src, src_len, xy_x, xy_y, xy_aa);
        pthread_mutex_lock(&efc_lock);
        if (efc_busy == idx) efc_busy = -1;
        aw_st = 0;
        aw_cnt_skip++;
        snprintf(aw_err, sizeof aw_err, "L%d: wait expired before pass 1 (full layer)", layer + 1);
        pthread_mutex_unlock(&efc_lock);
        if (raised > 0.0f && HF(P + W_WAIT) == raised) {
            HF(P + W_WAIT) = sw;
            __sync_synchronize();
        }
        efc_swapping = 0;
        return 1;
    }

    tx0 = mx_raw_us();
    int rc = aw_swap_pass(prev_ptr, prev_len, src, src_len, cw, ch, phase,
                          (unsigned)stages, passes[0], plan.payload[passes[0]]);
    tx1 = mx_raw_us();

    if (rc != 0) {
        int e0 = (HB(P + E_FLAG) == 0);
        int restored = (e0 && mx_swap(src, src_len) == 0);
        if (e0 && !restored && src != efc_buf[idx])
            restored = (HB(P + E_FLAG) == 0 && mx_swap(efc_buf[idx], len) == 0);
        aw_save_prev(layer, src, src_len, xy_x, xy_y, xy_aa);
        pthread_mutex_lock(&efc_lock);
        if (efc_busy == idx) efc_busy = -1;
        aw_st = 0;
        aw_cnt_fail++;
        snprintf(aw_err, sizeof aw_err, "L%d: pass 1 swap failed (%s)", layer + 1,
                 restored ? "restored original" : "restore failed, UV blocked");
        pthread_mutex_unlock(&efc_lock);
        if (e0 && !restored) {
            char amsg[96], araw[104];
            hold_uv = 1;
            HF(P + E_EXPO) = 0.0f;
            if (sw >= 0.0f && sw < 3.6e6f)
                HF(P + W_WAIT) = sw + 30000.0f;
            __sync_synchronize();
            snprintf(amsg, sizeof amsg, "Anti-Warp pass 1 swap failed on layer %d — UV blocked, pause requested", layer + 1);
            snprintf(araw, sizeof araw, "aw_p1_swap_fail L%d", layer + 1);
            alert_add(6, "aw", amsg, araw);
            sg_sdcp_action("pause", layer + 1, "aw_swap_fail");
        }
        if (!hold_uv && raised > 0.0f && HF(P + W_WAIT) == raised) {
            HF(P + W_WAIT) = sw;
            __sync_synchronize();
        }
        efc_swapping = 0;
        return 1;
    }

    /* Success: pin efc_busy until aw_run_passes() completes all remaining passes */
    pthread_mutex_lock(&efc_lock);
    aw_pre_layer = layer;
    aw_pre_idx = idx;
    aw_pre_npass = npass;
    aw_pre_stages = stages;
    aw_pre_dwell_ms = dwell_ms;
    aw_pre_expo_pct = aw_expo_pct;
    aw_pre_use_prev = use_prev;
    aw_pre_ms = (int)((t1 - t0) / 1000u);
    aw_pre_tx0_ms = (int)((tx1 - tx0) / 1000u);
    aw_pre_xy_x = xy_x;
    aw_pre_xy_y = xy_y;
    aw_pre_xy_aa = xy_aa;
    aw_pre_cw = cw;
    aw_pre_ch = ch;
    aw_pre_phase = phase;
    aw_pre_passes[0] = passes[0];
    aw_pre_passes[1] = passes[1];
    aw_pre_passes[2] = passes[2];
    aw_pre_src = src;
    aw_pre_len = src_len;
    aw_pre_bytes = total_tx;
    aw_st = 0;
    aw_err[0] = 0;
    pthread_mutex_unlock(&efc_lock);

    if (raised > 0.0f && HF(P + W_WAIT) == raised) {
        HF(P + W_WAIT) = sw;
        __sync_synchronize();
    }
    efc_swapping = 0;
    return 0;
}

/* Execute passes 0..npass-1 when E_FLAG == 1 and Pass 0 was pre-swapped. */
static void aw_run_passes(uintptr_t P, int layer)
{
    float orig = HF(P + E_EXPO), got[3] = {0.0f, 0.0f, 0.0f};
    uint64_t t0_ms, t0_us, t_on = 0, t_dark = 0, tx_sum_us = 0;
    uint8_t pwm;
    int duty1, npass, stages, dwell_ms, expo_pct, use_prev, xy_x, xy_y, xy_aa, pre_ms;
    unsigned cw, ch, phase, passes[3];
    const uint8_t *src, *prev_ptr = NULL;
    size_t src_len, prev_len = 0, total_tx;

    pthread_mutex_lock(&efc_lock);
    npass = aw_pre_npass;
    stages = aw_pre_stages;
    dwell_ms = aw_pre_dwell_ms;
    expo_pct = aw_pre_expo_pct;
    if (expo_pct < 50 || expo_pct > 100) expo_pct = 100;
    use_prev = aw_pre_use_prev;
    pre_ms = aw_pre_ms;
    tx_sum_us = (uint64_t)aw_pre_tx0_ms * 1000u;
    xy_x = aw_pre_xy_x;
    xy_y = aw_pre_xy_y;
    xy_aa = aw_pre_xy_aa;
    cw = aw_pre_cw;
    ch = aw_pre_ch;
    phase = aw_pre_phase;
    passes[0] = aw_pre_passes[0];
    passes[1] = aw_pre_passes[1];
    passes[2] = aw_pre_passes[2];
    src = aw_pre_src;
    src_len = aw_pre_len;
    total_tx = aw_pre_bytes;
    if (use_prev && aw_prev_buf && aw_prev_len > 0 && aw_prev_layer == layer - 1) {
        prev_ptr = aw_prev_buf;
        prev_len = aw_prev_len;
    }
    aw_st = 2;
    aw_cur_layer = layer + 1;
    aw_cur_pass = 1;
    pthread_mutex_unlock(&efc_lock);

    if (HW(E_MODE) != 0xffffffffu || !mx_uvcode_ok() || !(orig >= 200.0f && orig < 3.6e6f) ||
        !src || !src_len || npass < 2 || npass > 3) {
        char amsg[96], araw[104];
        mx_uv_off();
        if (HB(P + E_FLAG) == 1)
            HF(P + E_EXPO) = 0.0f;
        __sync_synchronize();
        aw_clear_pre();
        pthread_mutex_lock(&efc_lock);
        aw_st = 0;
        aw_cnt_fail++;
        snprintf(aw_err, sizeof aw_err, "L%d: start guard failed (UV off, paused)", layer + 1);
        pthread_mutex_unlock(&efc_lock);
        snprintf(amsg, sizeof amsg, "Anti-Warp start guard failed on layer %d — UV off, pause requested", layer + 1);
        snprintf(araw, sizeof araw, "aw_start_fail L%d", layer + 1);
        alert_add(6, "aw", amsg, araw);
        sg_sdcp_action("pause", layer + 1, "aw_start_fail");
        return;
    }

    double pass_ms = (double)orig * ((double)expo_pct / 100.0);
    if (pass_ms < 100.0) pass_ms = 100.0;

    t0_ms = mx_fresh_start(P);
    uint64_t max_age_ms = pass_ms > 300.0 ? (uint64_t)(pass_ms - 150.0) : 150u;
    uint64_t now_ms = mono_raw_ms();
    if (!t0_ms || (now_ms >= t0_ms && now_ms - t0_ms > max_age_ms)) {
        char amsg[96], araw[104];
        ((void (*)(int, int))(uintptr_t)MX_UVON)(1, 0);
        mx_uv_off();
        if (HB(P + E_FLAG) == 1)
            HF(P + E_EXPO) = 0.0f;
        __sync_synchronize();
        aw_clear_pre();
        pthread_mutex_lock(&efc_lock);
        aw_st = 0;
        aw_cnt_fail++;
        snprintf(aw_err, sizeof aw_err, "L%d: exposure start stale (UV off, paused)", layer + 1);
        pthread_mutex_unlock(&efc_lock);
        snprintf(amsg, sizeof amsg, "Anti-Warp exposure start stale on layer %d — UV off, pause requested", layer + 1);
        snprintf(araw, sizeof araw, "aw_start_stale L%d", layer + 1);
        alert_add(6, "aw", amsg, araw);
        sg_sdcp_action("pause", layer + 1, "aw_start_fail");
        return;
    }

    {
        float pf = HF(P + SG_PO_UV);
        pwm = (uint8_t)(pf > 0 ? (pf >= 4294967040.0f ? 0xffu : (uint32_t)pf & 0xffu) : 0u);
    }
    HF(P + E_EXPO) = (float)((double)npass * pass_ms +
                             (double)(npass - 1) * (15000.0 + (double)dwell_ms) + 2000.0);
    __sync_synchronize();

    t0_us = t0_ms * 1000u;
    duty1 = dsp_uv_duty_now();

    for (int k = 0; k < npass; k++) {
        if (k == 0) {
            t_on = t0_us;
        } else {
            pthread_mutex_lock(&efc_lock);
            aw_cur_pass = k + 1;
            pthread_mutex_unlock(&efc_lock);

            uint64_t tx0 = mx_raw_us();
            int rc = aw_swap_pass(prev_ptr, prev_len, src, src_len, cw, ch, phase,
                                  (unsigned)stages, passes[k], 0);
            uint64_t tx1 = mx_raw_us();
            tx_sum_us += (tx1 - tx0);
            if (rc != 0) {
                char amsg[96], araw[104];
                mx_uv_off();
                if (HB(P + E_FLAG) == 1)
                    HF(P + E_EXPO) = 0.0f;
                __sync_synchronize();
                aw_clear_pre();
                pthread_mutex_lock(&efc_lock);
                aw_st = 0;
                aw_cnt_fail++;
                snprintf(aw_err, sizeof aw_err, "L%d: pass %d swap failed (UV off, paused)", layer + 1, k + 1);
                pthread_mutex_unlock(&efc_lock);
                snprintf(amsg, sizeof amsg, "Anti-Warp pass %d swap failed on layer %d — UV off, pause requested", k + 1, layer + 1);
                snprintf(araw, sizeof araw, "aw_swap_fail L%d p%d", layer + 1, k + 1);
                alert_add(6, "aw", amsg, araw);
                sg_sdcp_action("pause", layer + 1, "aw_swap_fail");
                return;
            }
            if (HB(P + E_FLAG) != 1) {
                mx_uv_off();
                aw_clear_pre();
                pthread_mutex_lock(&efc_lock);
                aw_st = 0;
                aw_cnt_fail++;
                snprintf(aw_err, sizeof aw_err, "L%d: stopped during pass %d swap", layer + 1, k + 1);
                pthread_mutex_unlock(&efc_lock);
                return;
            }
            if (dwell_ms > 0) {
                uint64_t dark_dead = t_dark + (uint64_t)dwell_ms * 1000u;
                if (mx_raw_us() < dark_dead)
                    efc_sleep_until(dark_dead, P);
            }
            if (HB(P + E_FLAG) != 1) {
                mx_uv_off();
                aw_clear_pre();
                pthread_mutex_lock(&efc_lock);
                aw_st = 0;
                aw_cnt_fail++;
                snprintf(aw_err, sizeof aw_err, "L%d: stopped during dwell before pass %d", layer + 1, k + 1);
                pthread_mutex_unlock(&efc_lock);
                return;
            }
            if (dry_on) {
                dsp_uvpwm(0);
            } else {
                ((void (*)(int, int))(uintptr_t)MX_UVON)(2, (int)pwm);
                if (duty1 > 0 && dsp_uv_duty_now() != duty1) {
                    char amsg[96], araw[104];
                    ((void (*)(int, int))(uintptr_t)MX_UVON)(1, 0);
                    mx_uv_off();
                    if (HB(P + E_FLAG) == 1)
                        HF(P + E_EXPO) = 0.0f;
                    __sync_synchronize();
                    aw_clear_pre();
                    pthread_mutex_lock(&efc_lock);
                    aw_st = 0;
                    aw_cnt_fail++;
                    snprintf(aw_err, sizeof aw_err, "L%d: UV PWM mismatch on pass %d (UV off)", layer + 1, k + 1);
                    pthread_mutex_unlock(&efc_lock);
                    snprintf(amsg, sizeof amsg, "Anti-Warp UV PWM mismatch on layer %d pass %d — UV off, pause requested", layer + 1, k + 1);
                    snprintf(araw, sizeof araw, "aw_pwm_mismatch L%d p%d", layer + 1, k + 1);
                    alert_add(6, "aw", amsg, araw);
                    sg_sdcp_action("pause", layer + 1, "aw_pwm_mismatch");
                    return;
                }
            }
            t_on = mx_raw_us();
            if (k == npass - 1) {
                HF(P + E_EXPO) = (float)((double)(t_on + (uint64_t)(pass_ms * 1000.0) - t0_us) / 1000.0 + MX_MARGIN_MS);
                __sync_synchronize();
            }
        }

        uint64_t dead = t_on + (uint64_t)(pass_ms * 1000.0);
        efc_sleep_until(dead, P);
        if (HB(P + E_FLAG) != 1) {
            mx_uv_off();
            aw_clear_pre();
            pthread_mutex_lock(&efc_lock);
            aw_st = 0;
            aw_cnt_fail++;
            snprintf(aw_err, sizeof aw_err, "L%d: stopped during pass %d", layer + 1, k + 1);
            pthread_mutex_unlock(&efc_lock);
            return;
        }
        ((void (*)(int, int))(uintptr_t)MX_UVON)(1, 0);
        t_dark = mx_raw_us();
        got[k] = (float)((double)(t_dark - t_on) / 1e6);
    }

    aw_save_prev(layer, src, src_len, xy_x, xy_y, xy_aa);
    if (HB(P + E_FLAG) == 1)
        HF(P + E_EXPO) = 0.0f;
    __sync_synchronize();
    aw_clear_pre();

    pthread_mutex_lock(&efc_lock);
    aw_st = 0;
    aw_cnt_ok++;
    aw_last_ms = pre_ms;
    aw_last_tx_ms = (int)(tx_sum_us / 1000u);
    aw_last_bytes = (unsigned)total_tx;
    aw_last_t[0] = got[0];
    aw_last_t[1] = got[1];
    aw_last_t[2] = got[2];
    aw_err[0] = 0;
    pthread_mutex_unlock(&efc_lock);
}

static int sgefc_need_prearm(int layer, int bot, int trans)
{
    int need = 0;
    if (!aw_avail || SG_READONLY || sgmx_active())
        return 0;
    pthread_mutex_lock(&efc_lock);
    if (aw_on && !efc_cal_on && layer >= aw_start_layer(bot, trans))
        need = 1;
    pthread_mutex_unlock(&efc_lock);
    return need;
}

static void sgaw_cmd(const char *c, char *res, size_t len)
{
    double v[8];
    int n;
    if (!aw_avail) {
        snprintf(res, len, "error: Anti-Warp unavailable");
        return;
    }
    if (strncmp(c, "on", 2) == 0 && (c[2] == 0 || c[2] == '\n' || c[2] == '\r' || c[2] == ' ')) {
        if (sgmx_active()) {
            snprintf(res, len, "error: disable Multi Exposure first");
            return;
        }
        pthread_mutex_lock(&efc_lock);
        if (efc_cal_on) {
            pthread_mutex_unlock(&efc_lock);
            snprintf(res, len, "error: disable EFC calibration first");
            return;
        }
        aw_on = 1;
        aw_loaded = 1;
        aw_err[0] = 0;
        aw_save();
        pthread_mutex_unlock(&efc_lock);
        snprintf(res, len, "ok aw on");
    } else if (strncmp(c, "off", 3) == 0 && (c[3] == 0 || c[3] == '\n' || c[3] == '\r' || c[3] == ' ')) {
        pthread_mutex_lock(&efc_lock);
        aw_on = 0;
        aw_loaded = 1;
        aw_err[0] = 0;
        aw_save();
        pthread_mutex_unlock(&efc_lock);
        snprintf(res, len, "ok aw off");
    } else if (strncmp(c, "set ", 4) == 0) {
        n = parse_nums(c + 4, v, 7);
        if (n != 6 && n != 7) {
            snprintf(res, len, "error: aw set needs 6 or 7 args");
            return;
        }
        int stages = (int)v[0], pitch = (int)v[1], phase = (int)v[2];
        int dwell = (int)v[3], prev = (int)v[4], from = (int)v[5];
        int pct = n == 7 ? (int)v[6] : 100;
        if ((stages != 2 && stages != 3) || pitch < 300 || pitch > 3000 ||
            (phase != 0 && phase != 1) || dwell < 0 || dwell > 5000 ||
            (prev != 0 && prev != 1) || from < 0 || from > 1000 ||
            pct < 50 || pct > 100) {
            snprintf(res, len, "error: aw range");
            return;
        }
        pthread_mutex_lock(&efc_lock);
        aw_stages = stages;
        aw_pitch_um = pitch;
        aw_phase = phase;
        aw_dwell_ms = dwell;
        aw_prev = prev;
        aw_from = from;
        aw_expo_pct = pct;
        aw_loaded = 1;
        aw_err[0] = 0;
        aw_save();
        pthread_mutex_unlock(&efc_lock);
        snprintf(res, len, "ok aw set");
    } else {
        snprintf(res, len, "error: aw cmd");
    }
}
