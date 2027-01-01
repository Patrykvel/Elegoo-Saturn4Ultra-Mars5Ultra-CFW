/*
 * sgmx.c - MULTI EXPOSURE for real prints: each of the four screen quadrants gets its own UV time on the NORMAL
 * layers of a normally sliced file. #included by sgtap.c after sgdisp.c, AA variant only (it needs the board link code: spi_fd, dsp_*).
 * Method: the layer is exposed in stages. Stage 1 is the app's own exposure (its image, its UV); when the shortest time is over, the UV goes
 * off, the image is replaced by the same stream with the half rows of the finished quadrants blacked out (sgmxmask.h; 28 2a 2c + stream + 4c x8
 * + 29, about 0.6 s dark), the UV comes back on at the app's own level, and so on until the longest time is over. The app's end of exposure
 * (P+0x24c, ms since P+0x338) is preset in the wait to the sum of the stages plus a generous swap allowance (so the app never ends a stage
 * sequence), and rewritten to the exact end when the last stage starts; the last stage's UV is switched off by this module at its deadline.
 * Facts: the image of layer N+1 is sent right after exposure N ends; during an
 * exposure the app writes only fan frames; real streams are 12460 half rows of exactly 7560 px, runs <= 72. The app ends the exposure when
 * now_ms - P+0x338 > P+0x24c (0x7d17c..0x7d1a4), then clears P+0x30c, UV off (0x81be4(1,0)), 28.
 * Pieces:
 *   sgmx_capture: called from the write wrapper for every write to the board link while armed; collects each image burst (0x3c packets of
 *       >= 0x400 bytes) into one of two 4 MB buffers (allocated by the writer tick when the switch goes ON, freed when it is OFF). Its own writes
 *       (this module's thread) are skipped by thread id. A burst is "ready" when a non-image frame follows (or 100 ms of silence).
 *   sgmx_latch: from sgexpo.c e_latch, at the start of a NORMAL layer's wait (the block is loaded, the image has been sent): parse the newest
 *       burst (every image is used once), find the quadrants with content, build the stage plan from the times, preset P+0x24c.
 *   mx_thread: 10 ms poll of P+0x30c; at the start of an exposure of a planned layer it runs the stages (UV off / swap / UV on at absolute
 *       deadlines on CLOCK_MONOTONIC_RAW, measured UV-on time per stage).
 * Safety rules: the dose can come out short, never long. Any error (write failure, flag dropped, switch off, image changed, UV duty differs after
 * a restore) = UV off, remaining stages dropped, P+0x24c = 0 so the app ends the exposure now. A quadrant with no content on a layer gets no stage.
 * Bottom and transition layers, and every layer whose image was not captured cleanly, run with the file's time. Exclusive with Manual Exposure
 * (sgexpo.c) in both directions. The switch (command "mx on") ends with the job; the four times and the two mirror flags persist in
 * <csvdir>/MULTIEXPO. Commands: "mx on", "mx off", "mx set T1 T2 T3 T4 MIRX MIRY" (T in s, box order TL TR BL BR as the dashboard card shows them;
 * MIRX / MIRY 1 = the stream's quadrant numbering is mirrored left-right / top-bottom against the slicer view). Kill switch:
 * /customer/mod/sgmx_disable. live.json "mx":{...}, absent in the normal variant.
 * SCREEN-ONLY DRY RUN (no UV, e.g. to capture the layer stream with the vat out): while <csvdir>/DRYRUN exists, mx_thread polls every 2 ms during
 * a job and cuts the UV lamp (the app's own pwm_set(UV, 0)) as soon as it is lit during an exposure (flag P+0x30c = 1). The app still decodes
 * and sends every layer image. Lamp-on time is about one poll (a few ms) per layer, never the exposure time. The file is deleted when the job
 * has ended (no print structure for 5 s), so only one print is affected. live.json mx.dry = [file present, cuts].
 */
#include "sgmxmask.h"

#define MX_BUF       (4u << 20)
#define MX_SWAP_ALLOW_MS 3000.0       /* P+SG_PO_EXPO preset: allowance per swap (a swap takes ~0.6 s) */
#define MX_MARGIN_MS     60.0         /* P+SG_PO_EXPO at the last stage = our deadline + this; the UV is off by us at the deadline */
#define MX_LAST       8
#define MX_UVON       SG_MX_UVON      /* the app's UV function (mode, pwm): (2, byte of float P+SG_PO_UV) = exposure level, (1, 0) = off */
#define MX_UVON_CODE  0xe3500001u     /* cmp r0, #1 */
#define MX_FILE       "MULTIEXPO"

static pthread_mutex_t mx_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int mx_cap;          /* capture armed, buffers allocated */
static volatile pid_t mx_tid;        /* the engine thread: its own writes are not captured */
static volatile int mx_on;           /* the switch */
static char mx_prev_rp[64];          /* resin profile suspended while mx_on is active (auto-restored on job end) */
static volatile int mx_avail;        /* code verified, not disabled */
static uint8_t *mx_buf[2];
static uint8_t *mx_out;
static uint32_t *mx_off;
static int mx_inburst, mx_idx, mx_over;
static uint32_t mx_rl;
static uint64_t mx_last_us;
static int mx_ready = -1, mx_busy = -1;
static uint32_t mx_ready_len;
static unsigned mx_ready_seq, mx_overs;
static double mx_t[8] = {5, 10, 15, 20, 20, 20, 20, 20};
static int mx_nz = 4;                 /* 4 (2x2 quadrants), 6 (3x2), or 8 (4x2 calibration zones) */
static volatile int mx_from = 1;      /* first layer (1-based, as in the slicer) that gets the quadrant times; earlier normal layers keep the file time. File MXFROM, "mx from N" */
static int mx_mirx, mx_miry;  /* optional manual overrides, default to GOO raster order */
static int mx_loaded, mx_from_loaded;
static volatile int mx_uv_on;        /* we switched the UV on and have not switched it off */
static volatile int mx_st;           /* 0 idle, 1 planned (waiting for the exposure), 2 running */
static int mx_k, mx_n;
static char mx_err[96];

static struct {                      /* the plan of the current layer (latch: 20 Hz thread; engine: mx_thread; handed over by mx_lock) */
    int valid, prep, layer, n, nfull, nz;
    float orig, preset;
    unsigned seq, used_seq, content;
    double dt[8];
    unsigned lit[8];
    uint8_t pwm;
    uint32_t len;
    int buf;
} mxp;

static struct {                      /* last layers for the card */
    int n;
    struct { int layer, nst, skipped; float got[8]; float total; } r[MX_LAST];
} mxl;

static uint64_t mx_raw_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC_RAW, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

static void mx_seterr(const char *m)
{
    pthread_mutex_lock(&mx_lock);
    snprintf(mx_err, sizeof mx_err, "%s", m);
    pthread_mutex_unlock(&mx_lock);
}

/* ---- capture (the app's send thread, every write to the board link while armed) ---- */
static void mx_finish_burst(void)                     /* mx_lock held */
{
    mx_inburst = 0;
    if (mx_over) {
        mx_overs++;
    } else if (mx_rl >= 200000u) {
        mx_ready = mx_idx;
        mx_ready_len = mx_rl;
        mx_ready_seq++;
    }
}

static void sgmx_capture(const void *buf, size_t n)
{
    const uint8_t *b = buf;
    if (!mx_cap || n == 0 || (pid_t)syscall(SYS_gettid) == mx_tid)
        return;
    pthread_mutex_lock(&mx_lock);
#if SG_SPI_RAW_STREAM
    if (mx_cap && n >= SPI_BURST_MIN) {
        const uint8_t *pay = b;
        size_t plen = n;
#else
    if (mx_cap && b[0] == SPI_IMG_CMD && ((n >= SPI_BURST_MIN) || (mx_inburst && n > 1))) {
        const uint8_t *pay = b + 1;
        size_t plen = n - 1;
#endif
        if (!mx_inburst) {
            mx_inburst = 1;
            mx_idx = mx_ready == 0 ? 1 : 0;
            mx_rl = 0;
            mx_over = mx_idx == mx_busy;              /* the engine is reading it: this image is dropped */
        }
        if (!mx_over) {
            if (mx_rl + plen <= MX_BUF) {
                memcpy(mx_buf[mx_idx] + mx_rl, pay, plen);
                mx_rl += (uint32_t)plen;
            } else {
                mx_over = 1;
            }
        }
        mx_last_us = now_us();
#if SG_SPI_RAW_STREAM
    } else if (mx_inburst && n == 2 && b[0] == 0xfe && (b[1] == 0x08 || b[1] == 0x00 || b[1] == 0xfd)) {
        /* 12K: only finalize on display show/reset frames (ignore interleaved 3..7 B channel-1 motor/PWM polls) */
        mx_finish_burst();
    }
#else
    } else if (mx_inburst && (b[0] == 0x4cu || b[0] == 0x29u || b[0] == 0x28u || b[0] == 0x2au || b[0] == 0x2cu)) {
        /* 16K: only finalize on display flush/show/reset frames (ignore interleaved 0xfe fan/PWM/stepper frames) */
        mx_finish_burst();
    }
#endif
    pthread_mutex_unlock(&mx_lock);
}

/* ---- the plan ---- */
static unsigned mx_stream_zone(int box, int nz)        /* card box -> stream zone (4: 2x2; 6: 3x2; 8: 4x2) */
{
    if (nz == 8) {
        unsigned col = (unsigned)box % 4u, row = (unsigned)box / 4u;
        unsigned qx = mx_mirx ? (3u - col) : col;
        unsigned qy = row ^ (unsigned)mx_miry;
        return qy * 4u + qx;
    }
    if (nz == 6) {
        unsigned col = (unsigned)box % 3u, row = (unsigned)box / 3u;
        unsigned qx = mx_mirx ? (2u - col) : col;
        unsigned qy = row ^ (unsigned)mx_miry;
        return qy * 3u + qx;
    }
    unsigned qx = ((unsigned)box & 1u) ^ (unsigned)mx_mirx, qy = ((unsigned)box >> 1) ^ (unsigned)mx_miry;
    return qy * 2u + qx;
}

static int mx_uvcode_ok(void)
{
    return dsp_sig_ok() && HW(MX_UVON) == MX_UVON_CODE && HW(DSP_PWM) == DSP_PWM_CODE;
}

static void mx_uv_off(void)
{
    dsp_uvpwm(0);                    /* the app's own 0x883a8(0, 0) = what its 0x81be4(1, 0) ends in */
    mx_uv_on = 0;
}

static int sgmx_active(void)         /* sgexpo.c: Manual Exposure is refused while this is on */
{
    return mx_on;
}

static uint64_t mx_fresh_start(uintptr_t P)           /* P+0x338 of the exposure that has just started, ms; 0 = not fresh */
{
    for (int i = 0; i < 12; i++) {
        uint64_t t = read_u64(P + E_START), now = mono_raw_ms();
        if (t && t <= now && now - t < 1500)
            return t;
        struct timespec ts = {0, 5000000};
        nanosleep(&ts, NULL);
    }
    return 0;
}

/* Pre-parse of the newest captured layer image (mx_thread, between exposures): its stream is checked and the quadrants with content found, so
 * that the plan at the start of the exposure costs nothing. Every image is used once. 1 = a prepared image is waiting. */
static int mx_prep(void)
{
    int idx;
    pthread_mutex_lock(&mx_lock);
    if (mxp.prep && mxp.seq == mx_ready_seq) {
        pthread_mutex_unlock(&mx_lock);
        return 1;
    }
    mxp.prep = 0;
    if (!mx_cap || mx_inburst || mx_ready < 0 || mx_ready_seq == mxp.used_seq) {
        pthread_mutex_unlock(&mx_lock);
        return 0;
    }
    idx = mx_ready;
    mx_busy = idx;
    mxp.seq = mx_ready_seq;
    mxp.len = mx_ready_len;
    mxp.buf = idx;
    pthread_mutex_unlock(&mx_lock);
    /* 16K streams may emit 0x00 (start state, gray 0) as byte 0 instead of 0x80 (see sglayer.c). */
    if (mxp.len > 0 && mx_buf[idx][0] == 0x00u)
        mx_buf[idx][0] = 0x80u;
    if (mxm_parse(mx_buf[idx], mxp.len, mx_off) != 0) {
        mx_busy = -1;
        mxp.used_seq = mxp.seq;
        mx_seterr("layer image is not a valid stream (file time)");
        return 0;
    }
    mxp.nz = mx_nz == 8 ? 8 : (mx_nz == 6 ? 6 : 4);
    mxp.content = mxp.nz == 8 ? mxm_content8(mx_buf[idx], mx_off)
                : mxp.nz == 6 ? mxm_content6(mx_buf[idx], mx_off)
                              : mxm_content(mx_buf[idx], mx_off);
    mxp.prep = 1;
    return 1;
}

/* The exposure of a layer has just started (P+0x30c = 1, the app's own image and UV are on): plan this NORMAL layer from the zone times and
 * take over the end of the exposure (P+0x24c) within the first few ms, long before the app's own end (the file's time). 1 = planned. */
static int mx_plan_layer(uintptr_t P)
{
    double tq[8], dtf[8];
    unsigned litf[8];
    int layer = HI(P + W_LAYER), bot = HI(P + E_BOT), trans = (int)(HW(P + E_TRANS) & 0xffff);
    float orig = HF(P + E_EXPO);
    uint64_t t0, now = mono_raw_ms();
    mxp.valid = 0;
    if (SG_READONLY)
        return 0;
    if (bot < 0 || bot > 1000 || trans < 0 || trans > 1000 || layer < bot + trans)
        return 0;                                            /* bottom / transition layer: the file's time, no message */
    if (layer + 1 < mx_from)
        return 0;                                            /* before the start layer: the file's time, no message */
    if (HW(E_MODE) != 0xffffffffu || !mx_uvcode_ok()) {
        mx_seterr("app in a different exposure mode (file time)");
        return 0;
    }
    if (!(orig >= 0 && orig < 3.6e6f)) {
        mx_seterr("exposure time not readable (file time)");
        return 0;
    }
    if (!mx_prep()) {
        if (!mx_err[0])
            mx_seterr("no new layer image captured (file time)");
        return 0;
    }
    if (mxp.nz == 8) {
        for (int i = 0; i < 8; i++)
            tq[mx_stream_zone(i, 8)] = mx_t[i];
        mxp.n = mxm_plan8(tq, mxp.content, mxp.dt, mxp.lit);
        mxp.nfull = mxm_plan8(tq, 0xffu, dtf, litf);
    } else if (mxp.nz == 6) {
        for (int i = 0; i < 6; i++)
            tq[mx_stream_zone(i, 6)] = mx_t[i];
        mxp.n = mxm_plan6(tq, mxp.content, mxp.dt, mxp.lit);
        mxp.nfull = mxm_plan6(tq, 0x3fu, dtf, litf);
    } else {
        for (int i = 0; i < 4; i++)
            tq[mx_stream_zone(i, 4)] = mx_t[i];
        mxp.n = mxm_plan(tq, mxp.content, mxp.dt, mxp.lit);
        mxp.nfull = mxm_plan(tq, 0x0fu, dtf, litf);
    }
    mxp.used_seq = mxp.seq;
    mxp.prep = 0;
    if (mxp.n == 0) {
        mx_busy = -1;
        mx_seterr("layer is empty (file time)");
        return 0;
    }
    t0 = mx_fresh_start(P);                                  /* P+0x338 of THIS exposure (the flag can be set a few ms before it) */
    now = mono_raw_ms();
    if (!t0 || now - t0 > (uint64_t)(orig * 0.5f < 400.0f ? orig * 0.5f : 400.0f)) {
        mx_busy = -1;
        mx_seterr("too late to plan this layer (file time)");
        return 0;
    }
    mxp.orig = orig;
    mxp.layer = layer;
    {                                                        /* P+SG_PO_UV is a float; the app passes the low byte of vcvt.u32.f32 */
        float pf = HF(P + SG_PO_UV);
        mxp.pwm = (uint8_t)(pf > 0 ? (pf >= 4294967040.0f ? 0xffu : (uint32_t)pf & 0xffu) : 0u);
    }
    {
        double ms = 0;
        for (int k = 0; k < mxp.n; k++)
            ms += mxp.dt[k] * 1000.0;
        ms += (mxp.n - 1) * MX_SWAP_ALLOW_MS + (mxp.n > 1 ? 1000.0 : 0);
        mxp.preset = (float)ms;
    }
    HF(P + E_EXPO) = mxp.preset;
    __sync_synchronize();
    mxp.valid = 1;
    mx_st = 1;
    mx_seterr("");
    return 1;
}

/* ---- the exposure ---- */
static void mx_sleep_until(uint64_t dead_us, uintptr_t P)
{
    for (;;) {
        uint64_t now = mx_raw_us();
        struct timespec ts = {0, 0};
        uint64_t rem;
        if (now >= dead_us || HB(P + E_FLAG) != 1)
            return;
        rem = dead_us - now;
        if (rem > 5000)
            rem = 5000;
        ts.tv_nsec = (long)(rem * 1000u);
        nanosleep(&ts, NULL);
    }
}

/* swap the masked stream onto the display board under the app's transport lock (1 retry on transient SPI error) */
static int mx_swap(const uint8_t *s, size_t n)
{
    int err = 0;
    if (SG_READONLY)
        return -1;
#if SG_SPI_RAW_STREAM
    static uint8_t pk[4096];
    dsp_lock(1);
    for (int attempt = 0; attempt < 2; attempt++) {
        err = dsp_reset_frames();
        for (size_t off = 0; off < n && !err; off += 4096) {
            size_t m = n - off < 4096 ? n - off : 4096;
            memcpy(pk, s + off, m);
            if (m < 4096)
                memset(pk + m, 0, 4096 - m);
            err |= dsp_frame(pk, sizeof pk);
        }
        if (!err)
            err |= dsp_cmd2(0x08);
        if (!err)
            break;
    }
    dsp_lock(0);
#else
    static uint8_t pk[2049], z[2048];
    dsp_lock(1);
    for (int attempt = 0; attempt < 2; attempt++) {
        err = dsp_reset_frames();
        pk[0] = 0x3c;
        for (size_t off = 0; off < n && !err; off += 2048) {
            size_t m = n - off < 2048 ? n - off : 2048;
            memcpy(pk + 1, s + off, m);
            err |= dsp_frame(pk, m + 1);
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

static void mx_record(int layer, int nst, const double got[8], uint64_t ref_us, int ok)
{
    unsigned q;
    int nz = mxp.nz == 8 ? 8 : (mxp.nz == 6 ? 6 : 4);
    pthread_mutex_lock(&mx_lock);
    if (mxl.n == MX_LAST) {
        memmove(mxl.r, mxl.r + 1, sizeof mxl.r[0] * (MX_LAST - 1));
        mxl.n--;
    }
    mxl.r[mxl.n].layer = layer;
    mxl.r[mxl.n].nst = ok ? nst : 0;
    mxl.r[mxl.n].skipped = ok ? mxp.nfull - mxp.n : 0;
    for (int i = 0; i < 8; i++)
        mxl.r[mxl.n].got[i] = -1.0f;
    for (int i = 0; i < nz; i++) {
        q = mx_stream_zone(i, nz);
        mxl.r[mxl.n].got[i] = !ok ? -2.0f : (mxp.content >> q & 1) ? (float)got[q] : -1.0f;   /* -1 = empty zone, -2 = layer not done */
    }
    mxl.r[mxl.n].total = (float)((mx_raw_us() - ref_us) / 1e6);
    mxl.n++;
    pthread_mutex_unlock(&mx_lock);
}

static void mx_abort(uintptr_t P, const char *why)
{
    mx_uv_off();
    if (HB(P + E_FLAG) == 1)
        HF(P + E_EXPO) = 0.0f;       /* the app ends the exposure (and sends 28) at its next pass */
    mx_seterr(why);
}

static void mx_plan_done(void)             /* the plan of this layer is used up (or dropped): the image buffer is free again */
{
    mxp.valid = 0;
    mx_busy = -1;
    mx_st = 0;
}

static void mx_stopped(uintptr_t P, int layer, int nst, const double got[8], uint64_t ref_us, const char *why)
{
    mx_abort(P, why);
    mx_record(layer, nst, got, ref_us, 0);
    mx_plan_done();
}

/* an exposure of a planned layer has started (P+0x30c = 1) */
static void mx_run(uintptr_t P)
{
    int layer = HI(P + W_LAYER), n = mxp.n, nz = mxp.nz == 8 ? 8 : (mxp.nz == 6 ? 6 : 4), k, duty1 = -1;
    double got[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t ref_ms, ref_us, t_on, dead;
    if (SG_READONLY) {
        mx_plan_done();
        return;
    }
    if (mxp.layer != layer || HF(P + E_EXPO) != mxp.preset) {     /* cannot happen right after mx_plan_layer */
        mx_seterr("the exposure time was changed under us (file time)");
        HF(P + E_EXPO) = mxp.orig;
        mx_plan_done();
        return;
    }
    mx_st = 2;
    mx_k = 0;
    mx_n = n;
    ref_ms = mx_fresh_start(P);
    if (!ref_ms) {
        mx_stopped(P, layer, 0, got, mx_raw_us(), "exposure start time not fresh (UV off)");
        return;
    }
    ref_us = ref_ms * 1000u;
    t_on = ref_us;                    /* the app switched the UV on just before it set P+0x338 */
    dead = t_on + (uint64_t)(mxp.dt[0] * 1e6);
    if (n == 1) {                     /* one stage = the app's own exposure with the common time (preset = that time) */
        for (int q = 0; q < nz; q++)
            got[q] = mxp.dt[0];
        goto done;
    }
    mx_uv_on = 1;
    duty1 = dsp_uv_duty_now();
    for (k = 0; k < n; k++) {
        size_t olen = 0;
        double s;
        if (k + 1 < n)
            olen = nz == 8 ? mxm_build8(mx_buf[mxp.buf], mxp.len, mx_off, mxp.lit[k + 1], mx_out)
                 : nz == 6 ? mxm_build6(mx_buf[mxp.buf], mxp.len, mx_off, mxp.lit[k + 1], mx_out)
                           : mxm_build(mx_buf[mxp.buf], mxp.len, mx_off, mxp.lit[k + 1], mx_out);
        mx_k = k + 1;
        mx_sleep_until(dead, P);
        if (HB(P + E_FLAG) != 1) {
            mx_stopped(P, layer, k + 1, got, ref_us, "stopped (print paused / stopped, UV off)");
            return;
        }
        mx_uv_off();
        s = (double)(mx_raw_us() - t_on) / 1e6;
        for (int q = 0; q < nz; q++)
            if (mxp.lit[k] >> q & 1)
                got[q] += s;
        if (k + 1 == n)
            break;
        if (mx_swap(mx_out, olen)) {
            char amsg[96], araw[104];
            mx_stopped(P, layer, k + 1, got, ref_us, "writing to the display board failed (UV off, pause requested)");
            snprintf(amsg, sizeof amsg, "Multi Exposure LCD swap failed on layer %d — UV off, pause requested", layer + 1);
            snprintf(araw, sizeof araw, "mx_swap_fail L%d stage=%d/%d (len=%u)", layer + 1, k + 2, n, (unsigned)olen);
            alert_add(6, "mx", amsg, araw);
            sg_sdcp_action("pause", layer + 1, "mx_swap_fail");
            return;
        }
        if (HB(P + E_FLAG) != 1) {
            mx_stopped(P, layer, k + 1, got, ref_us, "stopped during a swap (UV off)");
            return;
        }
        ((void (*)(int, int))(uintptr_t)MX_UVON)(2, mxp.pwm);
        t_on = mx_raw_us();
        mx_uv_on = 1;
        dead = t_on + (uint64_t)(mxp.dt[k + 1] * 1e6);
        if (duty1 > 0 && dsp_uv_duty_now() != duty1) {
            mx_stopped(P, layer, k + 2, got, ref_us, "UV level differs after a swap (UV off)");
            return;
        }
        if (k + 2 == n)               /* last stage: the app's end of exposure = our deadline + margin; we switch the UV off at the deadline */
            HF(P + E_EXPO) = (float)((double)(dead - ref_us) / 1000.0 + MX_MARGIN_MS);
    }
done:
    for (int i = 0; i < 300 && HB(P + E_FLAG) == 1; i++) {      /* the app ends the exposure itself */
        struct timespec ts = {0, 10000000};
        nanosleep(&ts, NULL);
        if (i == 250)
            HF(P + E_EXPO) = 0.0f;
    }
    mx_record(layer, n, got, ref_us, 1);
    mx_uv_off();
    mx_plan_done();
}

static void mx_restore_rp(void)
{
    if (!mx_prev_rp[0])
        return;
    pthread_mutex_lock(&elock);
    if (!rp.name[0]) {
        snprintf(rp.name, sizeof rp.name, "%s", mx_prev_rp);
        rp_load();
    }
    pthread_mutex_unlock(&elock);
    mx_prev_rp[0] = 0;
}

static void mx_auto_off(void)
{
    mx_on = 0;
    pthread_mutex_lock(&mx_lock);
    mxp.valid = mxp.prep = 0;
    mx_busy = -1;
    mxp.used_seq = 0;
    pthread_mutex_unlock(&mx_lock);
    mx_st = 0;
    mx_restore_rp();
}

static volatile unsigned mx_hb, mx_exps, mx_planned;     /* diagnostics: thread loops, exposures seen, layers planned */

/* ---- screen-only dry run: <csvdir>/DRYRUN present = no UV during this job ---- */
#define DRY_FILE "DRYRUN"
static volatile int dry_on;
static volatile unsigned dry_cuts;

static void dry_path(char *path, size_t n)
{
    snprintf(path, n, "%s/" DRY_FILE, sg_csvdir);
}

static void dry_poll(void)
{
    char path[160];
    dry_path(path, sizeof path);
    dry_on = access(path, F_OK) == 0;
}

static void dry_clear(void)
{
    char path[160];
    dry_path(path, sizeof path);
    unlink(path);
    dry_on = 0;
}

static void dry_cut(void)                /* UV lit during an exposure: switch it off (the app's own pwm_set(UV, 0)) */
{
    if (SG_READONLY)
        return;
    if (dsp_uv_duty_now() > 0) {
        dsp_uvpwm(0);
        dry_cuts++;
    }
}

static void sgmx_dry_cmd(const char *c, char *res, size_t len)
{
    char path[160];
#ifdef SG_RELEASE_BUILD
    (void)c;
    (void)path;
    snprintf(res, len, "error: not available in release build");
    return;
#else
    while (*c == ' ')
        c++;
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only mode");
        return;
    }
    dry_path(path, sizeof path);
    if (c[0] == '1' && (c[1] == '\0' || c[1] == ' ' || c[1] == '\n' || c[1] == '\r')) {
        int fd;
        mkdir(sg_csvdir, 0755);
        fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
            snprintf(res, len, "error: dryrun open failed");
            return;
        }
        close(fd);
        dry_cuts = 0;
        dry_on = 1;
        snprintf(res, len, "dryrun on");
    } else if (c[0] == '0' && (c[1] == '\0' || c[1] == ' ' || c[1] == '\n' || c[1] == '\r')) {
        dry_clear();
        snprintf(res, len, "dryrun off");
    } else {
        snprintf(res, len, "error: usage: dryrun 0|1");
    }
#endif
}

static void *mx_thread(void *arg)
{
    int seen = 0, idle = 0, in = 0, act_seen = 0, done_n = 0, dry_tick = 0, dry_seen = 0, dry_idle = 0;
    (void)arg;
    mx_tid = (pid_t)syscall(SYS_gettid);
    for (;;) {
        uintptr_t P = HW(W_PPTR);
        int pok = P && !(P & 3);
        struct timespec ts = {0, mx_on ? 10000000 : 100000000};
        mx_hb++;
        if (!dry_on || ++dry_tick >= 50) {
            dry_tick = 0;
            dry_poll();
        }
        if (dry_on && pok) {
            ts.tv_nsec = 2000000;
            dry_seen = 1;
            dry_idle = 0;
            if (HB(P + E_FLAG) == 1)
                dry_cut();
        } else if (dry_seen && !pok && ++dry_idle >= 50) {     /* 5 s without a job (100 ms loop): the switch ends with the job */
            dry_clear();
            dry_seen = dry_idle = 0;
        }
        if (!P || (P & 3)) {
            if (mx_uv_on)
                mx_uv_off();
            if (seen && ++idle >= 50) {      /* 0.5 s without a job: the switch ends with the job and restores Resin Profile */
                mx_auto_off();
                seen = act_seen = 0;
            }
            in = 0;
        } else {
            int flag = HB(P + E_FLAG);
            idle = 0;
            if (mx_on || mx_uv_on)
                seen = 1;
            /* the app keeps its print structure after a job until the finished screen is dismissed: the job also ends when the logger
             * session has ended (s_active 0) for 0.5 s after it had been active in this job */
            if (s_active)
                act_seen = 1;
            if (mx_on && act_seen && !s_active && !flag) {
                if (++done_n >= 50) {
                    mx_auto_off();
                    seen = act_seen = done_n = 0;
                }
            } else {
                done_n = 0;
            }
            if (flag == 1 && !in) {
                in = 1;
                mx_exps++;
                if (mx_on && mx_avail && mx_plan_layer(P)) {
                    mx_planned++;
                    mx_run(P);
                }
            } else if (flag != 1) {
                in = 0;
                if (mx_uv_on)
                    mx_uv_off();
                if (mx_on && mx_cap)
                    mx_prep();                /* the image of the next layer is checked while the printer lifts */
            }
        }
        nanosleep(&ts, NULL);
    }
    return NULL;
}

/* ---- settings, commands, writer tick, json ---- */
static void mx_save(void)
{
    char path[160];
    FILE *f;
    snprintf(path, sizeof path, "%s/" MX_FILE, sg_csvdir);
    if ((f = fopen(path, "w"))) {
        if (mx_nz == 8)
            fprintf(f, "%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %d %d\n",
                    mx_t[0], mx_t[1], mx_t[2], mx_t[3], mx_t[4], mx_t[5], mx_t[6], mx_t[7], mx_mirx, mx_miry);
        else if (mx_nz == 6)
            fprintf(f, "%.3f %.3f %.3f %.3f %.3f %.3f %d %d\n", mx_t[0], mx_t[1], mx_t[2], mx_t[3], mx_t[4], mx_t[5], mx_mirx, mx_miry);
        else
            fprintf(f, "%.3f %.3f %.3f %.3f %d %d\n", mx_t[0], mx_t[1], mx_t[2], mx_t[3], mx_mirx, mx_miry);
        fclose(f);
    }
}

static void mx_load(void)
{
    char path[160], buf[160];
    double v[10];
    int n;
    snprintf(path, sizeof path, "%s/" MX_FILE, sg_csvdir);
    if (read_small(path, buf, sizeof buf) > 0 && ((n = parse_nums(buf, v, 10)) == 10 || n == 8 || n == 6)) {
        int nz = n == 10 ? 8 : (n == 8 ? 6 : 4), good = 1;
        for (int i = 0; i < nz; i++)
            good &= v[i] >= 0.1;
        if (good) {
            for (int i = 0; i < nz; i++)
                mx_t[i] = v[i];
            mx_nz = nz;
            mx_mirx = v[nz] != 0;
            mx_miry = v[nz + 1] != 0;
        }
    }
}

static void mx_from_save(void)
{
    char path[160];
    FILE *f;
    snprintf(path, sizeof path, "%s/MXFROM", sg_csvdir);
    if ((f = fopen(path, "w"))) {
        fprintf(f, "%d\n", mx_from);
        fclose(f);
    }
}

static void mx_from_load(void)
{
    char path[160], buf[32];
    double v[1];
    snprintf(path, sizeof path, "%s/MXFROM", sg_csvdir);
    if (read_small(path, buf, sizeof buf) > 0 && parse_nums(buf, v, 1) == 1 && v[0] >= 1 && v[0] <= 99999 && v[0] == (double)(int)v[0])
        mx_from = (int)v[0];
}

static void sgmx_init(void)
{
    if (!in_chitu || !w_ok || access("/customer/mod/sgmx_disable", F_OK) == 0 || !e_ok || !mx_uvcode_ok())
        return;
    mx_avail = 1;                    /* the thread and the settings come with sgmx_tick, once per process (the app daemonizes: a thread made here would not survive the fork) */
}

/* Auto-arm Multi Exposure when reprinting a CFW Calibration Studio .goo file (from touchscreen or WebGUI Files). */
static void sgmx_on_print_file(const char *path)
{
    uint8_t hdr[0x44];
    double t[8];
    int nz = 0, fd;
    ssize_t r;
    if (!mx_avail || SG_READONLY || mx_on || !path || !path[0] || !has_suffix(path, ".goo"))
        return;
    if (spi_fd < 0 || dsp_sqrun || dsp_on)
        return;
    fd = real_open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    r = real_read(fd, hdr, sizeof hdr);
    real_close(fd);
    if (r < (ssize_t)sizeof hdr || !mxm_parse_goo_mx(hdr, (size_t)r, &nz, t))
        return;
    pthread_mutex_lock(&mx_lock);
    for (int i = 0; i < nz; i++)
        mx_t[i] = t[i];
    mx_nz = nz;
    /* CFWMX times follow the printed labels even if MULTIEXPO saved a manual flip. */
    mx_mirx = mx_miry = 0;
    mx_from = 1;
    mx_loaded = 1;
    mx_from_loaded = 1;
    mx_err[0] = 0;
    pthread_mutex_unlock(&mx_lock);
    pthread_mutex_lock(&elock);
    eset.bon = eset.non = 0;
    if (rp.name[0]) {
        snprintf(mx_prev_rp, sizeof mx_prev_rp, "%s", rp.name);
        rp.name[0] = 0;
        rp.n = 0;
        rp.rowi = -1;
    }
    pthread_mutex_unlock(&elock);
    mx_on = 1;
}

static void sgmx_cmd(const char *c, char *res, size_t len)
{
    if (!mx_avail) {
        snprintf(res, len, "error: Multi Exposure is not available (not the AA variant, disabled, or the library is not loaded yet)");
        return;
    }
    if (strncmp(c, "off", 3) == 0) {
        mx_on = 0;
        mx_restore_rp();
        return;
    }
    if (strncmp(c, "on", 2) == 0) {
        if (SG_READONLY) {
            snprintf(res, len, "error: read-only test build");
            return;
        }
        if (eset.bon || eset.non) {
            snprintf(res, len, "error: Manual Exposure is on: switch it off first");
            return;
        }
        if (spi_fd < 0 || dsp_sqrun || dsp_on) {
            snprintf(res, len, "error: no board link (or a display test is running)");
            return;
        }
        pthread_mutex_lock(&elock);
        if (rp.name[0]) {
            snprintf(mx_prev_rp, sizeof mx_prev_rp, "%s", rp.name);
            rp.name[0] = 0;
            rp.n = 0;
            rp.rowi = -1;
        }
        pthread_mutex_unlock(&elock);
        mx_seterr("");
        mx_on = 1;
        return;
    }
    if (strncmp(c, "from ", 5) == 0) {
        double v[1];
        if (parse_nums(c + 5, v, 1) != 1 || !(v[0] >= 1 && v[0] <= 99999) || v[0] != (double)(int)v[0]) {
            snprintf(res, len, "error: bad mx from command (layer 1-99999)");
            return;
        }
        mx_from = (int)v[0];
        mx_from_loaded = 1;
        mx_from_save();
        return;
    }
    if (strncmp(c, "set ", 4) == 0) {
        double v[6];
        if (parse_nums(c + 4, v, 6) != 6 || (v[4] != 0 && v[4] != 1) || (v[5] != 0 && v[5] != 1)) {
            snprintf(res, len, "error: bad mx set command (T1 T2 T3 T4 MIRX MIRY)");
            return;
        }
/* Multi Exposure per-zone time bounds (s): upper cap matches sgexpo.c E_MAXMS (60 s). */
#define MX_MIN_S  0.1
#define MX_MAX_S  60.0

        for (int i = 0; i < 4; i++)
            if (!(v[i] >= MX_MIN_S && v[i] <= MX_MAX_S)) {
                snprintf(res, len, "error: each quadrant time must be 0.1-60 s");
                return;
            }
        for (int i = 0; i < 4; i++)
            mx_t[i] = v[i];
        mx_nz = 4;
        mx_mirx = (int)v[4];
        mx_miry = (int)v[5];
        mx_loaded = 1;
        mx_save();
        return;
    }
    if (strncmp(c, "set6 ", 5) == 0) {
        double v[8];
        if (parse_nums(c + 5, v, 8) != 8 || (v[6] != 0 && v[6] != 1) || (v[7] != 0 && v[7] != 1)) {
            snprintf(res, len, "error: bad mx set6 command (T1..T6 MIRX MIRY)");
            return;
        }
        for (int i = 0; i < 6; i++)
            if (!(v[i] >= MX_MIN_S && v[i] <= MX_MAX_S)) {
                snprintf(res, len, "error: each zone time must be 0.1-60 s");
                return;
            }
        for (int i = 0; i < 6; i++)
            mx_t[i] = v[i];
        mx_nz = 6;
        mx_mirx = (int)v[6];
        mx_miry = (int)v[7];
        mx_loaded = 1;
        mx_save();
        return;
    }
    if (strncmp(c, "set8 ", 5) == 0) {
        double v[10];
        if (parse_nums(c + 5, v, 10) != 10 || (v[8] != 0 && v[8] != 1) || (v[9] != 0 && v[9] != 1)) {
            snprintf(res, len, "error: bad mx set8 command (T1..T8 MIRX MIRY)");
            return;
        }
        for (int i = 0; i < 8; i++)
            if (!(v[i] >= MX_MIN_S && v[i] <= MX_MAX_S)) {
                snprintf(res, len, "error: each zone time must be 0.1-60 s");
                return;
            }
        for (int i = 0; i < 8; i++)
            mx_t[i] = v[i];
        mx_nz = 8;
        mx_mirx = (int)v[8];
        mx_miry = (int)v[9];
        mx_loaded = 1;
        mx_save();
        return;
    }
    snprintf(res, len, "error: bad mx command");
}

/* writer thread, every 0.5 s: buffers follow the switch; a burst that ended without a following frame is finished here */
static void sgmx_tick(void)
{
    static volatile pid_t mx_pid;
    pid_t me = getpid();
    if (!mx_avail)
        return;
    if ((!mx_loaded || !mx_from_loaded) && csvdir_ready()) {
        if (!mx_loaded) {
            mx_load();
            mx_loaded = 1;
        }
        if (!mx_from_loaded) {
            mx_from_load();
            mx_from_loaded = 1;
        }
    }
    if (mx_pid != me) {
        pthread_t th;
        pthread_attr_t at;
        mx_pid = me;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 128 * 1024);
        if (pthread_create(&th, &at, mx_thread, NULL) != 0)
            mx_avail = 0;
        pthread_attr_destroy(&at);
    }
    if (mx_on && !mx_cap) {
        uint8_t *a = malloc(MX_BUF), *b = malloc(MX_BUF), *o = malloc(MX_BUF + (size_t)MXM_HALFROWS * 4u);
        uint32_t *off = malloc(sizeof(uint32_t) * (MXM_HALFROWS + 1));
        if (a && b && o && off) {
            pthread_mutex_lock(&mx_lock);
            mx_buf[0] = a;
            mx_buf[1] = b;
            mx_out = o;
            mx_off = off;
            mx_inburst = 0;
            mx_ready = mx_busy = -1;
            mxp.valid = 0;
            mxp.used_seq = 0;
            mx_ready_seq = 0;
            mx_cap = 1;
            pthread_mutex_unlock(&mx_lock);
        } else {
            free(a);
            free(b);
            free(o);
            free(off);
            mx_on = 0;
            mx_seterr("not enough memory for the image buffers");
        }
    } else if (!mx_on && mx_cap && mx_st == 0) {
        pthread_mutex_lock(&mx_lock);
        mx_cap = 0;
        mx_inburst = 0;
        mxp.valid = 0;
        free(mx_buf[0]);
        free(mx_buf[1]);
        free(mx_out);
        free(mx_off);
        mx_buf[0] = mx_buf[1] = mx_out = NULL;
        mx_off = NULL;
        pthread_mutex_unlock(&mx_lock);
    }
    pthread_mutex_lock(&mx_lock);
    if (mx_cap && mx_inburst && now_us() - mx_last_us > 100000u)
        mx_finish_burst();
    pthread_mutex_unlock(&mx_lock);
}

static int sgmx_json(char *buf, size_t len)
{
    int n;
#ifdef SG_RELEASE_BUILD
    int dry_ui = 0;
#else
    int dry_ui = 1;
#endif
    if (!mx_avail)
        return 0;
    pthread_mutex_lock(&mx_lock);
    n = snprintf(buf, len, ",\"mx\":{\"on\":%d,\"nz\":%d,\"t\":[%.3f,%.3f,%.3f,%.3f],\"t6\":[%.3f,%.3f,%.3f,%.3f,%.3f,%.3f],\"t8\":[%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f],\"mirx\":%d,\"miry\":%d,\"from\":%d,\"st\":%d,\"k\":%d,\"n\":%d,\"cap\":%u,\"over\":%u,"
                 "\"err\":\"%s\",\"pl\":[%d,%d,%d,%.0f,%u],\"hb\":[%u,%u,%u],\"dry\":[%d,%u],\"dry_ui\":%d,\"layers\":[",
                 mx_on ? 1 : 0, mx_nz, mx_t[0], mx_t[1], mx_t[2], mx_t[3],
                 mx_t[0], mx_t[1], mx_t[2], mx_t[3], mx_t[4], mx_t[5],
                 mx_t[0], mx_t[1], mx_t[2], mx_t[3], mx_t[4], mx_t[5], mx_t[6], mx_t[7],
                 mx_mirx, mx_miry, mx_from, mx_st, mx_k, mx_n, mx_ready_seq, mx_overs, mx_err,
                 mxp.valid, mxp.layer, mxp.n, mxp.preset, mxp.content, mx_hb, mx_exps, mx_planned, dry_on ? 1 : 0, dry_cuts, dry_ui);
    for (int i = mxl.n - 1; i >= 0 && n < (int)len; i--)
        n += snprintf(buf + n, len - (size_t)n, "%s[%d,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f]", i == mxl.n - 1 ? "" : ",", mxl.r[i].layer, mxl.r[i].nst,
                      mxl.r[i].skipped, mxl.r[i].got[0], mxl.r[i].got[1], mxl.r[i].got[2], mxl.r[i].got[3], mxl.r[i].total);
    pthread_mutex_unlock(&mx_lock);
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "]}");
    return n;
}
