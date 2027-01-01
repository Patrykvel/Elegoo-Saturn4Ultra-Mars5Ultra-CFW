/*
 * sgefc.c - Elephant Foot Compensation (2-Stage Core+Edge, 1-Stage Erosion, 1-Stage Edge Dimming,
 * plus 6-Zone Calibration), #included by sgtap.c after sgmx.c (AA variant only).
 *
 * Modes (applied to layers 1..N where N = bottom + transition by default, or custom 1..30):
 *   0 = 2-Stage (Core + Edge, inside-out): during Wait Before Print, pre-swaps the eroded inner
 *       core (inset mm) onto the LCD. Stage 1 exposes the inner core first for (orig - t_edge) so
 *       the part anchors from the inside out without trapping flowing resin behind a cured rim;
 *       then UV off -> restore full unmodified image -> UV on for Stage 2 (t_edge = normal layer
 *       time * edge_pct %). Falls back to Edge->Core if Wait Before Print was 0 s. Linear dose
 *       control, preserves full bed adhesion & thin supports, auto-scales across transition layers.
 *   1 = Erosion (1-Stage): replaces the layer image during Wait Before Print with a shrunk contour
 *       (tapered across transition layers). Zero mid-exposure swap.
 *   2 = Edge Dimming (1-Stage): replaces the layer image during Wait Before Print with edge pixels
 *       dimmed to dim_pct % (Lychee-style pixel compensation). Zero mid-exposure swap.
 *
 * Settings file: <csvdir>/EFC
 * Commands: "efc on", "efc off",
 *           "efc set MODE INSET_UM EDGE_PCT DIM_PCT TAPER LAYERS",
 *           "efc cal 0", "efc cal 1 C0 C1 C2 C3 C4 C5"
 * Kill switch: /customer/mod/sgefc_disable.
 * live.json key: "efc":{...} (null when disabled / AA=0).
 */
#include "sgefcalg.h"
#include "sgxyalg.h"

#define EFC_BUF       (4u << 20)
#define EFC_OUT_BUF   (5u << 20)       /* extra headroom for Edge Dimming / XY RLE transitions */
#define EFC_FILE      "EFC"

static pthread_mutex_t efc_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int efc_avail;         /* 1 = code verified, not disabled */
static volatile int xy_avail;          /* 1 = XY shrinkage enabled (not /customer/mod/sgxy_disable) */
static volatile int efc_cap;           /* 1 = capture armed & buffers allocated */
static volatile pid_t efc_tid;         /* engine thread tid (own SPI writes skipped) */
static volatile int efc_swapping;      /* 1 = busy transforming/swapping during Wait Before Print */

/* Persisted settings (under efc_lock) */
static int efc_loaded;                 /* 1 = loaded from EFC_FILE (or overridden by cmd) */
static int efc_on;                     /* 0|1 */
static int efc_mode;                   /* 0=2-stage, 1=erosion, 2=edge dim */
static int efc_inset_um = 150;         /* 0..1000 um (0.15 mm) */
static int efc_edge_pct = 100;         /* 50..150 % of normal layer time (2-stage) */
static int efc_dim_pct = 40;           /* 10..90 % brightness (edge dim) */
static int efc_taper;                  /* 0=auto (follow exposure), 1=linear, 2=flat */
static int efc_layers;                 /* 0=auto (bot+trans), 1..30=custom */
static int efc_cal_on;                 /* 0|1 (6-zone calibration; auto-clears on job end) */
static int efc_auto_on;                /* 1 = efc_on was auto-enabled for a CFWEFC .goo reprint */
static const int efc_cz_def[6] = { 0, 100, 200, 300, 400, 500 };
static int efc_cz[6] = { 0, 100, 200, 300, 400, 500 };

/* Capture & work buffers (allocated lazily by sgefc_tick when armed, freed after layers 1..N) */
static uint8_t *efc_buf[2];
static uint8_t *efc_out;
static uint32_t *efc_off;
static struct efc_ws *efc_ws;
static struct xy_ws *xy_ws;
static int efc_inburst, efc_idx, efc_over;
static uint32_t efc_rl;
static uint64_t efc_last_us;
static int efc_ready = -1, efc_busy = -1;
static uint32_t efc_ready_len;
static unsigned efc_ready_seq, efc_used_seq;
static int aw_enabled;
static int aw_observed = -1, aw_captured = -1; /* efc_lock, advisory layer tags */
static void aw_clear_prev(void);
static void aw_save_prev_if_needed(int layer, int bot, int trans,
                                   const uint8_t *src, size_t len,
                                   int xy_x, int xy_y, int xy_aa);
static int efc_pre_layer = -1, efc_pre_idx = -1, efc_pre_ms;
static uint32_t efc_pre_len;
static int efc_fb_layer = -1, efc_fb_ms; /* fallback eroded frame if UV started mid-prepare (e.g. L0) */
static size_t efc_fb_len;

/* Live status (under efc_lock) */
static int efc_st;                     /* 0=idle, 1=working/swapping, 2=exposing 2-stage */
static int efc_cur_layer;              /* 1-based layer last handled */
static int efc_cur_nlay;               /* total EFC layers for this job */
static int efc_last_ms;                /* transform duration (ms) */
static float efc_last_t1, efc_last_t2; /* 2-stage measured Stage 1 (core) / Stage 2 (edge) seconds */
static char efc_err[96];
static unsigned efc_cnt_pre, efc_cnt_ok; /* per-job counters: pre-swaps OK, 2-stage/1-stage runs OK */
static unsigned efc_sk_mode, efc_sk_uv, efc_sk_calc, efc_sk_stale, efc_sk_img, efc_sk_fail;

/* Live XY shrinkage compensation status (under efc_lock) */
static int xy_cur_layer, xy_last_ms;
static unsigned xy_cnt_ok, xy_cnt_clip, xy_sk_fail;
static char xy_err[96];

static void efc_clear_pre(void)
{
    pthread_mutex_lock(&efc_lock);
    if (efc_pre_idx >= 0 && efc_busy == efc_pre_idx)
        efc_busy = -1;
    efc_pre_idx = -1;
    efc_pre_len = 0;
    efc_pre_layer = -1;
    efc_pre_ms = 0;
    efc_fb_layer = -1;
    efc_fb_len = 0;
    efc_fb_ms = 0;
    pthread_mutex_unlock(&efc_lock);
}

static void efc_seterr(const char *m)
{
    pthread_mutex_lock(&efc_lock);
    snprintf(efc_err, sizeof efc_err, "%s", m);
    pthread_mutex_unlock(&efc_lock);
}

static void efc_save(void)             /* efc_lock held */
{
    char path[200], b[160];
    int n;
    if (!sg_csvdir[0])
        return;
    snprintf(path, sizeof path, "%s/" EFC_FILE, sg_csvdir);
    n = snprintf(b, sizeof b, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
                 efc_on, efc_mode, efc_inset_um, efc_edge_pct, efc_dim_pct, efc_taper, efc_layers,
                 efc_cal_on, efc_cz_def[0], efc_cz_def[1], efc_cz_def[2], efc_cz_def[3], efc_cz_def[4], efc_cz_def[5]);
    if (n > 0)
        write_small(path, b, (size_t)n);
}

static void efc_load(void)
{
    char path[200], b[160];
    double v[14];
    int n;
    if (!sg_csvdir[0])
        return;
    snprintf(path, sizeof path, "%s/" EFC_FILE, sg_csvdir);
    if (read_small(path, b, sizeof b) <= 0)
        return;
    n = parse_nums(b, v, 14);
    if (n < 7)
        return;
    efc_on = v[0] >= 0.5 ? 1 : 0;
    efc_mode = (int)v[1];
    if (efc_mode < 0 || efc_mode > 2) efc_mode = 0;
    efc_inset_um = (int)v[2];
    if (efc_inset_um < 0) efc_inset_um = 0;
    if (efc_inset_um > 1000) efc_inset_um = 1000;
    efc_edge_pct = (int)v[3];
    if (efc_edge_pct < 50) efc_edge_pct = 50;
    if (efc_edge_pct > 150) efc_edge_pct = 150;
    efc_dim_pct = (int)v[4];
    if (efc_dim_pct < 10) efc_dim_pct = 10;
    if (efc_dim_pct > 90) efc_dim_pct = 90;
    efc_taper = (int)v[5];
    if (efc_taper < 0 || efc_taper > 2) efc_taper = 0;
    efc_layers = (int)v[6];
    if (efc_layers < 0) efc_layers = 0;
    if (efc_layers > 30) efc_layers = 30;
    if (n >= 8)
        efc_cal_on = v[7] >= 0.5 ? 1 : 0;
    /* efc_cz[] is never persisted: always start from efc_cz_def[] (0.00..0.50 mm) */
    memcpy(efc_cz, efc_cz_def, sizeof efc_cz);
}

/* ---- SPI capture (called from write() wrapper when efc_cap == 1) ---- */
static void efc_finish_burst(void)     /* efc_lock held */
{
    efc_inburst = 0;
    aw_captured = -1;
    if (!efc_over && efc_rl >= 200000u) {
        efc_ready = efc_idx;
        efc_ready_len = efc_rl;
        efc_ready_seq++;
        aw_captured = aw_observed;
    }
}

static void sgefc_capture(const void *buf, size_t n)
{
    const uint8_t *b = buf;
    if (!efc_cap || n == 0 || (pid_t)syscall(SYS_gettid) == efc_tid)
        return;
    pthread_mutex_lock(&efc_lock);
#if SG_SPI_RAW_STREAM
    if (efc_cap && n >= SPI_BURST_MIN) {
        const uint8_t *pay = b;
        size_t plen = n;
#else
    if (efc_cap && b[0] == SPI_IMG_CMD && ((n >= SPI_BURST_MIN) || (efc_inburst && n > 1))) {
        const uint8_t *pay = b + 1;
        size_t plen = n - 1;
#endif
        if (!efc_inburst) {
            int nxt = (efc_ready == 0 || efc_busy == 0) ? 1 : 0;
            if (nxt == efc_busy)
                nxt = 1 - nxt;
            efc_idx = nxt;
            efc_rl = 0;
            efc_over = 0;
            efc_inburst = 1;
        }
        if (efc_buf[efc_idx] && !efc_over) {
            if (efc_rl + plen <= EFC_BUF) {
                memcpy(efc_buf[efc_idx] + efc_rl, pay, plen);
                efc_rl += (uint32_t)plen;
            } else {
                efc_over = 1;
            }
        }
        efc_last_us = now_us();
#if SG_SPI_RAW_STREAM
    } else if (efc_inburst && n == 2 && b[0] == 0xfe && (b[1] == 0x08 || b[1] == 0x00 || b[1] == 0xfd)) {
        /* 12K/M5U: only finalize on display show/reset frames (ignore interleaved 3..7 B channel-1 motor/PWM polls) */
        efc_finish_burst();
    }
#else
    } else if (efc_inburst && (b[0] == 0x4cu || b[0] == 0x29u || b[0] == 0x28u || b[0] == 0x2au || b[0] == 0x2cu)) {
        /* 16K: only finalize on display flush/show/reset frames (ignore interleaved 0xfe fan/PWM/stepper frames) */
        efc_finish_burst();
    }
#endif
    pthread_mutex_unlock(&efc_lock);
}

/* Compute target layer count for this job (0-based layers 0 .. nlay-1 are compensated). */
static int efc_target_layers(uintptr_t P)
{
    int bot = 0, trans = 0;
    sgexpo_eff_layers(P, &bot, &trans);
    if (efc_layers > 0)
        return efc_layers;
    return bot + trans;
}

/* Compute taper factor in (0, 1] for 1-stage Erosion / Edge Dimming. */
static double efc_taper_scale(int layer, int bot, int trans, int nlay,
                              double orig_ms, double t_bot_ms, double t_norm_ms, int taper)
{
    if (taper == 2)
        return 1.0;
    if (efc_layers == 0) {
        if (layer < bot)
            return 1.0;
        if (taper == 0 && t_bot_ms > t_norm_ms + 50.0 && orig_ms > t_norm_ms) {
            double sc = (orig_ms - t_norm_ms) / (t_bot_ms - t_norm_ms);
            if (sc > 1.0) sc = 1.0;
            if (sc < 0.1) sc = 0.1;
            return sc;
        }
        if (trans > 0)
            return (double)(bot + trans - layer) / (double)(trans + 1);
        return 1.0;
    }
    /* Custom N layers: flat on bottom layers, linear taper over the rest (or full linear if bot == 0) */
    if (layer < bot)
        return 1.0;
    int rem_span = nlay - bot;
    if (rem_span <= 0)
        return 1.0;
    return (double)(nlay - layer) / (double)(rem_span + 1);
}

/* Prepare latest captured burst into efc_out via optional xy_transform then efc_transform.
 * Returns output length, or 0 on fail. When keep_buf != 0 and transform succeeds, efc_busy stays
 * pinned to the full-image buffer slot (raw or XY-scaled, returned in *out_idx / *out_len) so
 * 2-stage Stage 2 can restore the full image without re-parsing. */
static size_t efc_prepare_frame(int mode, double inset_mm, int cal_on, const int cz_um[6],
                                double scale, int dim_pct, int *out_ms,
                                int keep_buf, int *out_idx, uint32_t *out_len,
                                int xy_x, int xy_y, int xy_aa, int layer)
{
    int idx, src_idx;
    uint32_t len, src_len;
    unsigned seq;
    uint64_t t0, t1;
    double z_mm[6];

    pthread_mutex_lock(&efc_lock);
    if (efc_inburst && now_us() - efc_last_us >= 100000u)
        efc_finish_burst();
    idx = efc_ready;
    len = efc_ready_len;
    seq = efc_ready_seq;
    if (idx < 0 || seq == efc_used_seq || !efc_buf[idx] || !efc_out || !efc_off || !efc_ws) {
        pthread_mutex_unlock(&efc_lock);
        return 0;
    }
    efc_busy = idx;
    pthread_mutex_unlock(&efc_lock);

    t0 = mx_raw_us();
    /* 16K streams may emit 0x00 (start state, gray 0) as byte 0 instead of 0x80 (see sglayer.c). */
    if (len > 0 && efc_buf[idx][0] == 0x00u)
        efc_buf[idx][0] = 0x80u;
    if (mxm_parse(efc_buf[idx], len, efc_off) != 0) {
        char em[96];
        snprintf(em, sizeof em, "invalid layer RLE stream (n=%u b0=%02x)",
                 (unsigned)len, len > 0 ? (unsigned)efc_buf[idx][0] : 0u);
        pthread_mutex_lock(&efc_lock);
        efc_busy = -1;
        efc_used_seq = seq;
        pthread_mutex_unlock(&efc_lock);
        efc_seterr(em);
        return 0;
    }

    src_idx = idx;
    src_len = len;
    if ((xy_x != 10000 || xy_y != 10000) && xy_ws && efc_buf[1 - idx]) {
        int clipped = 0;
        uint64_t xt0 = mx_raw_us();
        size_t xylen = xy_transform(efc_buf[idx], len, efc_off, xy_x, xy_y, xy_aa,
                                    xy_ws, efc_buf[1 - idx], EFC_BUF, &clipped);
        uint64_t xt1 = mx_raw_us();
        if (xylen > 0 && mxm_parse(efc_buf[1 - idx], xylen, efc_off) == 0) {
            src_idx = 1 - idx;
            src_len = (uint32_t)xylen;
            pthread_mutex_lock(&efc_lock);
            efc_busy = src_idx;
            xy_cnt_ok++;
            if (clipped) xy_cnt_clip++;
            xy_cur_layer = layer + 1;
            xy_last_ms = (int)((xt1 - xt0) / 1000u);
            pthread_mutex_unlock(&efc_lock);
        } else {
            pthread_mutex_lock(&efc_lock);
            xy_sk_fail++;
            snprintf(xy_err, sizeof xy_err, "L%d: XY+EFC overflow (unscaled)", layer + 1);
            pthread_mutex_unlock(&efc_lock);
            /* Re-parse original raw buffer for EFC fallback */
            mxm_parse(efc_buf[idx], len, efc_off);
        }
    }

    if (cal_on)
        efc_calibration_insets(cz_um, scale, z_mm);
    size_t olen = efc_transform(efc_buf[src_idx], src_len, efc_off,
                                cal_on ? 0.0 : (inset_mm * scale),
                                cal_on ? z_mm : NULL,
                                mode == 2 ? dim_pct : 0,
                                efc_ws, efc_out, EFC_OUT_BUF);
    t1 = mx_raw_us();

    pthread_mutex_lock(&efc_lock);
    if (!keep_buf || olen == 0)
        efc_busy = -1;
    efc_used_seq = seq;
    pthread_mutex_unlock(&efc_lock);

    if (out_ms)
        *out_ms = (int)((t1 - t0) / 1000u);
    if (olen == 0) {
        efc_seterr("transformed RLE overflow (kept original)");
        return 0;
    }
    if (keep_buf) {
        if (out_idx) *out_idx = src_idx;
        if (out_len) *out_len = src_len;
    }
    return olen;
}

/* Prepare latest captured burst into efc_out via xy_transform only (no EFC on this layer).
 * If keep_buf != 0 and olen > 0, efc_busy stays pinned to the original burst until caller unpins it. */
static size_t xy_prepare_frame(int xy_x, int xy_y, int xy_aa, int layer, int *out_ms, int *out_clipped,
                               int keep_buf, int *out_idx, uint32_t *out_len)
{
    int idx;
    uint32_t len;
    unsigned seq;
    uint64_t t0, t1;
    int clipped = 0;

    pthread_mutex_lock(&efc_lock);
    if (efc_inburst && now_us() - efc_last_us >= 100000u)
        efc_finish_burst();
    idx = efc_ready;
    len = efc_ready_len;
    seq = efc_ready_seq;
    if (idx < 0 || seq == efc_used_seq || !efc_buf[idx] || !efc_out || !efc_off || !xy_ws) {
        pthread_mutex_unlock(&efc_lock);
        return 0;
    }
    efc_busy = idx;
    pthread_mutex_unlock(&efc_lock);

    t0 = mx_raw_us();
    if (len > 0 && efc_buf[idx][0] == 0x00u)
        efc_buf[idx][0] = 0x80u;
    if (mxm_parse(efc_buf[idx], len, efc_off) != 0) {
        pthread_mutex_lock(&efc_lock);
        efc_busy = -1;
        efc_used_seq = seq;
        xy_sk_fail++;
        snprintf(xy_err, sizeof xy_err, "L%d: invalid layer RLE stream", layer + 1);
        pthread_mutex_unlock(&efc_lock);
        return 0;
    }

    size_t olen = xy_transform(efc_buf[idx], len, efc_off, xy_x, xy_y, xy_aa,
                               xy_ws, efc_out, EFC_OUT_BUF, &clipped);
    t1 = mx_raw_us();

    pthread_mutex_lock(&efc_lock);
    if (!keep_buf || olen == 0)
        efc_busy = -1;
    efc_used_seq = seq;
    if (olen == 0) {
        xy_sk_fail++;
        snprintf(xy_err, sizeof xy_err, "L%d: XY RLE overflow (kept original)", layer + 1);
    }
    pthread_mutex_unlock(&efc_lock);

    if (out_ms) *out_ms = (int)((t1 - t0) / 1000u);
    if (out_clipped) *out_clipped = clipped;
    if (keep_buf && olen > 0) {
        if (out_idx) *out_idx = idx;
        if (out_len) *out_len = len;
    }
    return olen;
}

static int efc_calc_2stage_ms(float orig, int edge_pct, double *out_core_ms, double *out_edge_ms)
{
    double t_norm = sgexpo_normal_ms();
    double t_edge_ms;
    if (!(orig >= 500.0f && orig < 3.6e6f))
        return 0;
    if (t_norm <= 0.0)
        t_norm = (double)orig * 0.25;
    t_edge_ms = t_norm * ((double)edge_pct / 100.0);
    if (t_edge_ms < 250.0)
        t_edge_ms = 250.0;
    if (t_edge_ms >= (double)orig - 200.0)
        return 0;
    if (out_edge_ms) *out_edge_ms = t_edge_ms;
    if (out_core_ms) *out_core_ms = (double)orig - t_edge_ms;
    return 1;
}

static void efc_sleep_until(uint64_t dead_us, uintptr_t P)
{
    for (;;) {
        uint64_t now = mx_raw_us();
        struct timespec ts = { 0, 0 };
        uint64_t rem;
        if (now >= dead_us || HB(P + E_FLAG) != 1)
            return;
        rem = dead_us - now;
        if (rem > 5000u)
            rem = 5000u;
        ts.tv_nsec = (long)(rem * 1000u);
        nanosleep(&ts, NULL);
    }
}

static void efc_run_2stage(uintptr_t P, int layer, int nlay, double inset_mm,
                           int edge_pct, int cal_on, const int cz_um[6],
                           int xy_x, int xy_y, int xy_aa)
{
    float orig = HF(P + E_EXPO);
    double t_edge_ms, t_core_ms, t_s1_ms, t_s2_ms;
    uint64_t t0_ms, t_on, dead1, t_on2, dead2;
    uint8_t pwm;
    int duty1, ms = 0;
    const uint8_t *s2_buf = NULL;
    size_t s2_len = 0;
    int core_first = (efc_pre_layer == layer && efc_pre_idx >= 0 && efc_buf[efc_pre_idx] && efc_pre_len > 0);
    int fb_ready = (!core_first && efc_fb_layer == layer && efc_fb_len > 0 && efc_out);

    if (HW(E_MODE) != 0xffffffffu) {
        pthread_mutex_lock(&efc_lock);
        efc_sk_mode++;
        snprintf(efc_err, sizeof efc_err, "L%d skip: emode=0x%x", layer + 1, HW(E_MODE));
        pthread_mutex_unlock(&efc_lock);
        efc_clear_pre();
        return;
    }
    if (!mx_uvcode_ok()) {
        pthread_mutex_lock(&efc_lock);
        efc_sk_uv++;
        snprintf(efc_err, sizeof efc_err, "L%d skip: uvcode", layer + 1);
        pthread_mutex_unlock(&efc_lock);
        efc_clear_pre();
        return;
    }
    if (!efc_calc_2stage_ms(orig, edge_pct, &t_core_ms, &t_edge_ms)) {
        pthread_mutex_lock(&efc_lock);
        efc_sk_calc++;
        snprintf(efc_err, sizeof efc_err, "L%d skip: calc orig=%.0f norm=%.0f ep=%d",
                 layer + 1, (double)orig, sgexpo_normal_ms(), edge_pct);
        pthread_mutex_unlock(&efc_lock);
        efc_clear_pre();
        return;
    }

    t0_ms = mx_fresh_start(P);
    double s1_ms = core_first ? t_core_ms : t_edge_ms;
    uint64_t max_age_ms = s1_ms > 600.0 ? (uint64_t)(s1_ms - 200.0) : 400u;
    uint64_t now_ms = mono_raw_ms();
    uint64_t age_ms = (t0_ms && now_ms >= t0_ms) ? (now_ms - t0_ms) : 0u;
    if (!t0_ms || age_ms > max_age_ms) {
        pthread_mutex_lock(&efc_lock);
        efc_sk_stale++;
        if (!t0_ms)
            snprintf(efc_err, sizeof efc_err, "L%d skip: start time not fresh", layer + 1);
        else
            snprintf(efc_err, sizeof efc_err, "L%d skip: stale age=%ums>%ums (pre=%d)",
                     layer + 1, (unsigned)age_ms, (unsigned)max_age_ms, core_first);
        pthread_mutex_unlock(&efc_lock);
        efc_clear_pre();
        return;
    }

    {
        float pf = HF(P + SG_PO_UV);
        pwm = (uint8_t)(pf > 0 ? (pf >= 4294967040.0f ? 0xffu : (uint32_t)pf & 0xffu) : 0u);
    }

    /* Extend app exposure deadline while we manage the 2 stages */
    float preset = (float)((double)orig + MX_SWAP_ALLOW_MS + 1000.0);
    HF(P + E_EXPO) = preset;
    __sync_synchronize();

    pthread_mutex_lock(&efc_lock);
    efc_st = 2;
    efc_cur_layer = layer + 1;
    efc_cur_nlay = nlay;
    pthread_mutex_unlock(&efc_lock);

    t_on = t0_ms * 1000u;
    duty1 = dsp_uv_duty_now();

    if (core_first) {
        /* Inside-out (normal path): Stage 1 is already exposing the pre-swapped eroded core;
         * Stage 2 will restore the unmodified full image from efc_buf[efc_pre_idx]. */
        t_s1_ms = t_core_ms;
        t_s2_ms = t_edge_ms;
        s2_buf = efc_buf[efc_pre_idx];
        s2_len = efc_pre_len;
        ms = efc_pre_ms;
    } else {
        /* Fallback (Wait Before Print was 0 s or UV started during pre-prepare, e.g. L0):
         * Stage 1 is exposing full image; reuse already-computed efc_out if ready, else compute eroded core for Stage 2. */
        t_s1_ms = t_edge_ms;
        t_s2_ms = t_core_ms;
        if (fb_ready) {
            s2_len = efc_fb_len;
            ms = efc_fb_ms;
        } else {
            s2_len = efc_prepare_frame(0, inset_mm, cal_on, cz_um, 1.0, 0, &ms, 0, NULL, NULL,
                                       xy_x, xy_y, xy_aa, layer);
        }
        s2_buf = efc_out;
        if (s2_len == 0) {
            HF(P + E_EXPO) = orig;
            __sync_synchronize();
            efc_clear_pre();
            pthread_mutex_lock(&efc_lock);
            efc_sk_img++;
            snprintf(efc_err, sizeof efc_err, "L%d skip: no layer image", layer + 1);
            efc_st = 0;
            pthread_mutex_unlock(&efc_lock);
            return;
        }
    }

    dead1 = t_on + (uint64_t)(t_s1_ms * 1000.0);
    efc_sleep_until(dead1, P);
    if (HB(P + E_FLAG) != 1) {
        mx_uv_off();
        efc_clear_pre();
        pthread_mutex_lock(&efc_lock);
        efc_sk_fail++;
        snprintf(efc_err, sizeof efc_err, "L%d: stopped during Stage 1", layer + 1);
        efc_st = 0;
        pthread_mutex_unlock(&efc_lock);
        return;
    }

    double got1 = (double)(mx_raw_us() - t_on) / 1e6;
    /* UV off -> swap to Stage 2 image (full image in inside-out mode, or core in fallback) -> UV on */
    ((void (*)(int, int))(uintptr_t)MX_UVON)(1, 0);
    if (mx_swap(s2_buf, s2_len) != 0) {
        char amsg[96], araw[104];
        if (HB(P + E_FLAG) == 1)
            HF(P + E_EXPO) = 0.0f;
        efc_clear_pre();
        pthread_mutex_lock(&efc_lock);
        efc_sk_fail++;
        snprintf(efc_err, sizeof efc_err, "L%d: Stage 2 swap failed (UV off, paused)", layer + 1);
        efc_st = 0;
        pthread_mutex_unlock(&efc_lock);
        snprintf(amsg, sizeof amsg, "EFC Stage 2 LCD swap failed on layer %d — UV off, pause requested", layer + 1);
        snprintf(araw, sizeof araw, "efc_s2_swap_fail L%d (len=%u)", layer + 1, (unsigned)s2_len);
        alert_add(6, "efc", amsg, araw);
        sg_sdcp_action("pause", layer + 1, "efc_swap_fail");
        return;
    }
    if (core_first) {
        int ebot = 0, etrans = 0;
        sgexpo_eff_layers(P, &ebot, &etrans);
        aw_save_prev_if_needed(layer, ebot, etrans, s2_buf, s2_len, xy_x, xy_y, xy_aa);
    } else {
        aw_clear_prev();
    }
    efc_clear_pre();
    if (HB(P + E_FLAG) != 1) {
        pthread_mutex_lock(&efc_lock);
        efc_sk_fail++;
        snprintf(efc_err, sizeof efc_err, "L%d: stopped after Stage 2 swap", layer + 1);
        efc_st = 0;
        pthread_mutex_unlock(&efc_lock);
        return;
    }

    ((void (*)(int, int))(uintptr_t)MX_UVON)(2, (int)pwm);
    t_on2 = mx_raw_us();
    if (duty1 > 0 && dsp_uv_duty_now() != duty1) {
        ((void (*)(int, int))(uintptr_t)MX_UVON)(1, 0);
        if (HB(P + E_FLAG) == 1)
            HF(P + E_EXPO) = 0.0f;
        pthread_mutex_lock(&efc_lock);
        efc_sk_fail++;
        snprintf(efc_err, sizeof efc_err, "L%d: UV PWM mismatch on Stage 2 (UV off)", layer + 1);
        efc_st = 0;
        pthread_mutex_unlock(&efc_lock);
        return;
    }

    dead2 = t_on2 + (uint64_t)(t_s2_ms * 1000.0);
    HF(P + E_EXPO) = (float)((double)(dead2 - t_on) / 1000.0 + MX_MARGIN_MS);
    __sync_synchronize();

    efc_sleep_until(dead2, P);
    ((void (*)(int, int))(uintptr_t)MX_UVON)(1, 0);
    double got2 = (double)(mx_raw_us() - t_on2) / 1e6;
    if (HB(P + E_FLAG) == 1)
        HF(P + E_EXPO) = 0.0f;
    __sync_synchronize();

    pthread_mutex_lock(&efc_lock);
    efc_st = 0;
    efc_cnt_ok++;
    efc_last_ms = ms;
    efc_last_t1 = (float)got1;
    efc_last_t2 = (float)got2;
    pthread_mutex_unlock(&efc_lock);
}

#include "sgaw.c"
#include "sgawprobe.c"

static void *efc_thread(void *arg)
{
    int last_done_layer = -1;
    int was_job = 0;
    int fast_poll = 0;
    (void)arg;
    efc_tid = (pid_t)syscall(SYS_gettid);
    for (;;) {
        struct timespec ts = { 0, fast_poll ? 10000000 : 100000000 };   /* 10 ms when printing+active, 100 ms idle */
        nanosleep(&ts, NULL);
        int xy_x = 10000, xy_y = 10000, xy_aa = 1;
        int xy_on = (xy_avail && sgexpo_rp_xy(&xy_x, &xy_y, &xy_aa));
        if (!efc_avail || (!efc_on && !xy_on && !aw_on && !aw_enabled && aw_pre_layer < 0) || SG_READONLY) {
            efc_swapping = 0;
            efc_clear_pre();
            fast_poll = 0;
            continue;
        }
        uintptr_t P = HW(W_PPTR);
        int job = (P && !(P & 3) && s_active);
        fast_poll = job;
        if (!job) {
            if (was_job) {
                was_job = 0;
                last_done_layer = -1;
                efc_clear_pre();
                aw_clear_pre();
                aw_clear_prev();
                /* Auto-clear 6-zone calibration mode when the print ends */
                pthread_mutex_lock(&efc_lock);
                if (efc_cal_on) {
                    efc_cal_on = 0;
                    memcpy(efc_cz, efc_cz_def, sizeof efc_cz);
                    if (efc_auto_on) {
                        efc_on = 0;
                        efc_auto_on = 0;
                    }
                    efc_save();
                }
                efc_st = 0;
                aw_st = 0;
                pthread_mutex_unlock(&efc_lock);
            }
            efc_swapping = 0;
            continue;
        }
        if (!was_job) {
            was_job = 1;
            aw_clear_pre();
            aw_clear_prev();
            pthread_mutex_lock(&efc_lock);
            efc_used_seq = efc_ready_seq;
            if (aw_enabled) {
                aw_stats = (struct aw_stats){0};
                aw_observed = aw_captured = -1;
            }
            aw_st = 0;
            aw_cur_layer = aw_cur_pass = aw_last_ms = aw_last_tx_ms = 0;
            aw_last_bytes = aw_cnt_ok = aw_cnt_skip = aw_cnt_fail = 0;
            aw_last_t[0] = aw_last_t[1] = aw_last_t[2] = 0.0f;
            aw_err[0] = 0;
            efc_cnt_pre = efc_cnt_ok = 0;
            efc_sk_mode = efc_sk_uv = efc_sk_calc = efc_sk_stale = efc_sk_img = efc_sk_fail = 0;
            efc_last_ms = 0;
            efc_last_t1 = efc_last_t2 = 0.0f;
            efc_err[0] = 0;
            xy_cur_layer = 0;
            xy_last_ms = 0;
            xy_cnt_ok = xy_cnt_clip = xy_sk_fail = 0;
            xy_err[0] = 0;
            pthread_mutex_unlock(&efc_lock);
        }

        int layer = HI(P + W_LAYER);
        int nlay = efc_target_layers(P);
        if (aw_enabled) {
            pthread_mutex_lock(&efc_lock);
            aw_observed = layer;
            pthread_mutex_unlock(&efc_lock);
        }
        if (aw_pre_layer >= 0 && layer != aw_pre_layer)
            aw_clear_pre();
        if (aw_pre_layer >= 0 && aw_pre_layer == layer) {
            if (!sgcpl_is_active() && HB(P + E_FLAG) == 1) {
                aw_run_passes(P, layer);
                last_done_layer = layer;
            }
            continue;
        }
        if (layer < 0 || layer == last_done_layer)
            continue;

        /* Snapshot EFC config under lock */
        int mode, inset_um, edge_pct, dim_pct, taper, cal_on, cz[6];
        int aw_active_cfg;
        pthread_mutex_lock(&efc_lock);
        mode = efc_mode;
        inset_um = efc_inset_um;
        edge_pct = efc_edge_pct;
        dim_pct = efc_dim_pct;
        taper = efc_taper;
        cal_on = efc_cal_on;
        aw_active_cfg = aw_on;
        memcpy(cz, efc_cz, sizeof cz);
        pthread_mutex_unlock(&efc_lock);

        if (!cal_on) {
            int rm, ri, re, rd, rt;
            if (sgexpo_rp_efc(&rm, &ri, &re, &rd, &rt)) {
                mode = rm;
                inset_um = ri;
                edge_pct = re;
                dim_pct = rd;
                taper = rt;
            }
        }

        int bot = 0, trans = 0;
        sgexpo_eff_layers(P, &bot, &trans);
        int do_efc = (efc_on && layer < nlay && (cal_on || inset_um > 0));
        if (!do_efc && aw_avail && aw_active_cfg && !cal_on && !sgmx_active() && !mx_cap &&
            layer >= aw_start_layer(bot, trans)) {
            if (HB(P + E_FLAG) == 0 && HB(P + W_STATE) == 2 &&
                aw_prepare_layer(P, layer, xy_on, xy_x, xy_y, xy_aa))
                last_done_layer = layer;
            continue;
        }
        if (!do_efc && !xy_on) {
            if (aw_enabled && !aw_active_cfg && !cal_on && !sgmx_active()) {
                if (layer >= bot + trans && aw_probe_layer(P, layer))
                    last_done_layer = layer;
            }
            continue;
        }

        if (!do_efc) {
            /* XY shrinkage compensation only (normal layers or EFC off): scale & pre-swap during Wait Before Print */
            if (HB(P + E_FLAG) == 0 && HB(P + W_STATE) == 2) {
                int have = 0;
                pthread_mutex_lock(&efc_lock);
                if (efc_inburst && now_us() - efc_last_us >= 100000u)
                    efc_finish_burst();
                have = (efc_ready >= 0 && efc_ready_seq != efc_used_seq);
                pthread_mutex_unlock(&efc_lock);
                if (!have)
                    continue;

                int ms = 0, clipped = 0, ok_xy = 0, orig_idx = -1, hold_uv = 0;
                uint32_t orig_len = 0;
                efc_swapping = 1;
                float sw = HF(P + W_WAIT), raised = 0.0f;
                if (!sgcpl_is_active() && sw >= 0.0f && sw < 3.6e6f) {
                    raised = sw + 5000.0f;
                    HF(P + W_WAIT) = raised;
                    __sync_synchronize();
                }
                size_t olen = xy_prepare_frame(xy_x, xy_y, xy_aa, layer, &ms, &clipped,
                                               1, &orig_idx, &orig_len);
                if (olen > 0 && HB(P + E_FLAG) == 0) {
                    if (mx_swap(efc_out, olen) == 0) {
                        ok_xy = 1;
                    } else {
                        int restored = (orig_idx >= 0 && efc_buf[orig_idx] && orig_len > 0 &&
                                        HB(P + E_FLAG) == 0 && mx_swap(efc_buf[orig_idx], orig_len) == 0);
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
                            snprintf(araw, sizeof araw, "xy_swap_fail L%d (len=%u)", layer + 1, (unsigned)olen);
                            alert_add(6, "efc", amsg, araw);
                            sg_sdcp_action("pause", layer + 1, "xy_swap_fail");
                        }
                    }
                }
                if (orig_idx >= 0) {
                    pthread_mutex_lock(&efc_lock);
                    if (efc_busy == orig_idx) efc_busy = -1;
                    pthread_mutex_unlock(&efc_lock);
                }
                if (!hold_uv && raised > 0.0f && HF(P + W_WAIT) == raised) {
                    HF(P + W_WAIT) = sw;
                    __sync_synchronize();
                }
                pthread_mutex_lock(&efc_lock);
                if (ok_xy) {
                    xy_cnt_ok++;
                    if (clipped) xy_cnt_clip++;
                    xy_cur_layer = layer + 1;
                    xy_last_ms = ms;
                }
                pthread_mutex_unlock(&efc_lock);
                efc_swapping = 0;
                last_done_layer = layer;
            }
            continue;
        }

        if (mode == 0) {
            /* 2-Stage (inside-out): pre-swap eroded core during Wait Before Print so Stage 1 cures core first */
            if (HB(P + E_FLAG) == 0 && HB(P + W_STATE) == 2 && efc_pre_layer != layer) {
                if (efc_calc_2stage_ms(HF(P + E_EXPO), edge_pct, NULL, NULL)) {
                    int have = 0;
                    pthread_mutex_lock(&efc_lock);
                    if (efc_inburst && now_us() - efc_last_us >= 100000u)
                        efc_finish_burst();
                    have = (efc_ready >= 0 && efc_ready_seq != efc_used_seq);
                    pthread_mutex_unlock(&efc_lock);
                    if (have) {
                        int ms = 0, orig_idx = -1, hold_uv = 0;
                        uint32_t orig_len = 0;
                        efc_clear_pre();
                        efc_swapping = 1;
                        pthread_mutex_lock(&efc_lock);
                        efc_st = 1;
                        efc_cur_layer = layer + 1;
                        efc_cur_nlay = nlay;
                        pthread_mutex_unlock(&efc_lock);

                        /* Guard against UV turning on mid-prepare/SPI-swap (16K erosion + SPI can take >2 s) */
                        float sw = HF(P + W_WAIT), raised = 0.0f;
                        if (!sgcpl_is_active() && sw >= 0.0f && sw < 3.6e6f) {
                            raised = sw + 5000.0f;
                            HF(P + W_WAIT) = raised;
                            __sync_synchronize();
                        }
                        size_t olen = efc_prepare_frame(0, (double)inset_um / 1000.0, cal_on, cz, 1.0, 0,
                                                        &ms, 1, &orig_idx, &orig_len,
                                                        xy_x, xy_y, xy_aa, layer);
                        if (olen > 0 && HB(P + E_FLAG) == 0) {
                            int rc = (HB(P + E_FLAG) == 0) ? mx_swap(efc_out, olen) : -1;
                            if (rc == 0) {
                                efc_pre_layer = layer;
                                efc_pre_idx = orig_idx;
                                efc_pre_len = orig_len;
                                efc_pre_ms = ms;
                                pthread_mutex_lock(&efc_lock);
                                efc_cnt_pre++;
                                pthread_mutex_unlock(&efc_lock);
                            } else {
                                int e0 = (HB(P + E_FLAG) == 0);
                                int restored = (e0 && orig_idx >= 0 && efc_buf[orig_idx] && orig_len > 0 &&
                                                mx_swap(efc_buf[orig_idx], orig_len) == 0);
                                pthread_mutex_lock(&efc_lock);
                                if (e0) {
                                    efc_sk_fail++;
                                    snprintf(efc_err, sizeof efc_err, "L%d: Core pre-swap failed (%s)", layer + 1,
                                             restored ? "restored original" : "restore failed, UV blocked");
                                }
                                if (efc_busy == orig_idx) efc_busy = -1;
                                pthread_mutex_unlock(&efc_lock);
                                if (e0 && !restored) {
                                    char amsg[96], araw[104];
                                    hold_uv = 1;
                                    HF(P + E_EXPO) = 0.0f;
                                    if (sw >= 0.0f && sw < 3.6e6f)
                                        HF(P + W_WAIT) = sw + 30000.0f;
                                    __sync_synchronize();
                                    snprintf(amsg, sizeof amsg, "EFC core LCD swap failed on layer %d — UV blocked, pause requested", layer + 1);
                                    snprintf(araw, sizeof araw, "efc_pre_swap_fail L%d (len=%u)", layer + 1, (unsigned)olen);
                                    alert_add(6, "efc", amsg, araw);
                                    sg_sdcp_action("pause", layer + 1, "efc_swap_fail");
                                }
                            }
                        } else if (olen > 0) {
                            /* UV turned on while computing erosion (e.g. L0): keep efc_out for Stage 2 fallback */
                            efc_fb_layer = layer;
                            efc_fb_len = olen;
                            efc_fb_ms = ms;
                            pthread_mutex_lock(&efc_lock);
                            if (efc_busy == orig_idx) efc_busy = -1;
                            pthread_mutex_unlock(&efc_lock);
                        }
                        if (!hold_uv && raised > 0.0f && HF(P + W_WAIT) == raised) {
                            HF(P + W_WAIT) = sw;
                            __sync_synchronize();
                        }
                        pthread_mutex_lock(&efc_lock);
                        efc_st = 0;
                        pthread_mutex_unlock(&efc_lock);
                        efc_swapping = 0;
                    }
                }
            } else if (HB(P + E_FLAG) == 1) {
                if (!sgcpl_is_active()) {
                    efc_run_2stage(P, layer, nlay, (double)inset_um / 1000.0, edge_pct, cal_on, cz,
                                   xy_x, xy_y, xy_aa);
                    last_done_layer = layer;
                }
            }
        } else {
            /* 1-Stage Erosion / Edge Dim: transform & swap during Wait Before Print (before UV turns on) */
            if (HB(P + E_FLAG) == 0 && HB(P + W_STATE) == 2) {
                int bot = 0, trans = 0;
                sgexpo_eff_layers(P, &bot, &trans);
                float orig = HF(P + E_EXPO);
                double t_bot = sgexpo_bottom_ms(), t_norm = sgexpo_normal_ms();
                double scale = efc_taper_scale(layer, bot, trans, nlay, (double)orig, t_bot, t_norm, taper);
                int ms = 0;

                /* Check if a new burst is ready */
                int have = 0;
                pthread_mutex_lock(&efc_lock);
                if (efc_inburst && now_us() - efc_last_us >= 100000u)
                    efc_finish_burst();
                have = (efc_ready >= 0 && efc_ready_seq != efc_used_seq);
                pthread_mutex_unlock(&efc_lock);
                if (!have)
                    continue;

                efc_swapping = 1;
                float sw = HF(P + W_WAIT), raised = 0.0f;
                int hold_uv = 0;
                if (!sgcpl_is_active() && sw >= 0.0f && sw < 3.6e6f) {
                    raised = sw + 5000.0f;
                    HF(P + W_WAIT) = raised;
                    __sync_synchronize();
                }
                pthread_mutex_lock(&efc_lock);
                efc_st = 1;
                efc_cur_layer = layer + 1;
                efc_cur_nlay = nlay;
                pthread_mutex_unlock(&efc_lock);

                int orig_idx = -1;
                uint32_t orig_len = 0;
                size_t olen = efc_prepare_frame(mode, (double)inset_um / 1000.0, cal_on, cz, scale, dim_pct,
                                                &ms, 1, &orig_idx, &orig_len,
                                                xy_x, xy_y, xy_aa, layer);
                int ok1 = 0;
                if (olen > 0 && HB(P + E_FLAG) == 0) {
                    if (mx_swap(efc_out, olen) != 0) {
                        int restored = (orig_idx >= 0 && efc_buf[orig_idx] && orig_len > 0 &&
                                        HB(P + E_FLAG) == 0 && mx_swap(efc_buf[orig_idx], orig_len) == 0);
                        pthread_mutex_lock(&efc_lock);
                        efc_sk_fail++;
                        snprintf(efc_err, sizeof efc_err, "L%d: 1-stage swap failed (%s)", layer + 1,
                                 restored ? "restored original" : "restore failed, UV blocked");
                        pthread_mutex_unlock(&efc_lock);
                        if (!restored) {
                            char amsg[96], araw[104];
                            hold_uv = 1;
                            HF(P + E_EXPO) = 0.0f;
                            if (sw >= 0.0f && sw < 3.6e6f)
                                HF(P + W_WAIT) = sw + 30000.0f;
                            __sync_synchronize();
                            snprintf(amsg, sizeof amsg, "EFC 1-stage LCD swap failed on layer %d — UV blocked, pause requested", layer + 1);
                            snprintf(araw, sizeof araw, "efc_1st_swap_fail L%d (len=%u)", layer + 1, (unsigned)olen);
                            alert_add(6, "efc", amsg, araw);
                            sg_sdcp_action("pause", layer + 1, "efc_swap_fail");
                        }
                    } else {
                        ok1 = 1;
                    }
                }
                if (orig_idx >= 0) {
                    if (ok1 && aw_avail && aw_on && aw_prev && layer + 1 >= aw_start_layer(bot, trans))
                        aw_save_prev(layer, efc_buf[orig_idx], orig_len, xy_x, xy_y, xy_aa);
                    pthread_mutex_lock(&efc_lock);
                    if (efc_busy == orig_idx) efc_busy = -1;
                    pthread_mutex_unlock(&efc_lock);
                }
                if (!hold_uv && raised > 0.0f && HF(P + W_WAIT) == raised) {
                    HF(P + W_WAIT) = sw;
                    __sync_synchronize();
                }

                pthread_mutex_lock(&efc_lock);
                efc_st = 0;
                if (ok1) efc_cnt_ok++;
                efc_last_ms = ms;
                efc_last_t1 = orig / 1000.0f;
                efc_last_t2 = 0.0f;
                pthread_mutex_unlock(&efc_lock);
                efc_swapping = 0;
                last_done_layer = layer;
            }
        }
    }
    return NULL;
}

/* Called from sgwait.c to check if 1-stage EFC is currently swapping an image before UV. */
static int sgefc_busy_wait(void)
{
    return efc_swapping ? 1 : 0;
}

/* Called from writer thread (0.5 s tick): starts thread once, allocates/frees buffers on demand. */
static void sgefc_tick(void)
{
    static pid_t th_pid;
    if (!efc_avail)
        return;
    if (!efc_loaded && csvdir_ready()) {
        pthread_mutex_lock(&efc_lock);
        if (!efc_loaded) {
            efc_load();
            efc_loaded = 1;
        }
        pthread_mutex_unlock(&efc_lock);
    }
    if (!aw_loaded && csvdir_ready()) {
        pthread_mutex_lock(&efc_lock);
        if (!aw_loaded) {
            aw_load();
            aw_loaded = 1;
        }
        pthread_mutex_unlock(&efc_lock);
    }
    pid_t me = getpid();
    if (th_pid != me) {
        pthread_t th;
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 128 * 1024);
        if (pthread_create(&th, &at, efc_thread, NULL) == 0)
            th_pid = me;
        pthread_attr_destroy(&at);
    }

    /* Arm capture & allocate shared buffers when EFC is ON (idle or layers 1..N) or Resin Profile XY scaling is active. */
    uintptr_t P = HW(W_PPTR);
    int job = (P && !(P & 3) && s_active);
    int need = (aw_enabled && job) || (aw_avail && aw_on && !SG_READONLY);
    int need_aw_prev = (aw_avail && aw_on && aw_prev && !SG_READONLY);
    if (efc_on && !SG_READONLY) {
        if (!job) {
            need = 1;                  /* armed before job starts so layer 0 image is captured */
        } else {
            int layer = HI(P + W_LAYER);
            int nlay = efc_target_layers(P);
            if (layer < nlay)
                need = 1;
        }
    }
    if (xy_avail && !SG_READONLY && sgexpo_rp_xy(NULL, NULL, NULL))
        need = 1;

    if (need && !efc_cap) {
        uint8_t *b0 = malloc(EFC_BUF);
        uint8_t *b1 = malloc(EFC_BUF);
        uint8_t *bo = malloc(EFC_OUT_BUF);
        uint32_t *of = malloc((MXM_HALFROWS + 1u) * sizeof(uint32_t));
        struct efc_ws *ws = calloc(1, sizeof *ws);
        struct xy_ws *xws = calloc(1, sizeof *xws);
        if (b0 && b1 && bo && of && ws && xws) {
            pthread_mutex_lock(&efc_lock);
            efc_buf[0] = b0;
            efc_buf[1] = b1;
            efc_out = bo;
            efc_off = of;
            efc_ws = ws;
            xy_ws = xws;
            efc_inburst = 0;
            efc_ready = -1;
            efc_busy = -1;
            efc_cap = 1;
            pthread_mutex_unlock(&efc_lock);
        } else {
            free(b0); free(b1); free(bo); free(of); free(ws); free(xws);
            efc_seterr("out of memory for EFC/XY buffers");
        }
    } else if (!need && efc_cap && efc_st == 0 && !efc_swapping && aw_st == 0 && aw_pre_layer < 0) {
        pthread_mutex_lock(&efc_lock);
        if (efc_busy < 0) {
            efc_cap = 0;
            free(efc_buf[0]); efc_buf[0] = NULL;
            free(efc_buf[1]); efc_buf[1] = NULL;
            free(efc_out);    efc_out = NULL;
            free(efc_off);    efc_off = NULL;
            free(efc_ws);     efc_ws = NULL;
            free(xy_ws);      xy_ws = NULL;
            free(aw_prev_buf); aw_prev_buf = NULL;
            aw_prev_layer = -1; aw_prev_len = 0;
            efc_inburst = 0;
            efc_ready = -1;
        }
        pthread_mutex_unlock(&efc_lock);
    }
    if (need_aw_prev && efc_cap && !aw_prev_buf) {
        uint8_t *pb = malloc(EFC_BUF);
        if (pb) {
            pthread_mutex_lock(&efc_lock);
            aw_prev_buf = pb;
            aw_prev_layer = -1;
            aw_prev_len = 0;
            pthread_mutex_unlock(&efc_lock);
        } else {
            aw_seterr("out of memory for prev-layer buffer");
        }
    } else if (!need_aw_prev && aw_prev_buf && efc_st == 0 && !efc_swapping && aw_st == 0 && aw_pre_layer < 0) {
        pthread_mutex_lock(&efc_lock);
        free(aw_prev_buf);
        aw_prev_buf = NULL;
        aw_prev_layer = -1;
        aw_prev_len = 0;
        pthread_mutex_unlock(&efc_lock);
    }
}

static void sgefc_init(void)
{
    if (!w_ok || !e_ok || !dsp_sig_ok() || !mx_uvcode_ok())
        return;
    if (access("/customer/mod/sgefc_disable", F_OK) == 0)
        return;
    if (csvdir_ready()) {
        efc_load();
        efc_loaded = 1;
        aw_load();
        aw_loaded = 1;
    }
    aw_avail = h_ok && !SG_READONLY && access("/customer/mod/sgaw_disable", F_OK) != 0;
    aw_enabled = aw_avail && access("/customer/mod/sgaw_probe", F_OK) == 0;
    efc_avail = 1;
    xy_avail = (access("/customer/mod/sgxy_disable", F_OK) != 0);
}

/* Auto-arm 6-zone EFC Calibration when reprinting a CFW EFC Calibration .goo file (from touchscreen or WebGUI Files). */
static void sgefc_on_print_file(const char *path)
{
    uint8_t hdr[0x44];
    int cz[6], fd;
    ssize_t r;
    if (!efc_avail || SG_READONLY || !path || !path[0] || !has_suffix(path, ".goo"))
        return;
    fd = real_open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    r = real_read(fd, hdr, sizeof hdr);
    real_close(fd);
    if (r < (ssize_t)sizeof hdr || !mxm_parse_goo_efc(hdr, (size_t)r, cz))
        return;
    pthread_mutex_lock(&efc_lock);
    if (!efc_cal_on) {
        efc_auto_on = !efc_on;
        efc_on = 1;
        efc_cal_on = 1;
        memcpy(efc_cz, cz, sizeof efc_cz);
        efc_loaded = 1;
        efc_err[0] = 0;
    }
    pthread_mutex_unlock(&efc_lock);
}

static void sgefc_cmd(const char *c, char *res, size_t len)
{
    double v[8];
    int n;
    if (!efc_avail) {
        snprintf(res, len, "error: EFC unavailable");
        return;
    }
    if (strncmp(c, "on", 2) == 0 && (c[2] == 0 || c[2] == '\n' || c[2] == '\r' || c[2] == ' ')) {
        pthread_mutex_lock(&efc_lock);
        efc_on = 1;
        efc_auto_on = 0;
        efc_loaded = 1;
        efc_err[0] = 0;
        efc_save();
        pthread_mutex_unlock(&efc_lock);
        snprintf(res, len, "ok efc on");
    } else if (strncmp(c, "off", 3) == 0 && (c[3] == 0 || c[3] == '\n' || c[3] == '\r' || c[3] == ' ')) {
        pthread_mutex_lock(&efc_lock);
        efc_on = 0;
        efc_cal_on = 0;
        efc_auto_on = 0;
        memcpy(efc_cz, efc_cz_def, sizeof efc_cz);
        efc_loaded = 1;
        efc_err[0] = 0;
        efc_save();
        pthread_mutex_unlock(&efc_lock);
        snprintf(res, len, "ok efc off");
    } else if (strncmp(c, "set ", 4) == 0) {
        n = parse_nums(c + 4, v, 6);
        if (n != 6) {
            snprintf(res, len, "error: efc set needs 6 args");
            return;
        }
        int mode = (int)v[0], inset = (int)v[1], ep = (int)v[2], dp = (int)v[3], tap = (int)v[4], lay = (int)v[5];
        if (mode < 0 || mode > 2 || inset < 0 || inset > 1000 || ep < 50 || ep > 150 ||
            dp < 10 || dp > 90 || tap < 0 || tap > 2 || lay < 0 || lay > 30) {
            snprintf(res, len, "error: efc range");
            return;
        }
        pthread_mutex_lock(&efc_lock);
        efc_mode = mode;
        efc_inset_um = inset;
        efc_edge_pct = ep;
        efc_dim_pct = dp;
        efc_taper = tap;
        efc_layers = lay;
        efc_loaded = 1;
        efc_err[0] = 0;
        efc_save();
        pthread_mutex_unlock(&efc_lock);
        snprintf(res, len, "ok efc set");
    } else if (strncmp(c, "cal ", 4) == 0) {
        n = parse_nums(c + 4, v, 7);
        if (n < 1) {
            snprintf(res, len, "error: efc cal");
            return;
        }
        int on = v[0] >= 0.5 ? 1 : 0;
        if (on && n != 7) {
            snprintf(res, len, "error: efc cal needs 6 zones");
            return;
        }
        pthread_mutex_lock(&efc_lock);
        efc_cal_on = on;
        efc_auto_on = 0;
        if (on) {
            for (int i = 0; i < 6; i++) {
                int z = (int)v[1 + i];
                if (z < 0) z = 0;
                if (z > 1000) z = 1000;
                efc_cz[i] = z;
            }
            efc_on = 1;
        } else {
            memcpy(efc_cz, efc_cz_def, sizeof efc_cz);
        }
        efc_loaded = 1;
        efc_err[0] = 0;
        efc_save();
        pthread_mutex_unlock(&efc_lock);
        snprintf(res, len, "ok efc cal %d", on);
    } else {
        snprintf(res, len, "error: efc cmd");
    }
}

static int sgefc_json(char *buf, size_t len)
{
    int on, mode, inset, ep, dp, tap, lay, cal, cz[6], st, cl, nl, ms;
    int rp_ovr = 0, rm = 0, ri = 0, re = 100, rd = 40, rt = 0;
    int xy_on = 0, xy_sx = 10000, xy_sy = 10000, xy_aa = 1, xcl, xms;
    unsigned c_pre, c_ok, sk_m, sk_u, sk_c, sk_s, sk_i, sk_f;
    unsigned xok, xclip, xsk;
    float t1, t2;
    char err[96], xerr[96];
    if (!efc_avail)
        return snprintf(buf, len, ",\"efc\":null,\"xy\":null");
    pthread_mutex_lock(&efc_lock);
    struct aw_stats aw = aw_stats;
    on = efc_on; mode = efc_mode; inset = efc_inset_um; ep = efc_edge_pct;
    dp = efc_dim_pct; tap = efc_taper; lay = efc_layers; cal = efc_cal_on;
    memcpy(cz, efc_cz, sizeof cz);
    st = efc_st; cl = efc_cur_layer; nl = efc_cur_nlay; ms = efc_last_ms;
    t1 = efc_last_t1; t2 = efc_last_t2;
    c_pre = efc_cnt_pre; c_ok = efc_cnt_ok;
    sk_m = efc_sk_mode; sk_u = efc_sk_uv; sk_c = efc_sk_calc;
    sk_s = efc_sk_stale; sk_i = efc_sk_img; sk_f = efc_sk_fail;
    snprintf(err, sizeof err, "%s", efc_err);
    xcl = xy_cur_layer; xms = xy_last_ms;
    xok = xy_cnt_ok; xclip = xy_cnt_clip; xsk = xy_sk_fail;
    snprintf(xerr, sizeof xerr, "%s", xy_err);
    pthread_mutex_unlock(&efc_lock);
    int prefix = 0;
    if (aw_enabled) {
        prefix = snprintf(buf, len,
            ",\"aw_probe\":{\"layer\":%d,\"result\":%d,\"ms\":%u,\"bytes\":%u,"
            "\"ok\":%u,\"rejected\":%u,\"interrupted\":%u}",
            aw.layer, aw.result, aw.ms, aw.bytes, aw.ok, aw.rejected, aw.interrupted);
        if (prefix < 0 || (size_t)prefix >= len)
            return prefix;
    }
    {
        int aw_on_s, aw_st_s, aw_stages_s, aw_pitch_s, aw_phase_s, aw_dwell_s, aw_prev_s, aw_from_s, aw_pct_s;
        int aw_cl, aw_cp, aw_ms_s, aw_tx_s;
        unsigned aw_bytes_s, aw_ok_s, aw_skip_s, aw_fail_s;
        float aw_t_s[3];
        char aw_err_s[96];
        pthread_mutex_lock(&efc_lock);
        aw_on_s = aw_on; aw_st_s = aw_st; aw_stages_s = aw_stages; aw_pitch_s = aw_pitch_um;
        aw_phase_s = aw_phase; aw_dwell_s = aw_dwell_ms; aw_prev_s = aw_prev; aw_from_s = aw_from; aw_pct_s = aw_expo_pct;
        aw_cl = aw_cur_layer; aw_cp = aw_cur_pass; aw_ms_s = aw_last_ms; aw_tx_s = aw_last_tx_ms;
        aw_bytes_s = aw_last_bytes; aw_ok_s = aw_cnt_ok; aw_skip_s = aw_cnt_skip; aw_fail_s = aw_cnt_fail;
        aw_t_s[0] = aw_last_t[0]; aw_t_s[1] = aw_last_t[1]; aw_t_s[2] = aw_last_t[2];
        snprintf(aw_err_s, sizeof aw_err_s, "%s", aw_err);
        pthread_mutex_unlock(&efc_lock);
        int aw_n = snprintf(buf + prefix, len - (size_t)prefix,
            ",\"aw\":{\"avail\":%d,\"on\":%d,\"stages\":%d,\"pitch\":%d,\"phase\":%d,"
            "\"dwell\":%d,\"prev\":%d,\"from\":%d,\"pct\":%d,\"st\":%d,\"layer\":%d,\"pass\":%d,"
            "\"ms\":%d,\"tx_ms\":%d,\"bytes\":%u,\"t\":[%.2f,%.2f,%.2f],"
            "\"ok\":%u,\"skip\":%u,\"fail\":%u,\"err\":\"%s\"}",
            aw_avail ? 1 : 0, aw_on_s, aw_stages_s, aw_pitch_s, aw_phase_s,
            aw_dwell_s, aw_prev_s, aw_from_s, aw_pct_s, aw_st_s, aw_cl, aw_cp,
            aw_ms_s, aw_tx_s, aw_bytes_s, (double)aw_t_s[0], (double)aw_t_s[1], (double)aw_t_s[2],
            aw_ok_s, aw_skip_s, aw_fail_s, aw_err_s);
        if (aw_n < 0 || (size_t)aw_n >= len - (size_t)prefix)
            return prefix;
        prefix += aw_n;
    }
    rp_ovr = sgexpo_rp_efc(&rm, &ri, &re, &rd, &rt);
    xy_on = xy_avail && sgexpo_rp_xy(&xy_sx, &xy_sy, &xy_aa);
    return prefix + snprintf(buf + prefix, len - prefix,
        ",\"efc\":{\"on\":%d,\"mode\":%d,\"inset\":%d,\"edge_pct\":%d,\"dim_pct\":%d,"
        "\"taper\":%d,\"layers\":%d,\"cal\":%d,\"cz\":[%d,%d,%d,%d,%d,%d],"
        "\"st\":%d,\"layer\":%d,\"nlay\":%d,\"ms\":%d,\"t1\":%.2f,\"t2\":%.2f,\"err\":\"%s\","
        "\"pre\":%u,\"ok\":%u,\"sk_m\":%u,\"sk_u\":%u,\"sk_c\":%u,\"sk_s\":%u,\"sk_i\":%u,\"sk_f\":%u,"
        "\"rp_ovr\":%d,\"rp_mode\":%d,\"rp_inset\":%d,\"rp_edge\":%d,\"rp_dim\":%d,\"rp_taper\":%d}"
        ",\"xy\":{\"avail\":%d,\"on\":%d,\"sx\":%d,\"sy\":%d,\"aa\":%d,"
        "\"ok\":%u,\"clip\":%u,\"sk\":%u,\"ms\":%d,\"layer\":%d,\"err\":\"%s\"}",
        on, mode, inset, ep, dp, tap, lay, cal, cz[0], cz[1], cz[2], cz[3], cz[4], cz[5],
        st, cl, nl, ms, (double)t1, (double)t2, err,
        c_pre, c_ok, sk_m, sk_u, sk_c, sk_s, sk_i, sk_f,
        rp_ovr, rm, ri, re, rd, rt,
        xy_avail ? 1 : 0, xy_on ? 1 : 0, xy_sx, xy_sy, xy_aa,
        xok, xclip, xsk, xms, xcl, xerr);
}
