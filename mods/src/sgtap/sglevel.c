/*
 * sglevel.c - Guided 4-Corner Bed Leveling Probe, Low-Force 4-Paper Check & 2 Hz No-UV LCD Target Blink.
 * #included by sgtap.c after sgdisp.c; ticked at 20 Hz from sgwait.c's wait thread (sglevel_idle / sglevel_step).
 *
 * Commands (sgwebd /api/cmd -> sgweb.c):
 *   "lvlprobe center [FORCE_G [LIFT_MM]]"  probe center puck (default 150 g, range 100..600 g) -> learns Z_center, lifts to LIFT_MM (40..100, default 100)
 *   "lvlprobe corner <0..3> [FORCE_G [LIFT_MM]]"  probe corner 0=FL, 1=FR, 2=BL, 3=BR (fast approach to Z_center+8 mm), lifts to LIFT_MM
 *   "lvlprobe paper [FORCE_G]"           Low-Force 4-Paper Check: probe to first contact and STAY at contact for paper check / micro-jog
 *   "lvlprobe jog <DELTA_MM>"            safe micro-jog (-0.10..+0.10 mm @ 0.20 mm/s) that works below Z=0 at contact
 *   "lvlprobe stop"                      immediate SG_Z_STOP and abort active probe
 *   "lvlprobe clear"                     clear current session readings
 *   "lvlprobe save"                      persist current 5-point readings to <csvdir>/LEVEL_CAL.txt
 *   "lvlblink 0"                         stop 2 Hz no-UV LCD target blinking and clear LCD
 *   "lvlblink 1 [SPOT]"                  start/update 2 Hz no-UV 5-spot LCD blink (SPOT 0=Center, 1=FL, 2=FR, 3=BL, 4=BR, -1=all equal)
 *
 * Safety:
 *   - Reuses verified sgheat.c / sgvat.c / sgdisp.c primitives (no new sgaddr.h patch points).
 *   - LCD blink runs strictly at UV = 0% and fan OFF; auto-stops on print start, lcdoff, or 15 min timeout.
 *   - Probe uses instant SG_Z_STOP at FORCE_G (2 ticks) or single-tick spike >= FORCE_G + 350 g (capped at 800 g).
 *   - Kill switch: /customer/mod/sglevel_disable
 *
 * Data: live.json "lvl": {...}
 */

#define LVL_FILE          "LEVEL_CAL.txt"
#define LVL_DEF_FORCE_G   150.0
#define LVL_MIN_FORCE_G   100.0
#define LVL_MAX_FORCE_G   600.0
#define LVL_HARD_CAP_G    800.0
#define LVL_FAST_SPD      7.0f    /* fast free-air approach down to +8..15 mm above contact */
#define LVL_SLOW_SPD      3.0f    /* calm final-centimeter approach before gentle probe */
#define LVL_PROBE_SPD     0.15f   /* gentle final approach (~7.5 um/tick, repeatable peak below spring preload) */
#define LVL_LIFT_SPD      7.0f    /* fast return lift back to clearance height */
#define LVL_TARE_TICKS    10      /* 0.5 s tare in air at 20 Hz */
#define LVL_HOLD_TICKS    5       /* 0.25 s settle hold after SG_Z_STOP */
#define LVL_STALE_TICKS   (SG_GAUGE_CS1237 ? 10 : 20) /* 0.5 s (40 Hz) / 1.0 s (5 Hz) without fresh force -> abort probe */
#define LVL_LIFT_DEF_MM   100.0   /* default clearance height after corner/center probe so hand can move puck */
#define LVL_LIFT_MIN_MM   40.0
#define LVL_LIFT_MAX_MM   100.0
#define LVL_LIFT_CLEAR_MM 30.0    /* the lift always ends at least this far above the contact point */
#define LVL_BLINK_MAX_MS  900000ull /* 15 min safety timeout for no-UV LCD blink */

enum {
    LVL_IDLE = 0,
    LVL_TARE = 1,
    LVL_FAST = 2,
    LVL_PROBE = 3,
    LVL_HOLD = 4,
    LVL_LIFT = 5,
    LVL_SLOW = 6
};

enum {
    LVL_M_NONE = 0,
    LVL_M_CENTER = 1,
    LVL_M_FL = 2,
    LVL_M_FR = 3,
    LVL_M_BL = 4,
    LVL_M_BR = 5,
    LVL_M_PAPER = 6
};

static int lvl_ok;
static int lvl_cfg_loaded;
static pthread_mutex_t lvl_lock = PTHREAD_MUTEX_INITIALIZER;

static struct {
    int st;
    int mode;
    int ticks;
    int hit_ticks;
    int stale_ticks;
    uint64_t stage_ms;
    uint64_t fast_min_ms;
    uint32_t trig0;
    uint32_t idle0;
    double force_g;
    double lift_mm;
    double z_base;
    double z_start;
    double z_fast;
    double z_slow;
    double z_now;
    double z_hit;
    double z_ret;
    double g_now;
    double g_tare;
    double g_tare_sum;
    int g_tare_n;
    double g_hit;
    /* Current session 5-point readings */
    int has_c;
    double z_c;
    int has_k[4];        /* 0=FL, 1=FR, 2=BL, 3=BR */
    double z_k[4];
    /* Last saved calibration (loaded from LEVEL_CAL.txt) */
    int saved_ok;
    long saved_ts;
    double saved_c;
    double saved_k[4];
    double saved_fg;
    char msg[128];
    char err[128];
} lvl;

/* 2 Hz no-UV LCD target blink state */
static volatile int lvl_blink_on;
static volatile int lvl_blink_abort;
static volatile int lvl_blink_spot = 0;   /* 0=Center, 1=FL, 2=FR, 3=BL, 4=BR, -1=all equal */
static volatile int lvl_blink_dirty;
#ifdef SGTAP_AA
static uint64_t lvl_blink_t0_ms;
#endif

static const char *lvl_mode_name(int m)
{
    switch (m) {
    case LVL_M_CENTER: return "center";
    case LVL_M_FL:     return "fl";
    case LVL_M_FR:     return "fr";
    case LVL_M_BL:     return "bl";
    case LVL_M_BR:     return "br";
    case LVL_M_PAPER:  return "paper";
    default:           return "idle";
    }
}

/* Z target of the lift after a probe that ended at z_from; never below z_from */
static double lvl_lift_target(double z_from)
{
    double z_up = lvl.lift_mm;
    if (z_up < z_from + LVL_LIFT_CLEAR_MM)
        z_up = z_from + LVL_LIFT_CLEAR_MM;
    if (z_up > SG_Z_MAX_MM - 10.0)
        z_up = SG_Z_MAX_MM - 10.0;
    return z_up > z_from ? z_up : z_from;
}

static void lvl_load_saved(void)
{
    char p[160], buf[256];
    if (!sg_csvdir[0])
        return;
    snprintf(p, sizeof p, "%s/%s", sg_csvdir, LVL_FILE);
    if (read_small(p, buf, sizeof buf) <= 0)
        return;
    if (strncmp(buf, "#sglvl 1 ", 9) != 0)
        return;
    double v[8];
    if (parse_nums(buf + 9, v, 7) < 7)
        return;
    pthread_mutex_lock(&lvl_lock);
    lvl.saved_ok = 1;
    lvl.saved_ts = (long)v[0];
    lvl.saved_c = v[1];
    lvl.saved_k[0] = v[2];
    lvl.saved_k[1] = v[3];
    lvl.saved_k[2] = v[4];
    lvl.saved_k[3] = v[5];
    lvl.saved_fg = v[6];
    pthread_mutex_unlock(&lvl_lock);
}

static int lvl_save_file(void)
{
    char p[160], buf[256];
    if (!sg_csvdir[0])
        return -1;
    pthread_mutex_lock(&lvl_lock);
    if (!lvl.has_k[0] || !lvl.has_k[1] || !lvl.has_k[2] || !lvl.has_k[3]) {
        pthread_mutex_unlock(&lvl_lock);
        return -1;
    }
    long ts = (long)time(NULL);
    double zc = lvl.has_c ? lvl.z_c : (lvl.z_k[0] + lvl.z_k[1] + lvl.z_k[2] + lvl.z_k[3]) * 0.25;
    double k0 = lvl.z_k[0], k1 = lvl.z_k[1], k2 = lvl.z_k[2], k3 = lvl.z_k[3];
    double fg = lvl.force_g > 0 ? lvl.force_g : LVL_DEF_FORCE_G;
    lvl.saved_ok = 1;
    lvl.saved_ts = ts;
    lvl.saved_c = zc;
    lvl.saved_k[0] = k0;
    lvl.saved_k[1] = k1;
    lvl.saved_k[2] = k2;
    lvl.saved_k[3] = k3;
    lvl.saved_fg = fg;
    pthread_mutex_unlock(&lvl_lock);
    snprintf(p, sizeof p, "%s/%s", sg_csvdir, LVL_FILE);
    int n = snprintf(buf, sizeof buf, "#sglvl 1 %ld %.4f %.4f %.4f %.4f %.4f %.0f\n",
                     ts, zc, k0, k1, k2, k3, fg);
    return write_small(p, buf, n) ? 0 : -2;
}

static void sglevel_init(void)
{
    if (lvl_ok)
        return;
    if (access("/customer/mod/sglevel_disable", F_OK) == 0)
        return;
    if (!vat_ok || !h_ok)
        return;
    pthread_mutex_lock(&lvl_lock);
    memset(&lvl, 0, sizeof lvl);
    lvl.force_g = LVL_DEF_FORCE_G;
    lvl.lift_mm = LVL_LIFT_DEF_MM;
    pthread_mutex_unlock(&lvl_lock);
    lvl_ok = 1;
}

static void sglevel_blink_stop(void)
{
    if (!lvl_blink_on)
        return;
    lvl_blink_abort = 1;
}

static void sglevel_abort(const char *reason)
{
    if (!lvl_busy && lvl.st == LVL_IDLE)
        return;
    if (!SG_READONLY && h_ok)
        ((void (*)(int))(uintptr_t)Z_STOP)(0);
    pthread_mutex_lock(&lvl_lock);
    lvl.st = LVL_IDLE;
    lvl.mode = LVL_M_NONE;
    lvl_busy = 0;
    snprintf(lvl.err, sizeof lvl.err, "%s", reason ? reason : "Stopped");
    snprintf(lvl.msg, sizeof lvl.msg, "%s", reason ? reason : "Stopped");
    pthread_mutex_unlock(&lvl_lock);
}

#ifdef SGTAP_AA
static double lvl_sqrt(double x)
{
    if (x <= 0.0)
        return 0.0;
    double r = x > 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 12; i++)
        r = 0.5 * (r + x / r);
    return r;
}

/* Generate an RLE stream with an open/bright (0xfc) LCD background and dark (0x80) puck targets
 * (like a reflective watch LCD — much higher contrast without UV).
 * active_spot: 0=Center, 1=FL, 2=FR, 3=BL, 4=BR, -1=all equal.
 * fill_active: 1 = active spot filled dark Ø24 mm disc (with Ø5 mm bright center dot), 0 = thin outline only. */
static size_t lvl_blink_gen(uint8_t *buf, int active_spot, int fill_active)
{
    const double mm_w = (double)SG_LCD_MM_W;
    const double mm_h = (double)SG_LCD_MM_H;
    const double px_per_mm_x = (double)SG_LCD_W / mm_w;
    const double px_per_mm_y = (double)SG_LCD_H / mm_h;
    /* Physical coordinates in mm: x=0 Left .. mm_w Right, y=0 Back .. mm_h Front */
    const double ins_x = mm_w * 0.14; /* ~22-30 mm inset from left/right edge */
    const double ins_y = mm_h * 0.22; /* ~17-27 mm inset from back/front edge */
    const double cx_mm[5] = { mm_w * 0.5, ins_x,        mm_w - ins_x, ins_x, mm_w - ins_x };
    const double cy_mm[5] = { mm_h * 0.5, mm_h - ins_y, mm_h - ins_y, ins_y, ins_y        };
    /* Outer puck radius 12.2 mm (Ø24.4 mm); filled dark disc with Ø5 mm bright center dot when active */
    const double r_out = 12.2, r_in_dim = 10.6, r_dot = 2.5;
    size_t off = 0;

    /* Pre-encode one all-open (0xfc) half-row so empty rows are copied in O(1) */
    uint8_t open_half[MXM_BLACKLEN + 8u];
    t6_enc_t oe = {open_half, 0, 0, 0};
    t6_push(&oe, 0xfc, MXM_HALFPX);
    if (oe.run)
        oe.n += mxm_emit_run(oe.o + oe.n, oe.cur, oe.run);
    size_t open_len = oe.n;

    for (unsigned y = 0; y < SG_LCD_H; y++) {
#if SG_SPI_RAW_STREAM
        /* 12K / M5U physical LCD is rotated 180 deg relative to stream (x, y) */
        double py_mm = (double)(SG_LCD_H - 1u - y) / px_per_mm_y;
#else
        double py_mm = (double)y / px_per_mm_y;
#endif
        /* Precompute dark (0x80) x-intervals in STREAM pixels for this row */
        unsigned seg_a[16], seg_b[16];
        int nseg = 0;
        for (int s = 0; s < 5; s++) {
            double dy = py_mm - cy_mm[s];
            double dy2 = dy * dy;
            if (dy2 >= r_out * r_out)
                continue;
            int is_fill = (fill_active && active_spot == s);
            double rin = is_fill ? r_dot : r_in_dim;
            double dx_out = lvl_sqrt(r_out * r_out - dy2);
            double x_lo = cx_mm[s] - dx_out;
            double x_hi = cx_mm[s] + dx_out;
            double spans[2][2];
            int nsp = 0;
            if (dy2 < rin * rin) {
                double dx_in = lvl_sqrt(rin * rin - dy2);
                spans[nsp][0] = x_lo;
                spans[nsp][1] = cx_mm[s] - dx_in;
                nsp++;
                spans[nsp][0] = cx_mm[s] + dx_in;
                spans[nsp][1] = x_hi;
                nsp++;
            } else {
                spans[nsp][0] = x_lo;
                spans[nsp][1] = x_hi;
                nsp++;
            }
            for (int k = 0; k < nsp && nseg < 16; k++) {
                double a_mm = spans[k][0], b_mm = spans[k][1];
                if (a_mm < 0.0) a_mm = 0.0;
                if (b_mm > mm_w) b_mm = mm_w;
                if (b_mm <= a_mm) continue;
#if SG_SPI_RAW_STREAM
                unsigned sa = (unsigned)((mm_w - b_mm) * px_per_mm_x + 0.5);
                unsigned sb = (unsigned)((mm_w - a_mm) * px_per_mm_x + 0.5);
#else
                unsigned sa = (unsigned)(a_mm * px_per_mm_x + 0.5);
                unsigned sb = (unsigned)(b_mm * px_per_mm_x + 0.5);
#endif
                if (sb > SG_LCD_W) sb = SG_LCD_W;
                if (sb > sa) {
                    seg_a[nseg] = sa;
                    seg_b[nseg] = sb;
                    nseg++;
                }
            }
        }
        if (nseg == 0) {
            memcpy(buf + off, open_half, open_len); off += open_len;
            memcpy(buf + off, open_half, open_len); off += open_len;
            continue;
        }
        /* Insertion-sort intervals by start pixel */
        for (int i = 1; i < nseg; i++) {
            unsigned ka = seg_a[i], kb = seg_b[i];
            int j = i - 1;
            while (j >= 0 && seg_a[j] > ka) {
                seg_a[j + 1] = seg_a[j];
                seg_b[j + 1] = seg_b[j];
                j--;
            }
            seg_a[j + 1] = ka;
            seg_b[j + 1] = kb;
        }
        for (unsigned is_r = 0; is_r < 2u; is_r++) {
            unsigned x0 = is_r ? MXM_HALFPX : 0u;
            unsigned x1 = x0 + MXM_HALFPX;
            t6_enc_t e = {buf + off, 0, 0, 0};
            unsigned cur = x0;
            for (int i = 0; i < nseg; i++) {
                if (seg_b[i] <= cur || seg_a[i] >= x1)
                    continue;
                unsigned lo = seg_a[i] > cur ? seg_a[i] : cur;
                unsigned hi = seg_b[i] < x1 ? seg_b[i] : x1;
                if (lo > cur)
                    t6_push(&e, 0xfc, lo - cur);
                if (hi > lo)
                    t6_push(&e, 0x80, hi - lo);
                cur = hi;
            }
            if (cur < x1)
                t6_push(&e, 0xfc, x1 - cur);
            if (e.run)
                e.n += mxm_emit_run(e.o + e.n, e.cur, e.run);
            off += e.n;
        }
    }
    return off;
}

static void *lvl_blink_thread(void *arg)
{
    (void)arg;
    size_t cap = (size_t)MXM_HALFROWS * (MXM_BLACKLEN + 96u);
    uint8_t *raw_on = malloc(cap);
    uint8_t *raw_off = malloc(cap);
    if (!raw_on || !raw_off) {
        free(raw_on);
        free(raw_off);
        lvl_blink_on = 0;
        return NULL;
    }
    int cur_spot = lvl_blink_spot;
    size_t len_on = lvl_blink_gen(raw_on, cur_spot, 1);
    size_t len_off = lvl_blink_gen(raw_off, cur_spot, 0);
    lvl_blink_dirty = 0;
    dsp_uvpwm(0); /* strictly UV OFF */

    int phase = 1;
    while (!lvl_blink_abort && HW(H_PSTATE) != 10 && !s_active) {
        if (mono_raw_ms() - lvl_blink_t0_ms > LVL_BLINK_MAX_MS)
            break;
        if (lvl_blink_dirty) {
            cur_spot = lvl_blink_spot;
            len_on = lvl_blink_gen(raw_on, cur_spot, 1);
            len_off = lvl_blink_gen(raw_off, cur_spot, 0);
            lvl_blink_dirty = 0;
            phase = 1;
        }
        if (dsp_stream_raw(phase ? raw_on : raw_off, phase ? len_on : len_off, 0, 1) != 0)
            break;
        phase = !phase;
        /* ~2 Hz blink (250 ms filled / 250 ms outline), checking abort every 25 ms */
        for (int i = 0; i < 10 && !lvl_blink_abort && !lvl_blink_dirty; i++) {
            if (HW(H_PSTATE) == 10 || s_active)
                break;
            usleep(25000);
        }
    }

    dsp_lock(1);
    dsp_reset_frames();
    dsp_lock(0);
    free(raw_on);
    free(raw_off);
    lvl_blink_on = 0;
    lvl_blink_abort = 0;
    return NULL;
}

static void sglevel_blink_cmd(const char *c, char *res, size_t len)
{
    double v[2];
    int n = parse_nums(c, v, 2);
    if (n < 1 || (v[0] != 0.0 && v[0] != 1.0)) {
        snprintf(res, len, "error: use lvlblink 0|1 [spot 0..4]");
        return;
    }
    if ((int)v[0] == 0) {
        sglevel_blink_stop();
        snprintf(res, len, "ok: LCD blink off");
        return;
    }
    if (access("/customer/mod/sglevel_disable", F_OK) == 0 ||
        access("/customer/mod/sglcd_disable", F_OK) == 0 || spi_fd < 0) {
        snprintf(res, len, "error: LCD display not available");
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active || dsp_sqrun || dsp_on) {
        snprintf(res, len, "error: printer must be idle and LCD not busy");
        return;
    }
    if (in_chitu && !dsp_sig_ok()) {
        snprintf(res, len, "error: display functions not verified");
        return;
    }
    int spot = (n >= 2) ? (int)v[1] : 0;
    if (spot < -1 || spot > 4)
        spot = 0;
    lvl_blink_spot = spot;
    lvl_blink_t0_ms = mono_raw_ms();
    if (lvl_blink_on) {
        lvl_blink_dirty = 1;
        snprintf(res, len, "ok: LCD blink spot %d", spot);
        return;
    }
    lvl_blink_abort = 0;
    lvl_blink_on = 1;
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 128 * 1024);
    if (pthread_create(&th, &at, lvl_blink_thread, NULL) != 0) {
        lvl_blink_on = 0;
        snprintf(res, len, "error: cannot start LCD blink thread");
    } else {
        snprintf(res, len, "ok: LCD blink on (spot %d)", spot);
    }
    pthread_attr_destroy(&at);
}
#else
static void sglevel_blink_cmd(const char *c, char *res, size_t len)
{
    (void)c;
    snprintf(res, len, "error: LCD blink requires AA build");
}
#endif

static void sglevel_cmd(const char *c, char *res, size_t len)
{
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!lvl_ok || !h_ok || !in_chitu) {
        snprintf(res, len, "error: bed leveling not available");
        return;
    }
    while (*c == ' ')
        c++;
    if (strncmp(c, "stop", 4) == 0) {
        sglevel_abort("Stopped by user");
        snprintf(res, len, "ok: leveling probe stopped");
        return;
    }
    if (strncmp(c, "clear", 5) == 0) {
        if (lvl_busy) {
            snprintf(res, len, "error: probe is running");
            return;
        }
        pthread_mutex_lock(&lvl_lock);
        lvl.has_c = 0;
        lvl.z_c = 0.0;
        for (int i = 0; i < 4; i++) {
            lvl.has_k[i] = 0;
            lvl.z_k[i] = 0.0;
        }
        lvl.msg[0] = 0;
        lvl.err[0] = 0;
        pthread_mutex_unlock(&lvl_lock);
        snprintf(res, len, "ok: leveling readings cleared");
        return;
    }
    if (strncmp(c, "save", 4) == 0) {
        int rc = lvl_save_file();
        if (rc == 0)
            snprintf(res, len, "ok: leveling result saved");
        else if (rc == -2)
            snprintf(res, len, "error: failed to write %s", LVL_FILE);
        else
            snprintf(res, len, "error: measure all 4 corners first");
        return;
    }
    if (strncmp(c, "jog", 3) == 0 && (c[3] == ' ' || c[3] == '\t')) {
        const char *q = c + 3;
        while (*q == ' ' || *q == '\t')
            q++;
        double sgn = 1.0;
        if (*q == '-') {
            sgn = -1.0;
            q++;
        } else if (*q == '+') {
            q++;
        }
        double v[1];
        if (parse_nums(q, v, 1) != 1 || v[0] < 0.005 || v[0] > 0.101) {
            snprintf(res, len, "error: use lvlprobe jog -0.10..+0.10");
            return;
        }
        double delta = sgn * v[0];
        if (HW(H_PSTATE) == 10 || s_active) {
            snprintf(res, len, "error: a print job is running");
            return;
        }
        if (wt_busy || vat_busy || lvl_busy || mix_ph || z_st) {
            snprintf(res, len, "error: the plate is busy");
            return;
        }
        double pos = 0.0;
        const char *why = z_why_not(0, &pos);
        if (why) {
            snprintf(res, len, "error: %s", why);
            return;
        }
        double zb = 0.0;
        int nb = 0;
        vat_load_base(&zb, &nb);
        double tgt = pos + delta;
        double min_z = zb - 3.5;
        if (min_z < -4.5)
            min_z = -4.5;
        if (tgt < min_z)
            tgt = min_z;
        if (tgt > SG_Z_MAX_MM)
            tgt = SG_Z_MAX_MM;
        void (*move)(int, int, float, float) = (void (*)(int, int, float, float))(uintptr_t)Z_MOVE;
        move(0, 0, (float)tgt, 0.20f);
        pthread_mutex_lock(&lvl_lock);
        lvl.z_now = tgt;
        snprintf(lvl.msg, sizeof lvl.msg, "Jogged %+.2f mm -> Z=%.2f mm", delta, tgt);
        pthread_mutex_unlock(&lvl_lock);
        snprintf(res, len, "ok: jogged %+.2f mm to Z=%.2f mm", delta, tgt);
        return;
    }

    int mode = LVL_M_NONE;
    double fg = LVL_DEF_FORCE_G, lift = LVL_LIFT_DEF_MM;
    double v[3];
    if (strncmp(c, "center", 6) == 0) {
        mode = LVL_M_CENTER;
        int n = parse_nums(c + 6, v, 2);
        if (n < 0) {
            snprintf(res, len, "error: use lvlprobe center [force_g [lift_mm]]");
            return;
        }
        if (n >= 1)
            fg = v[0];
        if (n >= 2)
            lift = v[1];
    } else if (strncmp(c, "paper", 5) == 0) {
        mode = LVL_M_PAPER;
        int n = parse_nums(c + 5, v, 1);
        if (n < 0) {
            snprintf(res, len, "error: use lvlprobe paper [force_g]");
            return;
        }
        if (n >= 1)
            fg = v[0];
    } else if (strncmp(c, "corner", 6) == 0) {
        int n = parse_nums(c + 6, v, 3);
        if (n < 1 || v[0] < 0.0 || v[0] > 3.0) {
            snprintf(res, len, "error: use lvlprobe corner 0..3 [force_g [lift_mm]]");
            return;
        }
        mode = LVL_M_FL + (int)v[0];
        if (n >= 2)
            fg = v[1];
        if (n >= 3)
            lift = v[2];
    } else {
        snprintf(res, len, "error: use lvlprobe center|corner|paper|stop|clear|save");
        return;
    }

    if (fg < LVL_MIN_FORCE_G || fg > LVL_MAX_FORCE_G) {
        snprintf(res, len, "error: force must be %.0f..%.0f g", LVL_MIN_FORCE_G, LVL_MAX_FORCE_G);
        return;
    }
    if (lift < LVL_LIFT_MIN_MM || lift > LVL_LIFT_MAX_MM) {
        snprintf(res, len, "error: lift height must be %.0f..%.0f mm", LVL_LIFT_MIN_MM, LVL_LIFT_MAX_MM);
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active) {
        snprintf(res, len, "error: a print job is running");
        return;
    }
    if (wt_busy || vat_busy || lvl_busy || mix_ph || z_st) {
        snprintf(res, len, "error: the plate is busy");
        return;
    }
    double pos = 0.0;
    const char *why = z_why_not(1, &pos);
    if (why) {
        snprintf(res, len, "error: %s", why);
        return;
    }
    double zb = 0.0;
    int nb = 0;
    vat_load_base(&zb, &nb);

    pthread_mutex_lock(&lvl_lock);
    lvl.st = LVL_TARE;
    lvl.mode = mode;
    lvl.ticks = 0;
    lvl.hit_ticks = 0;
    lvl.stage_ms = mono_raw_ms();
    lvl.fast_min_ms = 0;
    lvl.trig0 = lg_z_trig;
    lvl.idle0 = lg_z_idle;
    lvl.force_g = fg;
    lvl.lift_mm = lift;
    lvl.z_base = zb;
    lvl.z_start = pos;
    lvl.z_now = pos;
    lvl.z_hit = 0.0;
    lvl.g_now = 0.0;
    lvl.g_tare = 0.0;
    lvl.g_tare_sum = 0.0;
    lvl.g_tare_n = 0;
    lvl.g_hit = 0.0;
    lvl.err[0] = 0;
    snprintf(lvl.msg, sizeof lvl.msg, "Taring gauge in air...");
    lvl_busy = 1;
    pthread_mutex_unlock(&lvl_lock);
    snprintf(res, len, "ok: leveling probe %s started (%.0f g)", lvl_mode_name(mode), fg);
}

static void lvl_enter_hold(uint64_t now_ms, double z_now, double g_rel)
{
    if (!SG_READONLY)
        ((void (*)(int))(uintptr_t)Z_STOP)(0);
    lvl.st = LVL_HOLD;
    lvl.ticks = 0;
    lvl.stage_ms = now_ms;
    lvl.z_hit = z_now;
    lvl.g_hit = g_rel;
    snprintf(lvl.msg, sizeof lvl.msg, "Contact at Z=%.2f mm (%.0f g)...", z_now, g_rel);
}

/* 20 Hz from sgwait.c while a print job is active */
static void sglevel_step(void)
{
    if (!lvl_ok)
        return;
    if (lvl_busy)
        sglevel_abort("Aborted: print job started");
    if (lvl_blink_on)
        sglevel_blink_stop();
}

/* 20 Hz from sgwait.c while idle */
static void sglevel_idle(uint64_t now_ms)
{
    if (!lvl_ok)
        return;
    if (sg_csvdir[0] && !lvl_cfg_loaded) {
        lvl_load_saved();
        lvl_cfg_loaded = 1;
    }
    if (!lvl_busy) {
        double g_idle = 0.0, z_idle = 0.0;
        int gok_i = vat_force_g(&g_idle);
        int zok_i = vat_z_mm(&z_idle);
        pthread_mutex_lock(&lvl_lock);
        if (zok_i)
            lvl.z_now = z_idle;
        if (gok_i && lvl.g_tare_n >= 5)
            lvl.g_now = g_idle - lvl.g_tare;
        pthread_mutex_unlock(&lvl_lock);
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active) {
        sglevel_abort("Aborted: print job started");
        return;
    }

    double z = 0.0, g = 0.0;
    int zok = vat_z_mm(&z);
    int gok = vat_force_g(&g);
    void (*move)(int, int, float, float) = (void (*)(int, int, float, float))(uintptr_t)Z_MOVE;

    pthread_mutex_lock(&lvl_lock);
    if (lvl.st == LVL_IDLE) {
        lvl_busy = 0;
        pthread_mutex_unlock(&lvl_lock);
        return;
    }
    if (zok)
        lvl.z_now = z;
    double g_rel = gok ? (g - lvl.g_tare) : lvl.g_now;
    if (gok && lvl.st >= LVL_FAST)
        lvl.g_now = g_rel;

    double spike_g = lvl.force_g + 350.0;
    if (spike_g > LVL_HARD_CAP_G)
        spike_g = LVL_HARD_CAP_G;

    if (lvl.st == LVL_TARE) {
        lvl.ticks++;
        if (gok) {
            lvl.g_tare_sum += g;
            lvl.g_tare_n++;
        }
        if (lvl.ticks >= LVL_TARE_TICKS) {
            if (lvl.g_tare_n < 5) {
                lvl.st = LVL_IDLE;
                lvl.mode = LVL_M_NONE;
                lvl_busy = 0;
                snprintf(lvl.err, sizeof lvl.err, "Aborted: no gauge samples");
                snprintf(lvl.msg, sizeof lvl.msg, "Aborted: no gauge samples");
                pthread_mutex_unlock(&lvl_lock);
                return;
            }
            lvl.g_tare = lvl.g_tare_sum / lvl.g_tare_n;
            lvl.g_now = 0.0;
            lvl.ticks = 0;
            lvl.hit_ticks = 0;
            lvl.stale_ticks = 0;
            lvl.stage_ms = now_ms;

            double fast_tgt, slow_tgt;
            if (lvl.mode == LVL_M_PAPER) {
                fast_tgt = lvl.z_base + 10.0;
                slow_tgt = lvl.z_base + 1.5;
            } else if (lvl.mode >= LVL_M_FL && lvl.mode <= LVL_M_BR && lvl.has_c) {
                fast_tgt = lvl.z_c + 8.0;
                slow_tgt = lvl.z_c + 0.8;
            } else {
                fast_tgt = lvl.z_base + 15.0;
                slow_tgt = lvl.z_base + 7.0;
            }
            lvl.z_fast = fast_tgt;
            lvl.z_slow = slow_tgt;
            if (lvl.z_start > fast_tgt + 0.6) {
                double dist = lvl.z_start - fast_tgt;
                lvl.st = LVL_FAST;
                lvl.idle0 = lg_z_idle;
                lvl.stage_ms = now_ms;
                lvl.fast_min_ms = now_ms + (uint64_t)(dist / LVL_FAST_SPD * 1100.0) + 3000ull;
                snprintf(lvl.msg, sizeof lvl.msg, "Approaching Z=%.1f mm...", fast_tgt);
                move(0, 0, (float)fast_tgt, LVL_FAST_SPD);
            } else if (lvl.z_start > slow_tgt + 0.6) {
                double dist = lvl.z_start - slow_tgt;
                lvl.st = LVL_SLOW;
                lvl.idle0 = lg_z_idle;
                lvl.stage_ms = now_ms;
                lvl.fast_min_ms = now_ms + (uint64_t)(dist / LVL_SLOW_SPD * 1100.0) + 3000ull;
                snprintf(lvl.msg, sizeof lvl.msg, "Slow approach %.1f mm/s to Z=%.1f mm...",
                         (double)LVL_SLOW_SPD, slow_tgt);
                move(0, 0, (float)slow_tgt, LVL_SLOW_SPD);
            } else {
                float floor_z = (float)(lvl.z_base - 3.5);
                if (lvl.mode >= LVL_M_FL && lvl.mode <= LVL_M_BR && lvl.has_c) {
                    float cfloor = (float)(lvl.z_c - 2.5);
                    if (cfloor > floor_z)
                        floor_z = cfloor;
                }
                if (floor_z < -4.5f)
                    floor_z = -4.5f;
                lvl.st = LVL_PROBE;
                lvl.idle0 = lg_z_idle;
                lvl.fast_min_ms = now_ms + 1500ull;
                snprintf(lvl.msg, sizeof lvl.msg, "Probing %.2f mm/s (stop @ %.0f g)...",
                         (double)LVL_PROBE_SPD, lvl.force_g);
                move(0, 0, floor_z, LVL_PROBE_SPD);
            }
        }
    } else if (lvl.st == LVL_FAST) {
        if (gok)
            lvl.stale_ticks = 0;
        else if (++lvl.stale_ticks >= LVL_STALE_TICKS) {
            ((void (*)(int))(uintptr_t)Z_STOP)(0);
            lvl.st = LVL_IDLE;
            lvl.mode = LVL_M_NONE;
            lvl_busy = 0;
            snprintf(lvl.err, sizeof lvl.err, "Aborted: force sensor signal lost");
            snprintf(lvl.msg, sizeof lvl.msg, "Aborted: force sensor signal lost");
            pthread_mutex_unlock(&lvl_lock);
            return;
        }
        if (lg_z_trig != lvl.trig0) {
            lvl_enter_hold(now_ms, lvl.z_now, g_rel);
        } else if (gok && (g_rel >= spike_g || (g_rel >= lvl.force_g + 100.0 && ++lvl.hit_ticks >= 2))) {
            lvl_enter_hold(now_ms, lvl.z_now, g_rel);
        } else {
            if (gok && g_rel < lvl.force_g + 100.0)
                lvl.hit_ticks = 0;
            int arrived = (lg_z_idle != lvl.idle0 && now_ms >= lvl.stage_ms + 800ull) ||
                          (now_ms >= lvl.fast_min_ms);
            if (arrived) {
                double dist = lvl.z_fast - lvl.z_slow;
                if (dist < 0.5)
                    dist = 0.5;
                lvl.st = LVL_SLOW;
                lvl.ticks = 0;
                lvl.hit_ticks = 0;
                lvl.stale_ticks = 0;
                lvl.idle0 = lg_z_idle;
                lvl.stage_ms = now_ms;
                lvl.fast_min_ms = now_ms + (uint64_t)(dist / LVL_SLOW_SPD * 1100.0) + 3000ull;
                snprintf(lvl.msg, sizeof lvl.msg, "Slow approach %.1f mm/s to Z=%.1f mm...",
                         (double)LVL_SLOW_SPD, lvl.z_slow);
                move(0, 0, (float)lvl.z_slow, LVL_SLOW_SPD);
            }
        }
    } else if (lvl.st == LVL_SLOW) {
        if (gok)
            lvl.stale_ticks = 0;
        else if (++lvl.stale_ticks >= LVL_STALE_TICKS) {
            ((void (*)(int))(uintptr_t)Z_STOP)(0);
            lvl.st = LVL_IDLE;
            lvl.mode = LVL_M_NONE;
            lvl_busy = 0;
            snprintf(lvl.err, sizeof lvl.err, "Aborted: force sensor signal lost");
            snprintf(lvl.msg, sizeof lvl.msg, "Aborted: force sensor signal lost");
            pthread_mutex_unlock(&lvl_lock);
            return;
        }
        if (lg_z_trig != lvl.trig0) {
            lvl_enter_hold(now_ms, lvl.z_now, g_rel);
        } else if (gok && (g_rel >= spike_g || (g_rel >= lvl.force_g + 100.0 && ++lvl.hit_ticks >= 2))) {
            lvl_enter_hold(now_ms, lvl.z_now, g_rel);
        } else {
            if (gok && g_rel < lvl.force_g + 100.0)
                lvl.hit_ticks = 0;
            int arrived = (lg_z_idle != lvl.idle0 && now_ms >= lvl.stage_ms + 800ull) ||
                          (now_ms >= lvl.fast_min_ms);
            if (arrived) {
                float floor_z = (float)(lvl.z_base - 3.5);
                if (lvl.mode >= LVL_M_FL && lvl.mode <= LVL_M_BR && lvl.has_c) {
                    float cfloor = (float)(lvl.z_c - 2.5);
                    if (cfloor > floor_z)
                        floor_z = cfloor;
                }
                if (floor_z < -4.5f)
                    floor_z = -4.5f;
                lvl.st = LVL_PROBE;
                lvl.ticks = 0;
                lvl.hit_ticks = 0;
                lvl.stale_ticks = 0;
                lvl.idle0 = lg_z_idle;
                lvl.stage_ms = now_ms;
                lvl.fast_min_ms = now_ms + 1500ull;
                snprintf(lvl.msg, sizeof lvl.msg, "Probing %.2f mm/s (stop @ %.0f g)...",
                         (double)LVL_PROBE_SPD, lvl.force_g);
                move(0, 0, floor_z, LVL_PROBE_SPD);
            }
        }
    } else if (lvl.st == LVL_PROBE) {
        lvl.ticks++;
        if (gok)
            lvl.stale_ticks = 0;
        else if (++lvl.stale_ticks >= LVL_STALE_TICKS) {
            ((void (*)(int))(uintptr_t)Z_STOP)(0);
            lvl.st = LVL_IDLE;
            lvl.mode = LVL_M_NONE;
            lvl_busy = 0;
            snprintf(lvl.err, sizeof lvl.err, "Aborted: force sensor signal lost");
            snprintf(lvl.msg, sizeof lvl.msg, "Aborted: force sensor signal lost");
            pthread_mutex_unlock(&lvl_lock);
            return;
        }
        if (lg_z_trig != lvl.trig0) {
            lvl_enter_hold(now_ms, lvl.z_now, g_rel);
        } else if (gok && (g_rel >= spike_g || (g_rel >= lvl.force_g && ++lvl.hit_ticks >= 2))) {
            lvl_enter_hold(now_ms, lvl.z_now, g_rel);
        } else {
            if (gok && g_rel < lvl.force_g)
                lvl.hit_ticks = 0;
            /* Note: p+0x50 holds the Z_MOVE target during motion, so missing-puck is detected
             * when Z finishes reaching floor_z (lg_z_idle advances) without any contact. */
            if (lg_z_idle != lvl.idle0 && now_ms >= lvl.fast_min_ms) {
                double z_up = lvl_lift_target(lvl.z_now);
                lvl.z_ret = z_up;
                lvl.st = LVL_LIFT;
                lvl.idle0 = lg_z_idle;
                lvl.stage_ms = now_ms;
                lvl.fast_min_ms = now_ms + (uint64_t)((z_up > 0.0 ? z_up : 0.0) / LVL_LIFT_SPD * 1100.0) + 3000ull;
                snprintf(lvl.err, sizeof lvl.err, "No contact near puck height — puck missing or slipped?");
                snprintf(lvl.msg, sizeof lvl.msg, "Aborted: puck missing? Lifting to Z=%.0f mm...", z_up);
                move(0, 0, (float)lvl.z_ret, LVL_LIFT_SPD);
            } else if (now_ms - lvl.stage_ms > 70000ull) {
                ((void (*)(int))(uintptr_t)Z_STOP)(0);
                lvl.st = LVL_IDLE;
                lvl.mode = LVL_M_NONE;
                lvl_busy = 0;
                snprintf(lvl.err, sizeof lvl.err, "Probe timeout — no contact detected");
                snprintf(lvl.msg, sizeof lvl.msg, "Probe timeout");
            }
        }
    } else if (lvl.st == LVL_HOLD) {
        lvl.ticks++;
        if (zok)
            lvl.z_hit = lvl.z_now;
        if (gok && g_rel > lvl.g_hit)
            lvl.g_hit = g_rel;
        if (lvl.ticks >= LVL_HOLD_TICKS) {
            if (lvl.mode == LVL_M_PAPER) {
                /* Low-Force 4-Paper Check: stay right at contact! */
                lvl.st = LVL_IDLE;
                lvl_busy = 0;
                snprintf(lvl.msg, sizeof lvl.msg, "At contact: Z=%.2f mm (%.0f g) — check 4 papers",
                         lvl.z_hit, g_rel);
            } else {
                /* Save Center or Corner reading, then lift to the chosen clearance height so user can slide puck */
                int all4 = 0;
                if (lvl.mode == LVL_M_CENTER) {
                    lvl.has_c = 1;
                    lvl.z_c = lvl.z_hit;
                } else if (lvl.mode >= LVL_M_FL && lvl.mode <= LVL_M_BR) {
                    int idx = lvl.mode - LVL_M_FL;
                    lvl.has_k[idx] = 1;
                    lvl.z_k[idx] = lvl.z_hit;
                    all4 = lvl.has_k[0] && lvl.has_k[1] && lvl.has_k[2] && lvl.has_k[3];
                }
                lvl.z_ret = lvl_lift_target(lvl.z_hit);
                lvl.st = LVL_LIFT;
                lvl.idle0 = lg_z_idle;
                lvl.stage_ms = now_ms;
                lvl.fast_min_ms = now_ms + (uint64_t)((lvl.z_ret - lvl.z_hit > 0.0 ? lvl.z_ret - lvl.z_hit : 0.0) / LVL_LIFT_SPD * 1100.0) + 3000ull;
                snprintf(lvl.msg, sizeof lvl.msg, "Recorded %.2f mm — lifting to Z=%.0f mm...",
                         lvl.z_hit, lvl.z_ret);
                move(0, 0, (float)lvl.z_ret, LVL_LIFT_SPD);
                if (all4) {
                    pthread_mutex_unlock(&lvl_lock);
                    lvl_save_file();
                    return;
                }
            }
        }
    } else if (lvl.st == LVL_LIFT) {
        int done = (lg_z_idle != lvl.idle0 && now_ms >= lvl.stage_ms + 800ull) ||
                   (now_ms >= lvl.fast_min_ms);
        if (done) {
            lvl.st = LVL_IDLE;
            lvl_busy = 0;
            if (!lvl.err[0])
                snprintf(lvl.msg, sizeof lvl.msg, "Done (%s = %.2f mm, peak %.0f g)",
                         lvl_mode_name(lvl.mode), lvl.z_hit, lvl.g_hit);
        }
    }
    pthread_mutex_unlock(&lvl_lock);
}

static int sglevel_json(char *buf, size_t len)
{
    if (!lvl_ok)
        return snprintf(buf, len, ",\"lvl\":null");
    char msg[128], err[128];
    pthread_mutex_lock(&lvl_lock);
    int busy = lvl_busy;
    int st = lvl.st;
    const char *mode = lvl_mode_name(lvl.mode);
    double fg = lvl.force_g, z = lvl.z_now, g = lvl.g_now, zc = lvl.z_c;
    int hc = lvl.has_c;
    int hk[4] = { lvl.has_k[0], lvl.has_k[1], lvl.has_k[2], lvl.has_k[3] };
    double zk[4] = { lvl.z_k[0], lvl.z_k[1], lvl.z_k[2], lvl.z_k[3] };
    int sok = lvl.saved_ok;
    long sts = lvl.saved_ts;
    double sc = lvl.saved_c, sfg = lvl.saved_fg;
    double sk[4] = { lvl.saved_k[0], lvl.saved_k[1], lvl.saved_k[2], lvl.saved_k[3] };
    snprintf(msg, sizeof msg, "%s", lvl.msg);
    snprintf(err, sizeof err, "%s", lvl.err);
    pthread_mutex_unlock(&lvl_lock);
    return snprintf(buf, len,
                    ",\"lvl\":{\"ok\":1,\"busy\":%d,\"st\":%d,\"mode\":\"%s\","
                    "\"blink\":%d,\"spot\":%d,\"fg\":%.0f,\"z\":%.2f,\"g\":%.1f,"
                    "\"hc\":%d,\"zc\":%.3f,"
                    "\"hk\":[%d,%d,%d,%d],\"zk\":[%.3f,%.3f,%.3f,%.3f],"
                    "\"sok\":%d,\"sts\":%ld,\"sc\":%.3f,\"sk\":[%.3f,%.3f,%.3f,%.3f],\"sfg\":%.0f,"
                    "\"msg\":\"%s\",\"err\":\"%s\"}",
                    busy, st, mode,
                    lvl_blink_on ? 1 : 0, (int)lvl_blink_spot, fg, z, g,
                    hc, zc,
                    hk[0], hk[1], hk[2], hk[3], zk[0], zk[1], zk[2], zk[3],
                    sok, sts, sc, sk[0], sk[1], sk[2], sk[3], sfg,
                    msg, err);
}
