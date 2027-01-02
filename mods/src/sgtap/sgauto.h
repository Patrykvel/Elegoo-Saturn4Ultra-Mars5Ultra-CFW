/*
 * sgauto.h - Full Auto Tilt Control policy engine (non-destructive overlay).
 *
 * Pure, allocation-free C (no libm, no app memory pointers, glibc 2.28-safe).
 * #included by sgtap.c after sgpeel.c and unit-tested standalone on host (sgautotest.c).
 *
 * Computes per-layer effective parameters across all 4 Print Tuning subsystems:
 *   1. Dynamic Lift: stress-based peel force limit (peak_min + stress_g/cm^2 * eff_front_cm^2)
 *      using active peel-front band (peak_band_cm2), monolith sublinear suction scaling,
 *      new-overhang pre-guard (new_area_cm2), and Hybrid Suction Cup protection.
 *   2. Tilt Speed: high Release S1 ceiling governed by sgdl.c, viscosity-aware Release S2,
 *      and 2-stage soft-landing Return (fast -> 30 deg -> viscosity/island-adapted landing).
 *   3. Dynamic Tilt: Auto-N raft detector (bot_layers + RLE raft->supports drop + Z mm),
 *      reflow-aware min_deg, hinge-lever + FEP stretch/lag compensated win_deg, SNR rebound %.
 *   4. Dynamic Wait: shared Auto-N raft phase, noise-floor guarded grad_eff (>= 2.2 * nfloor),
 *      and viscosity/island-adapted min/max wait bounds.
 */
#ifndef SGAUTO_H
#define SGAUTO_H

#include <string.h>

#ifndef SP_LCD_AREA_CM2
#if defined(SG_LCD_MM_W) && defined(SG_LCD_MM_H)
#define SP_LCD_AREA_CM2 ((SG_LCD_MM_W * SG_LCD_MM_H) / 100.0)
#else
#define SP_LCD_AREA_CM2 250.0
#endif
#endif

#define SGAUTO_PRESET_DELICATE 0   /* 320 g/cm^2: fragile miniatures, light supports, brittle resin */
#define SGAUTO_PRESET_BALANCED 1   /* 480 g/cm^2: everyday standard & ABS-like resins */
#define SGAUTO_PRESET_TOUGH    2   /* 640 g/cm^2: fast mode — sturdy supports, ABS-like/tough resin */

#define SGAUTO_STRESS_MIN      80
#define SGAUTO_STRESS_MAX      700

#define SGAUTO_F_ON            1   /* Full Auto active */
#define SGAUTO_F_RAFT          2   /* Auto-N: currently in base/raft phase */
#define SGAUTO_F_FEP_BOOST     4   /* FEP stretch / reb_lost compensation active */
#define SGAUTO_F_SUC_GUARD     8   /* Confirmed suction cup guard active */
#define SGAUTO_F_OVERHANG      16  /* New overhang/bridge pre-slowdown active */
#define SGAUTO_F_VISC_SLOW     32  /* High resin viscosity limiting Return S2 / Release S2 */
#define SGAUTO_F_WAVE_ADJ      64  /* Waveform scanner closed-loop auto-correction active */
#define SGAUTO_F_NECK_GUARD    128 /* Support-neck tension derating active */

/* Squish Viscosity Index classification (hysteretic) */
#define SGAUTO_VISC_LEARNING   0   /* < 2 valid samples */
#define SGAUTO_VISC_THIN       1   /* < 0.80x */
#define SGAUTO_VISC_NORMAL     2   /* 0.80..1.30x */
#define SGAUTO_VISC_VISCOUS    3   /* 1.30..1.75x */
#define SGAUTO_VISC_HEAVY      4   /* > 1.75x */

#ifndef SGAUTO_LCD_MM_H
#ifdef SG_LCD_MM_H
#define SGAUTO_LCD_MM_H SG_LCD_MM_H
#else
#define SGAUTO_LCD_MM_H 122.88
#endif
#endif

static double sgauto_sqrt(double x)
{
    double r;
    if (x <= 0.0)
        return 0.0;
    r = x > 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 16; i++)
        r = 0.5 * (r + x / r);
    return r;
}

static double sgauto_acos_deg(double x)
{
    int neg = 0;
    double ret;
    if (x <= -1.0) return 180.0;
    if (x >= 1.0) return 0.0;
    if (x < 0.0) {
        neg = 1;
        x = -x;
    }
    ret = -0.0187293;
    ret = ret * x + 0.0742610;
    ret = ret * x - 0.2121144;
    ret = ret * x + 1.5707288;
    ret = ret * sgauto_sqrt(1.0 - x);
    ret = ret * (180.0 / 3.14159265358979323846);
    return neg ? 180.0 - ret : ret;
}

struct sgauto_cfg {
    int on;          /* 0 = Manual, 1 = Full Auto overlay */
    int preset;      /* 0 = Delicate, 1 = Balanced, 2 = Fast */
    int stress_g;    /* 0 = preset default (320/480/640), else custom 80..700 g/cm^2 */
};

struct sgauto_in {
    int layer1;              /* 1-based layer number */
    int bot_layers;          /* effective exposure profile, including resin override */
    int trans_layers;
    int preview;             /* Wait can predict, only Lift commits raft history */
    double z_mm;             /* current print height in mm (< 0 if unknown) */
    int geom_valid;          /* 1 = decoded RLE layer image available */
    double cm2;              /* total lit layer area (cm^2) */
    double peak_band_cm2;    /* active ~28-30 mm Y-front peel band area (cm^2) */
    double new_area_cm2;     /* newly appearing overhang/bridge area vs prev layer (cm^2) */
    double max_isl_cm2;      /* largest single connected island area (cm^2) */
    double max_isl_ymax;     /* rear-most Y [0..1] of largest island */
    double ymax;             /* rear-most Y [0..1] of entire layer */
    int isl_cnt;             /* number of connected islands */
    int suction_state;       /* 0 = none, 1 = vented, 2 = confirmed suction cup */
    double peak_min;         /* active buoyancy-compensated peel floor (g) */
    double nfloor_g;         /* Dynamic Wait live sensor noise floor (g, <= 0 if unknown) */
    int gauge_hz;            /* sensor sample rate in Hz (0 = default 40 Hz; < 15 = slow 5 Hz) */
    unsigned la_flags;       /* optional Lookahead 2.5D window flags (SGLA_F_*) */
    int la_raft_exit;        /* optional 0-based raft-exit layer from Lookahead (-1/0 = none) */
};

struct sgauto_state {
    /* Auto-N raft detector */
    int raft_done;           /* 1 = raft -> supports/body transition latched */
    int raft_end_layer;      /* 1-based layer where raft phase ended */
    int raft_jump_layer;     /* actual observed transition, never a late enable */
    int raft_low_run;        /* consecutive post-raft candidate layers (debounce >= 2) */
    int raft_last_layer;     /* last 1-based layer evaluated (prevents wait+lift double-count) */
    int la_raft_exit_1;      /* latched 1-based raft exit layer from Lookahead 2.5D window */
    double raft_peak_cm2;    /* max area observed during early raft layers */
    double raft_peak_isl;    /* max island observed during early raft layers */

    /* Support-neck tension tracker (post-raft running minimum carrying cross-section) */
    double neck_win[3];      /* last 3 post-raft cm^2 samples (>= 0.25 cm^2) */
    int neck_win_n;          /* filled window count (0..3) */
    int neck_last_layer;     /* last 1-based layer committed into neck_win */
    double neck_min_cm2;     /* running minimum of 3-layer median (0 = not yet established) */
    double neck_ratio;       /* cm^2 / max(neck_min_cm2, 0.4) when widened, else 1.0 */
    double f_neck;           /* force-limit derating factor [0.55..1.0] */

    /* FEP stretch / lag tracker */
    double fep_lag_deg;      /* EMA of (sep_deg - geom_deg) on clean solid non-suction layers */
    int fep_n;               /* sample count */
    int reb_lost_cnt, reb_clean; /* decay one loss per six healthy releases */

    /* Resin Viscosity Index (active in both Manual and Full Auto) */
    double visc_idx;         /* 1.0 = standard resin, <0.80 thin, >1.30 viscous, >1.75 heavy */
    double visc_base;        /* baseline visc_idx latched after initial body samples (for trend) */
    double visc_tail_ms;     /* EMA of inertial-free viscous drainage half-life from +0.3 s (ms) */
    double visc_r500;        /* EMA of sustained hold/peak ratio at +0.5..0.7 s */
    int visc_n;              /* total valid viscosity samples */
    int visc_body_n;         /* clean Z >= 5 mm body samples (0 = early low-Z estimate only) */
    int visc_cls;            /* SGAUTO_VISC_LEARNING..HEAVY (with hysteresis) */
    int visc_thick_run;      /* consecutive clean layers with visc_idx >= 1.30 (for heat boost/suggest) */
    double visc_deff_env;    /* decaying hydraulic chord envelope (mm) for step-down ledge guard */
    double last_squish_g;    /* most recent retract squish peak (g) for closed-loop Return S2 guard */
    double slow_tail;        /* previous long, sustained low-Z squeeze, independent of resin EMA */
    int recovery;            /* clean releases remaining after abnormal peel */
    double recovery_s1;      /* last actual start, never raise it while recovery is active */

    /* Waveform Scanner closed-loop feedback (2-layer debounce + gradual clean-layer decay) */
    int wave_mpeak_run, wave_mpeak_lvl, wave_mpeak_ok;
    int wave_plat_run,  wave_plat_lvl,  wave_plat_ok;
    int wave_chat_run,  wave_chat_lvl,  wave_chat_ok;

    /* Latest computed effective policy (telemetry & execution) */
    int cur_layer;
    int flags;               /* SGAUTO_F_* bitmask */
    int lim_eff;             /* effective Dynamic Lift peak force limit (g) */
    double eff_peel_cm2;     /* effective active peel front area (cm^2) */
    double peak_band_cm2;    /* active Y-front band area (cm^2) */
    double new_area_cm2;     /* newly appearing overhang/bridge area (cm^2) */
    int rel_s1_ds;           /* effective Release S1 ceiling (even 10..144 deg/s) */
    int rel_s2_ds;           /* effective Release S2 / vfast (even 10..144 deg/s) */
    int ret_s1_ds;           /* effective Return S1 fast (even 10..144 deg/s) */
    int ret_s2_ds;           /* effective Return S2 soft landing (even 10..144 deg/s) */
    int ret_ang_deg;         /* effective Return slow-down angle (even 0 or 10..120 deg) */
    int min_deg;             /* effective Dynamic Tilt min_deg (40..130) */
    double win_deg;          /* effective Dynamic Tilt follow-through (8..28 deg) */
    double rebound_pct;      /* effective peel rebound % (30..55%) */
    double dw_grad;          /* effective Dynamic Wait settle threshold (g) */
    double dw_win;           /* effective Dynamic Wait hold window (s) */
    double dw_min;           /* effective Dynamic Wait min wait (s) */
    double dw_max;           /* effective Dynamic Wait max wait (s) */
};

static double sgauto_median3(double a, double b, double c)
{
    if (a > b) { double t = a; a = b; b = t; }
    if (b > c) { double t = b; b = c; c = t; }
    if (a > b) { double t = a; a = b; b = t; }
    return b;
}

static double sgauto_clampd(double v, double lo, double hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int sgauto_even_speed(double v, int lo, int hi)
{
    int x = (int)(v + 0.5);
    if (x < lo) x = lo;
    if (x > hi) x = hi;
    x = (x + 1) & ~1;
    if (x < lo) x = lo;
    if (x > hi) x = hi;
    return x;
}

static void sgauto_cfg_defaults(struct sgauto_cfg *c)
{
    c->on = 0;
    c->preset = SGAUTO_PRESET_BALANCED;
    c->stress_g = 0;
}

static void sgauto_cfg_clamp(struct sgauto_cfg *c)
{
    c->on = c->on ? 1 : 0;
    if (c->preset < SGAUTO_PRESET_DELICATE || c->preset > SGAUTO_PRESET_TOUGH)
        c->preset = SGAUTO_PRESET_BALANCED;
    if (c->stress_g != 0) {
        if (c->stress_g < SGAUTO_STRESS_MIN) c->stress_g = SGAUTO_STRESS_MIN;
        if (c->stress_g > SGAUTO_STRESS_MAX) c->stress_g = SGAUTO_STRESS_MAX;
    }
}

static int sgauto_stress_g(const struct sgauto_cfg *c)
{
    if (c && c->stress_g >= SGAUTO_STRESS_MIN && c->stress_g <= SGAUTO_STRESS_MAX)
        return c->stress_g;
    if (!c)
        return 480;
    if (c->preset == SGAUTO_PRESET_DELICATE) return 320;
    if (c->preset == SGAUTO_PRESET_TOUGH)    return 640;
    return 480;
}

/* Per-preset peel force cap (g) scaled by printer LCD area (M5U < 160 cm^2 vs S4U) */
static double sgauto_lim_max_g(int preset)
{
    if (SP_LCD_AREA_CM2 < 160.0)
        return preset == SGAUTO_PRESET_DELICATE ? 5000.0 :
               preset == SGAUTO_PRESET_TOUGH    ? 6500.0 : 5500.0;
    return preset == SGAUTO_PRESET_DELICATE ? 8000.0 :
           preset == SGAUTO_PRESET_TOUGH    ? 10000.0 : 8500.0;
}

/* Build-plate squish threshold scale (1.0 on S4U 12K/16K; 0.625 on M5U matching 5/8 lim_max) */
static inline double sgauto_sq_scale(void)
{
    return SP_LCD_AREA_CM2 < 160.0 ? 0.625 : 1.0;
}

/* Per-preset Release S1 base speed (deg/s), DL upper-band floor, and ramp factor */
static double __attribute__((unused)) sgauto_base_r1_ds(int preset)
{
    return preset == SGAUTO_PRESET_DELICATE ? 72.0 :
           preset == SGAUTO_PRESET_TOUGH    ? 128.0 : 100.0;
}

static double __attribute__((unused)) sgauto_dl_band_lo(int preset)
{
    return preset == SGAUTO_PRESET_DELICATE ? 0.82 :
           preset == SGAUTO_PRESET_TOUGH    ? 0.90 : 0.86;
}

static double __attribute__((unused)) sgauto_dl_step_up(int preset)
{
    return preset == SGAUTO_PRESET_DELICATE ? 1.06 :
           preset == SGAUTO_PRESET_TOUGH    ? 1.12 : 1.08;
}

static void sgauto_state_reset(struct sgauto_state *st)
{
    memset(st, 0, sizeof *st);
    st->neck_ratio = 1.0;
    st->f_neck = 1.0;
    st->visc_idx = 1.0;
    st->lim_eff = 2000;
    st->rel_s1_ds = 70;
    st->rel_s2_ds = 128;
    st->ret_s1_ds = 136;
    st->ret_s2_ds = 44;
    st->ret_ang_deg = 30;
    st->min_deg = 45;
    st->win_deg = 12.0;
    st->rebound_pct = 35.0;
    st->dw_grad = 3.5;
    st->dw_win = 1.0;
    st->dw_min = 1.0;
    st->dw_max = 45.0;
}

static void sgauto_update_neck(struct sgauto_state *st, int layer1, int in_raft,
                               int geom_valid, double cm2, int preview)
{
    double eff_neck;
    if (!in_raft && geom_valid && cm2 >= 0.25 && !preview && layer1 > 0 && layer1 != st->neck_last_layer) {
        if (st->neck_win_n < 3) {
            st->neck_win[st->neck_win_n++] = cm2;
        } else {
            st->neck_win[0] = st->neck_win[1];
            st->neck_win[1] = st->neck_win[2];
            st->neck_win[2] = cm2;
        }
        st->neck_last_layer = layer1;
        if (st->neck_win_n == 3) {
            double m3 = sgauto_median3(st->neck_win[0], st->neck_win[1], st->neck_win[2]);
            if (st->neck_min_cm2 <= 0.0 || m3 < st->neck_min_cm2)
                st->neck_min_cm2 = m3;
        }
    }
    eff_neck = st->neck_min_cm2 > 0.4 ? st->neck_min_cm2 : 0.4;
    if (!in_raft && geom_valid && st->neck_min_cm2 > 0.0 && cm2 > eff_neck)
        st->neck_ratio = cm2 / eff_neck;
    else
        st->neck_ratio = 1.0;
    st->f_neck = sgauto_clampd(1.0 - 0.08 * (st->neck_ratio > 2.0 ? st->neck_ratio - 2.0 : 0.0), 0.55, 1.0);
}

/* Effective simultaneously-peeling front area (cm^2):
 *   - Removes the legacy double peak_band * A^0.75 cut.
 *   - Small parts (<= 6 cm^2) fit inside a single peel front (full area).
 *   - Larger cross-sections scale linearly at 0.75 slope above 6 cm^2, taking max with peak_band_cm2. */
static double sgauto_eff_peel_cm2(double cm2, double peak_band_cm2, double max_isl_cm2)
{
    double area_eff, front;
    (void)max_isl_cm2;
    if (cm2 <= 0.05 && peak_band_cm2 <= 0.05)
        return 0.0;
    if (cm2 <= 0.05)
        return peak_band_cm2;
    area_eff = cm2 <= 6.0 ? cm2 : (6.0 + 0.75 * (cm2 - 6.0));
    front = peak_band_cm2 > area_eff ? peak_band_cm2 : area_eff;
    if (front > cm2)
        front = cm2;
    return front > 0.0 ? front : 0.0;
}

/* Dynamic per-layer peel force limit (g) with buoyancy offset peak_min, custom cap, f_neck derating, and safe clamps */
static int sgauto_limit_g_ex(double stress_g, double lim_max, int geom_valid,
                             double cm2, double peak_band_cm2, double max_isl_cm2,
                             double peak_min, double f_neck, double *eff_cm2_out)
{
    double stress = sgauto_clampd(stress_g, (double)SGAUTO_STRESS_MIN, (double)SGAUTO_STRESS_MAX);
    double pmin = peak_min > 50.0 ? peak_min : 180.0;
    double lmax = lim_max >= 400.0 ? lim_max : (SP_LCD_AREA_CM2 < 160.0 ? 5000.0 : 8000.0);
    double lim_min = pmin + stress * 3.5;
    double eff = 0.0, fn = sgauto_clampd(f_neck, 0.55, 1.0), raw_lim;
    int rounded;
    if (lim_min < 400.0)
        lim_min = 400.0;
    if (lim_min > lmax)
        lim_min = lmax;
    if (!geom_valid) {
        if (eff_cm2_out) *eff_cm2_out = 0.0;
        raw_lim = pmin + stress * 8.5;
        raw_lim = sgauto_clampd(raw_lim, lim_min, lmax);
        return ((int)(raw_lim + 5.0) / 10) * 10;
    }
    eff = sgauto_eff_peel_cm2(cm2, peak_band_cm2, max_isl_cm2);
    if (eff_cm2_out)
        *eff_cm2_out = eff;
    raw_lim = pmin + stress * eff * fn;
    raw_lim = sgauto_clampd(raw_lim, lim_min, lmax);
    rounded = ((int)(raw_lim + 5.0) / 10) * 10;
    if (rounded < 100)
        rounded = 100;
    return rounded;
}

/* Dynamic per-layer peel force limit (g) with buoyancy offset peak_min, f_neck derating, and safe clamps */
static int sgauto_limit_g_neck(const struct sgauto_cfg *cfg, int geom_valid,
                               double cm2, double peak_band_cm2, double max_isl_cm2,
                               double peak_min, double f_neck, double *eff_cm2_out)
{
    double stress = (double)sgauto_stress_g(cfg);
    int pre = cfg ? cfg->preset : SGAUTO_PRESET_BALANCED;
    double lim_max = sgauto_lim_max_g(pre);
    return sgauto_limit_g_ex(stress, lim_max, geom_valid, cm2, peak_band_cm2, max_isl_cm2,
                             peak_min, f_neck, eff_cm2_out);
}

static int __attribute__((unused)) sgauto_limit_g(const struct sgauto_cfg *cfg, int geom_valid,
                          double cm2, double peak_band_cm2, double max_isl_cm2,
                          double peak_min, double *eff_cm2_out)
{
    return sgauto_limit_g_neck(cfg, geom_valid, cm2, peak_band_cm2, max_isl_cm2,
                               peak_min, 1.0, eff_cm2_out);
}

/* Auto-N raft detector: returns 1 while still in base/raft phase, 0 once transitioned to normal print */
static int sgauto_update_raft(struct sgauto_state *st, int layer1, int bot_layers,
                              double z_mm, int geom_valid, double cm2, double max_isl_cm2, int isl_cnt)
{
    int min_base = (bot_layers > 0 ? bot_layers : 4) + 4;
    int cand = 0;
    if (min_base < 6) min_base = 6;
    int consecutive = st->raft_last_layer > 0 && layer1 == st->raft_last_layer + 1;
    if (st->raft_done)
        return 0;
    if (layer1 <= 0)
        return 1;
    /* Idempotent per layer: ta_prepare_layer() runs in both WAIT and LIFT on the same layer */
    if (layer1 <= st->raft_last_layer)
        return 1;
    if (!consecutive)
        st->raft_low_run = 0;
    st->raft_last_layer = layer1;
    /* Never override the effective bottom/transition interval. */
    if (layer1 > min_base && (z_mm >= 2.2 || layer1 > 45)) {
        st->raft_done = 1;
        st->raft_end_layer = layer1 > 1 ? layer1 - 1 : 1;
        return 0;
    }
    if (geom_valid && cm2 > st->raft_peak_cm2)
        st->raft_peak_cm2 = cm2;
    if (geom_valid && max_isl_cm2 > st->raft_peak_isl)
        st->raft_peak_isl = max_isl_cm2;
    if (layer1 <= min_base) {
        st->raft_low_run = 0;
        return 1;
    }
    if (geom_valid) {
        int area_drop = (st->raft_peak_cm2 >= 2.0 && cm2 < st->raft_peak_cm2 * 0.50);
        int isl_drop = (st->raft_peak_isl >= 1.5 && max_isl_cm2 > 0.0 && max_isl_cm2 < st->raft_peak_isl * 0.45);
        int sup_forest = (st->raft_peak_isl >= 2.0 && max_isl_cm2 > 0.0 && max_isl_cm2 < 0.8 && isl_cnt >= 8);
        if (area_drop || isl_drop || sup_forest)
            cand = 1;
        else if (z_mm >= 1.2)
            cand = 1; /* raftless solid part printed directly on plate: smoothly exit base at ~1.2 mm */
    } else if (z_mm >= 1.2 || layer1 > min_base + 8) {
        cand = 1;
    }
    if (cand) {
        st->raft_low_run++;
        if (st->raft_low_run >= 2) {
            if (consecutive && geom_valid && st->raft_peak_cm2 >= 2.0 &&
                cm2 < st->raft_peak_cm2 * 0.50)
                st->raft_jump_layer = layer1;
            st->raft_done = 1;
            st->raft_end_layer = layer1 > 1 ? layer1 - 1 : 1;
            return 0;
        }
    } else {
        st->raft_low_run = 0;
    }
    return 1;
}

/* Extract speed-invariant viscous drainage tail half-life (ms) starting +0.3 s past peak
 * from sgwait.c 100 ms/bin waveform (skips 0..0.3 s mechanical/inertial braking drop).
 * Sets *censored_out = 1 when the waveform ended before reaching half of +0.3 s force.
 * Sets *r500_out = -1.0 when the +0.5 s bin is absent.
 * Returns -1.0 when signal is too weak or no sample exists past +0.3 s. */
static double sgauto_wait_tail_ms_ex(const int *bins, int nbins, double *r500_out, int *censored_out)
{
    int pi = 0, pk = 0, ntail, i;
    double hold_sum = 0.0;
    int hold_cnt = 0;

    if (r500_out)
        *r500_out = -1.0;
    if (censored_out)
        *censored_out = 0;
    if (!bins || nbins < 4)
        return -1.0;
    for (i = 0; i < nbins; i++) {
        if (bins[i] > pk) {
            pk = bins[i];
            pi = i;
        }
    }
    if (pk < 40)
        return -1.0;
    ntail = nbins - pi;
    if (ntail < 4)
        return -1.0;
    if (r500_out && ntail > 5) {
        for (i = 5; i < ntail && i < 8; i++) {
            hold_sum += (double)(bins[pi + i] > 0 ? bins[pi + i] : 0);
            hold_cnt++;
        }
        *r500_out = hold_cnt > 0 ? sgauto_clampd((hold_sum / hold_cnt) / (double)pk, 0.0, 1.5) : -1.0;
    }
    /* Pure viscous tail from +0.3 s (bin pi + 3) */
    if (bins[pi + 3] >= 15) {
        double v0 = (double)bins[pi + 3];
        double half = v0 * 0.5;
        if (ntail <= 4)
            return -1.0; /* no sample past +0.3 s */
        for (i = 4; i < ntail; i++) {
            double cv = (double)bins[pi + i];
            if (cv <= half) {
                double pv = (double)bins[pi + i - 1];
                double denom = pv - cv;
                double frac = denom > 0.0 ? sgauto_clampd((pv - half) / denom, 0.0, 1.0) : 0.0;
                return ((double)(i - 4) + frac) * 100.0;
            }
        }
        if (censored_out)
            *censored_out = 1;
        return (double)(ntail - 4) * 100.0;
    }
    /* Strong initial squish (>= 250 g) that drained completely within 0.3 s -> genuinely thin */
    if (pk >= 250 && (ntail <= 4 || bins[pi + 4] < 10))
        return 0.0;
    return -1.0;
}

static inline double sgauto_wait_tail_ms(const int *bins, int nbins, double *r500_out)
{
    return sgauto_wait_tail_ms_ex(bins, nbins, r500_out, NULL);
}

static int sgauto_visc_classify(int prev_cls, int visc_n, double idx)
{
    const double h = 0.06;
    if (visc_n < 2)
        return SGAUTO_VISC_LEARNING;
    if (prev_cls == SGAUTO_VISC_THIN)
        return idx >= 0.80 + h ? (idx >= 1.30 + h ? SGAUTO_VISC_VISCOUS : SGAUTO_VISC_NORMAL) : SGAUTO_VISC_THIN;
    if (prev_cls == SGAUTO_VISC_NORMAL) {
        if (idx < 0.80 - h) return SGAUTO_VISC_THIN;
        if (idx >= 1.75 + h) return SGAUTO_VISC_HEAVY;
        if (idx >= 1.30 + h) return SGAUTO_VISC_VISCOUS;
        return SGAUTO_VISC_NORMAL;
    }
    if (prev_cls == SGAUTO_VISC_VISCOUS) {
        if (idx >= 1.75 + h) return SGAUTO_VISC_HEAVY;
        if (idx < 1.30 - h) return idx < 0.80 - h ? SGAUTO_VISC_THIN : SGAUTO_VISC_NORMAL;
        return SGAUTO_VISC_VISCOUS;
    }
    if (prev_cls == SGAUTO_VISC_HEAVY) {
        if (idx < 1.75 - h) return idx < 1.30 - h ? SGAUTO_VISC_NORMAL : SGAUTO_VISC_VISCOUS;
        return SGAUTO_VISC_HEAVY;
    }
    if (idx < 0.80) return SGAUTO_VISC_THIN;
    if (idx < 1.30) return SGAUTO_VISC_NORMAL;
    if (idx < 1.75) return SGAUTO_VISC_VISCOUS;
    return SGAUTO_VISC_HEAVY;
}

/* Always-on Squish Viscosity Index estimator (runs in both Manual and Full Auto).
 * Combines inertial-free drainage tail half-life (t_tail from +0.3 s) and +0.5 s hold/peak ratio,
 * normalized by effective hydraulic drainage chord d_eff = min(chord_mm, sqrt(100 * max_isl_cm2))
 * when chord_mm > 0.5 (separates solid monoliths from thin-walled hollow shells), with suction-cup
 * veto, step-down ledge guard, and separate low-Z vs body calibration. */
static void sgauto_update_viscosity_ex(struct sgauto_state *st, int in_raft, double z_mm,
                                       double cm2, double max_isl_cm2, int suction_state,
                                       double squish_g, double squish_hold_g, double wait_s,
                                       const int *wait_bins, int wait_nbins, double chord_mm)
{
    double r500 = -1.0;
    int t_tail_censored = 0;
    double t_tail = sgauto_wait_tail_ms_ex(wait_bins, wait_nbins, &r500, &t_tail_censored);
    double sq_s = sgauto_sq_scale();
    int is_lowz = in_raft || (z_mm >= 0.0 && z_mm < 5.0);
    int has_geom = (chord_mm > 0.5);
    double d_eff = 0.0, d_c = 20.0;
    int step_down = 0;

    if (squish_g > 0.0)
        st->last_squish_g = squish_g;

    if (has_geom) {
        double d_isl = max_isl_cm2 > 0.1 ? sgauto_sqrt(100.0 * max_isl_cm2) : chord_mm;
        double prev_env = st->visc_deff_env;
        d_eff = (d_isl > 0.5 && d_isl < chord_mm) ? d_isl : chord_mm;
        d_c = sgauto_clampd(d_eff, 6.0, 55.0);
        if (!in_raft) {
            st->visc_deff_env = (prev_env > 0.0 && prev_env * 0.90 > d_c) ? (prev_env * 0.90) : d_c;
            if (prev_env > 1.35 * d_c)
                step_down = 1;
        }
    }

    /* A raft is useful for settling but must not train the resin estimate.
     * Ignore isolated splashes and windows too short to show a slow tail. */
    st->slow_tail = 0.0;
    if (is_lowz && suction_state < 2 && squish_g >= 500.0 * sq_s && r500 > 0.35 &&
        (!t_tail_censored || t_tail >= 800.0)) {
        st->slow_tail = sgauto_clampd((t_tail - 400.0) / 500.0, 0.0, 1.0) *
                        sgauto_clampd((r500 - 0.35) / 0.20, 0.0, 1.0);
    }

    /* Never mistake an unvented suction cup for thick resin */
    if (suction_state >= 2)
        return;

    if (in_raft)
        return;

    if (is_lowz) {
        /* Post-raft Low-Z regime (Z < 5 mm): build-plate proximity inflates squeeze-film
         * relaxation even for thin resins, so use conservative low-Z normalization and cap
         * at 1.80x until clean body samples (Z >= 5 mm) arrive. */
        if (has_geom && t_tail == 0.0 && (max_isl_cm2 < 5.0 || d_eff < 18.0))
            t_tail = -1.0;
        if (st->visc_body_n == 0 && t_tail >= 0.0 && (!t_tail_censored || t_tail >= 800.0) &&
            squish_g >= 500.0 * sq_s) {
            double v_inst;
            if (has_geom) {
                double t_sq = 0.41 * d_c * d_c;
                double t_ref_lz = sgauto_sqrt(400.0 * 400.0 + t_sq * t_sq);
                double v_t = sgauto_clampd(0.35 + 0.65 * (t_tail / t_ref_lz), 0.55, 1.80);
                double v_r = r500 >= 0.0 ? sgauto_clampd(0.35 + 0.65 * (r500 / 0.46), 0.55, 1.80) : v_t;
                v_inst = sgauto_clampd(0.65 * v_t + 0.35 * v_r, 0.55, 1.80);
            } else {
                double v_t = sgauto_clampd(0.55 + t_tail / 1350.0, 0.55, 1.80);
                double v_r = r500 >= 0.0 ? sgauto_clampd(0.55 + r500 / 0.72, 0.55, 1.80) : v_t;
                double v_w = wait_s > 0.5 ? sgauto_clampd(0.60 + wait_s / 25.0, 0.60, 1.80) : v_t;
                v_inst = sgauto_clampd(0.60 * v_t + 0.30 * v_r + 0.10 * v_w, 0.55, 1.80);
            }
            st->visc_idx = (st->visc_n == 0) ? v_inst : (0.78 * st->visc_idx + 0.22 * v_inst);
            st->visc_tail_ms = (st->visc_n == 0) ? t_tail : (0.78 * st->visc_tail_ms + 0.22 * t_tail);
            if (r500 >= 0.0)
                st->visc_r500 = (st->visc_n == 0) ? r500 : (0.78 * st->visc_r500 + 0.22 * r500);
            st->visc_n++;
            st->visc_cls = sgauto_visc_classify(st->visc_cls, st->visc_n, st->visc_idx);
        }
        return;
    }

    /* Clean body regime (Z >= 5 mm or unknown Z outside raft) */
    {
        double ref_a = max_isl_cm2 >= 0.5 ? max_isl_cm2 : (cm2 >= 0.5 ? cm2 : 0.0);
        double v_inst = -1.0;

        /* On small islands (d_eff < 18 mm or max_isl < 5 cm^2), even normal/viscous resins drain
         * below the +0.3 s inertial gate, so sub-100 ms / 0 ms tails carry no viscosity signal. */
        if (has_geom && (d_eff < 18.0 || max_isl_cm2 < 5.0) &&
            (t_tail == 0.0 || (t_tail >= 0.0 && t_tail < 100.0 && (r500 < 0.0 || r500 < 0.015))))
            t_tail = -1.0;

        if (!step_down && t_tail >= 0.0 && (!t_tail_censored || t_tail >= 800.0) && squish_g >= 200.0 * sq_s) {
            if (has_geom) {
                /* Geometry-independent v2.2 path: quadrature sum of mechanical relaxation floor
                 * and Stefan squeeze-film drainage (~d_eff^2), calibrated on 12K/16K towers + shells. */
                double t_sq = 0.41 * d_c * d_c;
                double t_ref = sgauto_sqrt(170.0 * 170.0 + t_sq * t_sq);
                double r_sq = 0.00021 * d_c * d_c;
                double r_ref = sgauto_sqrt(0.05 * 0.05 + r_sq * r_sq);
                double v_t = sgauto_clampd(0.30 + 0.70 * (t_tail / t_ref), 0.55, 2.50);
                double v_r = r500 >= 0.0 ? sgauto_clampd(0.30 + 0.70 * (r500 / r_ref), 0.55, 2.50) : v_t;
                double w_r = sgauto_clampd((d_c - 10.0) / 20.0, 0.0, 0.30);
                v_inst = sgauto_clampd((1.0 - w_r) * v_t + w_r * v_r, 0.55, 2.50);
            } else {
                /* Legacy path when chord_mm is unavailable */
                double v_t = sgauto_clampd(0.55 + t_tail / 420.0, 0.55, 2.50);
                double v_r = r500 >= 0.0 ? sgauto_clampd(0.55 + r500 / 0.30, 0.55, 2.50) : v_t;
                double v_w = wait_s > 0.2 ? sgauto_clampd(0.60 + wait_s / 5.0, 0.60, 2.50) : 1.0;
                v_inst = 0.60 * v_t + 0.30 * v_r + 0.10 * v_w;
                if (ref_a >= 0.5 && squish_hold_g > 0.0) {
                    double stress = squish_hold_g / ref_a;
                    if (stress > 120.0) {
                        double v_s = sgauto_clampd(0.55 + stress / 110.0, 0.55, 2.50);
                        if (v_s > v_inst)
                            v_inst = 0.70 * v_inst + 0.30 * v_s;
                    }
                }
                v_inst = sgauto_clampd(v_inst, 0.55, 2.50);
            }
            st->visc_tail_ms = (st->visc_body_n == 0) ? t_tail : (0.82 * st->visc_tail_ms + 0.18 * t_tail);
            if (r500 >= 0.0)
                st->visc_r500 = (st->visc_body_n == 0) ? r500 : (0.82 * st->visc_r500 + 0.18 * r500);
        } else if (!wait_bins && ref_a >= 0.5 && (squish_hold_g >= 0.0 || squish_g > 15.0 || wait_s > 0.3)) {
            /* Legacy fallback when wait_bins waveform is unavailable */
            double v_sq = 1.0, v_w = 1.0;
            if (squish_hold_g >= 0.0)
                v_sq = 0.55 + (squish_hold_g / ref_a) / 110.0;
            else if (squish_g > 0.0)
                v_sq = 0.55 + (squish_g / ref_a) / 180.0;
            v_sq = sgauto_clampd(v_sq, 0.55, 2.50);
            if (wait_s > 0.2)
                v_w = sgauto_clampd(0.60 + wait_s / 6.0, 0.60, 2.50);
            v_inst = sgauto_clampd(0.65 * v_sq + 0.35 * v_w, 0.55, 2.50);
        }

        if (v_inst > 0.0) {
            if (st->visc_n == 0)
                st->visc_idx = v_inst;
            else if (st->visc_body_n == 0)
                st->visc_idx = 0.50 * st->visc_idx + 0.50 * v_inst; /* smooth handoff from low-Z */
            else
                st->visc_idx = 0.82 * st->visc_idx + 0.18 * v_inst;
            st->visc_n++;
            st->visc_body_n++;
            if (st->visc_body_n == 4)
                st->visc_base = st->visc_idx;
            st->visc_cls = sgauto_visc_classify(st->visc_cls, st->visc_n, st->visc_idx);
            if (st->visc_idx >= 1.30 && st->visc_cls >= SGAUTO_VISC_VISCOUS) {
                if (st->visc_thick_run < 999)
                    st->visc_thick_run++;
            } else {
                st->visc_thick_run = 0;
            }
        }
    }
}

static inline void sgauto_update_viscosity(struct sgauto_state *st, int in_raft, double z_mm,
                                           double cm2, double max_isl_cm2, int suction_state,
                                           double squish_g, double squish_hold_g, double wait_s,
                                           const int *wait_bins, int wait_nbins)
{
    sgauto_update_viscosity_ex(st, in_raft, z_mm, cm2, max_isl_cm2, suction_state,
                               squish_g, squish_hold_g, wait_s, wait_bins, wait_nbins, 0.0);
}

/* Post-layer feedback update: FEP stretch/lag EMA and Resin Viscosity Index EMA */
static void sgauto_update_feedback(struct sgauto_state *st, int in_raft, int kind,
                                   int geom_valid, double cm2, double max_isl_cm2,
                                   double geom_deg, double sep_deg, int reb_lost,
                                   int suction_state, double squish_g, double squish_hold_g,
                                   double wait_s)
{
    if (in_raft)
        return;
    /* FEP stretch / lag tracker: EMA of (sep_deg - geom_deg) on clean solid non-suction peels */
    if (!reb_lost && kind == 0 && geom_valid && cm2 >= 1.0 && suction_state < 2 &&
        geom_deg >= 35.0 && sep_deg > 10.0) {
        double lag = sgauto_clampd(sep_deg - geom_deg, -5.0, 35.0);
        st->fep_lag_deg = (st->fep_n == 0) ? lag : (0.82 * st->fep_lag_deg + 0.18 * lag);
        st->fep_n++;
    }
    if (reb_lost) {
        st->reb_clean = 0;
        if (st->reb_lost_cnt < 10)
            st->reb_lost_cnt++;
    } else if (st->reb_lost_cnt && kind == 0 && geom_valid && suction_state < 2) {
        if (++st->reb_clean >= 6) {
            st->reb_lost_cnt--;
            st->reb_clean = 0;
        }
    } else {
        st->reb_clean = 0;
    }
    /* Viscosity update (skipped when caller already ran sgauto_update_viscosity with wait_bins) */
    if (squish_g > 0.0 || squish_hold_g >= 0.0 || wait_s > 0.3)
        sgauto_update_viscosity(st, in_raft, -1.0, cm2, max_isl_cm2, suction_state,
                                squish_g, squish_hold_g, wait_s, NULL, 0);
}

/* Waveform Scanner closed-loop feedback: 2-layer debounce before escalating, gradual decay on clean layers.
 * curve_flags bits match sgcurve.h: 1 = M-peak, 8 = Chatter, 16 = Plateau. */
static void sgauto_update_wave_valid(struct sgauto_state *st, int in_raft, int curve_flags,
                                      int release_valid, int wait_valid)
{
    if (in_raft)
        return;
    /* 1. Double-peak ("M") hydraulic wave in Retract/Wait -> widen soft-landing Return */
    if (!wait_valid) {
        st->wave_mpeak_run = st->wave_mpeak_ok = 0;
    } else if (curve_flags & 1) {
        st->wave_mpeak_run++;
        st->wave_mpeak_ok = 0;
        if (st->wave_mpeak_run >= 2 && st->wave_mpeak_lvl < 2) {
            st->wave_mpeak_lvl++;
            st->wave_mpeak_run = 0;
        }
    } else {
        st->wave_mpeak_run = 0;
        if (st->wave_mpeak_lvl > 0 && ++st->wave_mpeak_ok >= 4) {
            st->wave_mpeak_lvl--;
            st->wave_mpeak_ok = 0;
        }
    }
    if (!release_valid) {
        st->wave_plat_run = st->wave_plat_ok = 0;
        st->wave_chat_run = st->wave_chat_ok = 0;
        return;
    }
    /* 2. Flat suction/FEP plateau (>= 33 deg) -> add win_deg margin + calm Release S1 */
    if (curve_flags & 16) {
        st->wave_plat_run++;
        st->wave_plat_ok = 0;
        if (st->wave_plat_run >= 2 && st->wave_plat_lvl < 2) {
            st->wave_plat_lvl++;
            st->wave_plat_run = 0;
        }
    } else {
        st->wave_plat_run = 0;
        if (st->wave_plat_lvl > 0 && ++st->wave_plat_ok >= 6) {
            st->wave_plat_lvl--;
            st->wave_plat_ok = 0;
        }
    }
    /* 3. High-frequency chatter / support snapping -> reduce Release S1 to damp oscillation */
    if (curve_flags & 8) {
        st->wave_chat_run++;
        st->wave_chat_ok = 0;
        if (st->wave_chat_run >= 2 && st->wave_chat_lvl < 2) {
            st->wave_chat_lvl++;
            st->wave_chat_run = 0;
        }
    } else {
        st->wave_chat_run = 0;
        if (st->wave_chat_lvl > 0 && ++st->wave_chat_ok >= 4) {
            st->wave_chat_lvl--;
            st->wave_chat_ok = 0;
        }
    }
}

/* Compute idle preview policy for WebGUI display when no print is active */
static void sgauto_compute_idle(struct sgauto_state *st, const struct sgauto_cfg *cfg, double peak_min)
{
    int pre = cfg ? cfg->preset : SGAUTO_PRESET_BALANCED;
    double stress = (double)sgauto_stress_g(cfg);
    double pmin = peak_min > 50.0 ? peak_min : 180.0;
    double lim_min = pmin + stress * 3.5;
    double lim_max = sgauto_lim_max_g(pre);
    if (lim_min < 400.0) lim_min = 400.0;
    st->cur_layer = 0;
    st->flags = (cfg && cfg->on) ? SGAUTO_F_ON : 0;
    st->neck_ratio = 1.0;
    st->f_neck = 1.0;
    st->eff_peel_cm2 = 8.5;
    st->peak_band_cm2 = 0.0;
    st->new_area_cm2 = 0.0;
    st->lim_eff = ((int)(sgauto_clampd(pmin + stress * 8.5, lim_min, lim_max) + 5.0) / 10) * 10;
    st->rel_s1_ds = pre == 0 ? 72 : pre == 2 ? 128 : 100;
    st->rel_s2_ds = pre == 0 ? 120 : pre == 2 ? 144 : 140;
    st->ret_s1_ds = pre == 0 ? 120 : pre == 2 ? 144 : 140;
    st->ret_s2_ds = pre == 0 ? 42 : pre == 2 ? 68 : 56;
    st->ret_ang_deg = 30;
    st->min_deg = pre == 0 ? 48 : 45;
    st->win_deg = pre == 0 ? 14.0 : pre == 2 ? 9.0 : 11.0;
    st->rebound_pct = pre == 0 ? 40.0 : pre == 2 ? 32.0 : 35.0;
    st->dw_grad = pre == 0 ? 2.5 : pre == 2 ? 4.5 : 3.5;
    st->dw_win = pre == 0 ? 0.6 : pre == 2 ? 0.4 : 0.5;
    st->dw_min = pre == 0 ? 0.7 : pre == 2 ? 0.4 : 0.5;
    st->dw_max = pre == 2 ? 30.0 : 45.0;
}

/* Use the completed release, never the Wait preview. Limit the next start
 * after all DL adjustments (including jumpstart and anti-windup). */
static void sgauto_release_result(struct sgauto_state *st, double start, int abnormal, int clean)
{
    if (abnormal)
        st->recovery = 4;
    else if (clean && st->recovery > 0)
        st->recovery--;
    if (st->recovery && start >= 10.0)
        st->recovery_s1 = start;
}

static double sgauto_guard_start(const struct sgauto_state *st, double start)
{
    return st->recovery && st->recovery_s1 >= 10.0 && start > st->recovery_s1
           ? st->recovery_s1 : start;
}

static int sgauto_snap_allowed(const struct sgauto_state *st)
{
    return !st->recovery && st->last_squish_g < 3500.0 * sgauto_sq_scale() &&
           !(st->flags & (SGAUTO_F_RAFT | SGAUTO_F_SUC_GUARD | SGAUTO_F_OVERHANG));
}

/* Compute complete per-layer effective policy for active printing */
static void sgauto_compute_layer(struct sgauto_state *st, const struct sgauto_cfg *cfg,
                                 const struct sgauto_in *in)
{
    int pre = cfg ? cfg->preset : SGAUTO_PRESET_BALANCED;
    int in_raft, fl = (cfg && cfg->on) ? SGAUTO_F_ON : 0;
    double eff_cm2 = 0.0, visc = st->visc_n >= 2 ? st->visc_idx : 1.0;
    double y_ref, lever, win_base, win_scale, fep_add = 0.0, reb, min_d;
    double r1, r2, t1, t2;
    double recovery = st->recovery * 0.25;

    struct sgauto_state preview;
    if (in->preview)
        preview = *st;
    /* Keep the existing four-layer buffer, or the real transition if longer. */
    int base = in->bot_layers + (in->trans_layers > 4 ? in->trans_layers - 4 : 0);
    in_raft = sgauto_update_raft(in->preview ? &preview : st, in->layer1, base, in->z_mm,
                                in->geom_valid, in->cm2, in->max_isl_cm2, in->isl_cnt);
    /* Lookahead 2.5D exact raft-exit: latch ahead of time (window drops it once reached) and exit immediately on the first post-raft layer */
    if (!in->preview && in->la_raft_exit > 0 && st->la_raft_exit_1 == 0 &&
        in->la_raft_exit + 1 > in->bot_layers + in->trans_layers)
        st->la_raft_exit_1 = in->la_raft_exit + 1;
    {
        int eff_la_exit1 = st->la_raft_exit_1 > 0 ? st->la_raft_exit_1
                         : ((in->la_raft_exit > 0 && in->la_raft_exit + 1 > in->bot_layers + in->trans_layers)
                            ? in->la_raft_exit + 1 : 0);
        if (in_raft && eff_la_exit1 > 0 && in->layer1 >= eff_la_exit1 &&
            in->layer1 > in->bot_layers + in->trans_layers) {
            struct sgauto_state *rst = in->preview ? &preview : st;
            rst->raft_done = 1;
            rst->raft_end_layer = in->layer1 - 1;
            rst->raft_jump_layer = in->layer1;
            in_raft = 0;
        }
    }
    if (in->layer1 <= in->bot_layers + in->trans_layers)
        in_raft = 1;
    if (in_raft)
        fl |= SGAUTO_F_RAFT;

    st->cur_layer = in->layer1;
    st->peak_band_cm2 = in->geom_valid ? in->peak_band_cm2 : 0.0;
    st->new_area_cm2 = in->geom_valid ? in->new_area_cm2 : 0.0;
    sgauto_update_neck(st, in->layer1, in_raft, in->geom_valid, in->cm2, in->preview);
    /* Lookahead 2.5D support-neck pre-arming (SGLA_F_NECK_AHEAD = 1u<<1) before body flares */
    if (!in_raft && (in->la_flags & 2u) && st->f_neck > 0.85)
        st->f_neck = 0.85;
    st->lim_eff = sgauto_limit_g_neck(cfg, in->geom_valid, in->cm2, in->peak_band_cm2,
                                      in->max_isl_cm2, in->peak_min, st->f_neck, &eff_cm2);
    st->eff_peel_cm2 = eff_cm2;

    /* New overhang/bridge, suction cup, and support-neck guards on normal layers */
    if (!in_raft && in->geom_valid && in->new_area_cm2 >= 1.5)
        fl |= SGAUTO_F_OVERHANG;
    if (in->suction_state == 2)
        fl |= SGAUTO_F_SUC_GUARD;
    if (!in_raft && st->f_neck < 0.99)
        fl |= SGAUTO_F_NECK_GUARD;

    /* Tilt Speeds: Release S1 feed-forward, Release S2 (vfast), Return 2-stage (Stefan 1/h^3 landing) */
    double sq_s = sgauto_sq_scale();
    double ret_solid_u = 1.0;
    if (!in_raft && in->geom_valid && in->suction_state < 2) {
        ret_solid_u = sgauto_clampd((in->max_isl_cm2 - 1.0) / 4.0, 0.0, 1.0);
        /* Low-Z plate proximity guard: near the FEP (Z < 5 mm), smoothly blend build-plate
         * squeeze-film damping by viscosity and previous squish (no binary 3000 g / 10 cm^2 step). */
        if (in->z_mm >= 0.0 && in->z_mm < 5.0) {
            double v_u = sgauto_clampd((visc - 1.20) / 0.30, 0.0, 1.0);
            double sq_u = sgauto_clampd((st->last_squish_g - 1400.0 * sq_s) / (1000.0 * sq_s), 0.0, 1.0);
            double drv = v_u > sq_u ? v_u : sq_u;
            double z_w = sgauto_clampd(5.0 - in->z_mm, 0.0, 1.0);
            double z_prox = z_w * drv;
            if (z_prox > ret_solid_u)
                ret_solid_u = z_prox;
        }
        /* Smooth post-raft low-Z guard on medium/large parts even before viscosity EMA warms up */
        if (in->z_mm >= 0.0 && in->z_mm < 3.5 && in->cm2 > 4.0) {
            double z_u = sgauto_clampd((3.5 - in->z_mm) / 1.5, 0.0, 1.0);
            double a_u = sgauto_clampd((in->cm2 - 4.0) / 8.0, 0.0, 1.0);
            double pr_u = 0.75 * z_u * a_u;
            if (pr_u > ret_solid_u)
                ret_solid_u = pr_u;
        }
    }
    if (in_raft) {
        r1 = pre == 0 ? 24.0 : pre == 2 ? 36.0 : 30.0;
        r2 = pre == 0 ? 72.0 : pre == 2 ? 108.0 : 90.0;
        t1 = 100.0;
        t2 = pre == 0 ? 26.0 : pre == 2 ? 34.0 : 30.0;
    } else {
        double base_r1 = sgauto_base_r1_ds(pre);
        double t2_light = pre == 0 ? 72.0 : pre == 2 ? 128.0 : 108.0;
        double t2_solid = pre == 0 ? 42.0 : pre == 2 ? 68.0 : 56.0;
        r1 = base_r1;
        if (visc > 1.35) {
            r1 *= sgauto_clampd(1.0 - (visc - 1.35) * 0.22, 0.72, 1.0);
            fl |= SGAUTO_F_VISC_SLOW;
        }
        if (in->suction_state == 2 && r1 > 20.0)
            r1 = 20.0;
        if ((fl & SGAUTO_F_OVERHANG) && r1 > 24.0)
            r1 = 24.0;
        if (st->neck_ratio >= 3.5) {
            double nc = base_r1 * st->f_neck;
            if (nc < 22.0) nc = 22.0;
            if (r1 > nc) r1 = nc;
        }
        r2 = pre == 0 ? 120.0 : pre == 2 ? 144.0 : 140.0;
        t1 = pre == 0 ? 120.0 : pre == 2 ? 144.0 : 140.0;
        t2 = t2_light + ret_solid_u * (t2_solid - t2_light);
        if (st->raft_done && st->raft_end_layer > 0 &&
            in->layer1 > st->raft_end_layer && in->layer1 <= st->raft_end_layer + 4) {
            double raft_r2 = pre == 0 ? 72.0 : pre == 2 ? 108.0 : 90.0;
            double raft_t2 = pre == 0 ? 26.0 : pre == 2 ? 34.0 : 30.0;
            double ramp = (double)(in->layer1 - st->raft_end_layer) / 4.0;
            double blended_r2 = raft_r2 + ramp * (r2 - raft_r2);
            double blended = raft_t2 + ramp * (t2 - raft_t2);
            if (blended_r2 < r2)
                r2 = blended_r2;
            if (blended < t2)
                t2 = blended;
        }
    }
    /* Viscosity compensation on Release S2 and Return S2 soft landing */
    if (visc > 1.35) {
        double v_scale = sgauto_clampd(1.0 - (visc - 1.35) * 0.30, 0.65, 1.0);
        r2 *= v_scale;
        fl |= SGAUTO_F_VISC_SLOW;
    }
    if (ret_solid_u > 0.0) {
        double v_lo = st->last_squish_g > 1800.0 * sq_s ? 1.0 : 0.85;
        double v_clamped = sgauto_clampd(visc, v_lo, 2.20);
        t2 /= (1.0 + ret_solid_u * (v_clamped - 1.0));
    }
    /* Closed-loop squish guard: throttle Return S2 directly (2200*sq_s for Z <= 4 mm, fading to 3500*sq_s at Z = 5 mm) */
    {
        double sq_hi = 3500.0 * sq_s;
        double sq_thr = sq_hi;
        if (in->z_mm >= 0.0 && in->z_mm < 5.0)
            sq_thr = (3500.0 - 1300.0 * sgauto_clampd(5.0 - in->z_mm, 0.0, 1.0)) * sq_s;
        if (!in_raft && st->last_squish_g > sq_thr) {
            t2 *= sgauto_clampd(sq_thr / st->last_squish_g, 0.45, 1.0);
            if (in->z_mm >= 0.0 && in->z_mm < 5.0 && st->last_squish_g > sq_hi) {
                double u = sgauto_clampd((st->last_squish_g - sq_hi) / (2000.0 * sq_s), 0.0, 1.0);
                double cap = pre == 0 ? 72.0 : pre == 2 ? 108.0 : 90.0;
                if (r2 > cap)
                    r2 -= (r2 - cap) * u;
            }
        }
    }
    if (in->geom_valid && in->max_isl_cm2 > 8.0) {
        double iu = sgauto_clampd((in->max_isl_cm2 - 8.0) / 4.0, 0.0, 1.0);
        t2 *= 1.0 - 0.18 * iu;
    }
    if (in->suction_state == 2 && t2 > 24.0)
        t2 = 24.0;
    /* Waveform closed-loop corrections (debounced M-peak, Plateau, Chatter) */
    {
        double ra = 20.0 + ret_solid_u * 10.0;
        double sq_hi = 3500.0 * sq_s;
        int ret_ang;
        if (!in_raft && ret_solid_u <= 0.05 && in->z_mm >= 5.0 &&
            st->last_squish_g < 400.0 * sq_s && visc <= 1.25 && in->suction_state < 2) {
            ra = pre == 0 ? 18.0 : 16.0;
        } else if ((ret_solid_u > 0.0 || st->last_squish_g > sq_hi) &&
            (visc > 1.35 || st->last_squish_g > sq_hi ||
             (in->z_mm >= 0.0 && in->z_mm < 5.0 && ret_solid_u >= 0.5))) {
            double ra_add = (visc > 1.35 ? (visc - 1.35) * 10.0 : 0.0) +
                            (st->last_squish_g > sq_hi ? 4.0 : 0.0) +
                            (in->z_mm >= 0.0 && in->z_mm < 5.0 ? 4.0 : 0.0);
            ra += sgauto_clampd(ra_add, 0.0, 6.0);
        }
        ret_ang = sgauto_even_speed(ra, 16, 36);
        if (!in_raft && st->wave_mpeak_lvl > 0) {
            ret_ang += 10 * st->wave_mpeak_lvl;
            if (ret_ang > 60) ret_ang = 60;
            t2 *= (st->wave_mpeak_lvl == 1 ? 0.88 : 0.78);
            fl |= SGAUTO_F_WAVE_ADJ;
        }
        if (!in_raft && st->wave_plat_lvl > 0) {
            r1 *= (st->wave_plat_lvl == 1 ? 0.88 : 0.78);
            fl |= SGAUTO_F_WAVE_ADJ;
        }
        if (!in_raft && st->wave_chat_lvl > 0) {
            r1 *= (st->wave_chat_lvl == 1 ? 0.85 : 0.72);
            fl |= SGAUTO_F_WAVE_ADJ;
        }
        if (st->recovery) {
            r2 -= (r2 - 50.0 > 0.0 ? r2 - 50.0 : 0.0) * recovery;
            fl |= SGAUTO_F_WAVE_ADJ;
        }
        st->rel_s1_ds = sgauto_even_speed(r1, 10, 144);
        st->rel_s2_ds = sgauto_even_speed(r2, 40, 144);
        st->ret_s1_ds = sgauto_even_speed(t1, 60, 144);
        st->ret_s2_ds = sgauto_even_speed(t2, 14, ret_solid_u < 0.99 ? 128 : 72);
        st->ret_ang_deg = ret_ang;
    }

    /* Dynamic Tilt: physical reflow-gap min_deg (same R_mm / (0.077 * LCD_MM_H * lever) crank model as sgpeel.c),
     * hinge-lever + FEP compensated win_deg, SNR rebound % */
    y_ref = (in->geom_valid && in->max_isl_ymax > 0.0) ? in->max_isl_ymax : (in->geom_valid ? in->ymax : 0.6);
    y_ref = sgauto_clampd(y_ref, 0.0, 1.0);
    lever = 1.0 - 0.68 * y_ref; /* matches sp_hinge_lever_y: 1.00 front -> 0.32 hinge */
    min_d = pre == 0 ? 48.0 : 44.0;
    if (in->geom_valid && in->cm2 > 0.001) {
        double isl = in->max_isl_cm2 > 0.0 ? in->max_isl_cm2 : in->cm2;
        double r_mm = 5.641895835477563 * sgauto_sqrt(isl);
        double h_need = 0.15 + 0.045 * r_mm;
        double h_max = 0.077 * SGAUTO_LCD_MM_H * lever;
        double frac, gdeg;
        if (visc > 1.20)
            h_need *= 1.0 + 0.25 * sgauto_clampd(visc - 1.20, 0.0, 1.0);
        frac = h_max > 0.01 ? (h_need / h_max) : 1.0;
        gdeg = frac >= 0.96 ? 130.0 : sgauto_acos_deg(1.0 - 1.766044443118978 * frac);
        if (gdeg > min_d)
            min_d = gdeg;
    } else if (visc > 1.20) {
        min_d += 6.0 * (visc - 1.20);
    }
    st->min_deg = (int)(sgauto_clampd(min_d + 12.0 * recovery, 42.0, 130.0) + 0.5);

    win_base = pre == 0 ? 14.0 : pre == 2 ? 9.0 : 11.0;
    win_scale = sgauto_clampd(0.70 + 0.30 / lever, 1.0, 1.55);
    if (st->fep_n >= 4 && st->fep_lag_deg > 6.0)
        fep_add += sgauto_clampd((st->fep_lag_deg - 6.0) * 0.60, 0.0, 8.0);
    if (st->reb_lost_cnt >= 2)
        fep_add += sgauto_clampd((double)st->reb_lost_cnt * 1.5, 0.0, 6.0);
    if (fep_add >= 2.0)
        fl |= SGAUTO_F_FEP_BOOST;
    st->win_deg = win_base * win_scale + fep_add + 8.0 * recovery + (in->suction_state == 2 ? 5.0 : 0.0) +
                  (!in_raft ? 4.0 * (double)st->wave_plat_lvl : 0.0);
    st->win_deg = (double)((int)(sgauto_clampd(st->win_deg, 8.0, 28.0) * 2.0 + 0.5)) * 0.5;

    reb = pre == 0 ? 40.0 : pre == 2 ? 32.0 : 35.0;
    if (in->nfloor_g > 0.0 && st->lim_eff > 100) {
        double snr_reb = (in->nfloor_g * 6.0 / (double)st->lim_eff) * 100.0;
        if (snr_reb > reb)
            reb = snr_reb;
    }
    st->rebound_pct = (double)((int)(sgauto_clampd(reb, 30.0, 55.0) + 0.5));

    /* Dynamic Wait: shared Auto-N raft phase, sensor-rate-aware sliding window, noise-floor guarded grad */
    {
        int slow_gauge = (in->gauge_hz > 0 && in->gauge_hz < 15);
        if (in_raft) {
            /* Raft adhesion is critical regardless of preset: all presets share Delicate
             * settle thresholds, hold window, and max wait so base layers always seat fully. */
            double dwg = 5.5;
            double dwg_hi = 9.5;
            if (in->geom_valid && in->cm2 > 10.0)
                dwg += (in->cm2 - 10.0) * 0.10;
            if (in->nfloor_g > 0.0 && in->nfloor_g * 2.2 > dwg)
                dwg = in->nfloor_g * 2.2;
            st->dw_grad = (double)((int)(sgauto_clampd(dwg, 4.0, dwg_hi) * 20.0 + 0.5)) / 20.0;
            st->dw_win = slow_gauge ? 1.0 : 0.8;
            st->dw_min = 2.0;
            st->dw_max = 60.0;
        } else {
            /* Calibrated solid-wall dw_grad (Etap 0 blooming test @ 40 Hz):
             *   Delicate: 2.5..3.6 g / 0.6 s (4.2..6.0 g/s, Band 1 matte ref)
             *   Balanced: 3.5..5.0 g / 0.5 s (7.0..10.0 g/s, Band 1..2)
             *   Fast:     4.5..6.0 g / 0.4 s (11.2..15.0 g/s, Band 2 zero-blooming) */
            double dwg = pre == 0 ? 2.5 : pre == 2 ? 4.5 : 3.5;
            double dww = slow_gauge ? (pre == 0 ? 1.2 : 1.0) : (pre == 0 ? 0.6 : pre == 2 ? 0.4 : 0.5);
            double dwm = slow_gauge ? (pre == 0 ? 1.2 : 1.0) : (pre == 0 ? 0.7 : pre == 2 ? 0.4 : 0.5);
            double dwmx = pre == 2 ? 30.0 : 45.0;
            double dwg_hi = pre == 0 ? 3.6 : pre == 2 ? 6.0 : 5.0;
            double dwg_cap = dwg_hi;
            double dwg_noise_hi;
            if (visc > 1.30) {
                double vu = sgauto_clampd((visc - 1.30) / 0.15, 0.0, 1.0);
                /* On 40 Hz, only widen dw_win/dw_min for larger islands (>= 2..6 cm^2) where
                 * slow Stefan drainage benefits from longer noise averaging; small islands
                 * settle sharply and should not pay +0.5 s/layer on tall miniature prints. */
                double v_area_u = (!in->geom_valid || slow_gauge) ? 1.0
                                : sgauto_clampd((in->max_isl_cm2 - 2.0) / 4.0, 0.0, 1.0);
                double vw = pre == 2 ? (slow_gauge ? 1.0 : 0.6) : (slow_gauge ? 1.5 : 1.0);
                double v_dwm = pre == 2 ? 0.2 : 0.5;
                double v_dwmx = pre == 2 ? 45.0 : 60.0;
                if (vw > dww)
                    dww += (vw - dww) * vu * v_area_u;
                dwm += v_dwm * vu * v_area_u;
                if (v_dwmx > dwmx)
                    dwmx += (v_dwmx - dwmx) * vu;
            }
            if (pre != 2 && in->geom_valid && in->max_isl_cm2 > 6.0) {
                double iu = sgauto_clampd((in->max_isl_cm2 - 6.0) / 4.0, 0.0, 1.0);
                double add = sgauto_clampd((in->max_isl_cm2 - 10.0) * 0.06, 0.3, 1.5);
                dwm += add * iu;
            }
            if (in->geom_valid && in->cm2 > 3.0)
                dwg += (in->cm2 - 3.0) * (pre == 2 ? 0.14 : pre == 0 ? 0.10 : 0.12);
            dwg = sgauto_clampd(dwg, 1.5, dwg_hi);
            /* Geometry-Aware Wait: pure support islands (max_isl < 0.5 cm^2, fading to 1.0 cm^2)
             * have ~20x lower lateral outflow velocity than solid walls — relax dw_grad so
             * post-raft low-Z support layers do not stall, while staying <= Band 3 (30 g/s Fast,
             * 20 g/s Balanced, ~13 g/s Delicate) from the blooming calibration block. */
            if (in->geom_valid && in->suction_state < 2 && in->max_isl_cm2 < 1.0) {
                double sup_u = sgauto_clampd((1.0 - in->max_isl_cm2) / 0.5, 0.0, 1.0);
                double sup_mult = 1.0 + sup_u * (pre == 0 ? 1.2 : pre == 2 ? 1.65 : 1.5);
                double sup_cap = (pre == 0) ? 8.0 : (pre == 2) ? 12.0 : 10.0;
                dwg_cap = dwg_hi + (sup_cap - dwg_hi) * sup_u;
                dwg = sgauto_clampd(dwg * sup_mult, dwg, dwg_cap);
                dwg_noise_hi = sup_cap;
            } else {
                dwg_noise_hi = dwg_cap + 1.5;
            }
            if (in->nfloor_g > 0.0 && in->nfloor_g * 2.2 > dwg)
                dwg = sgauto_clampd(in->nfloor_g * 2.2, dwg, dwg_noise_hi);
            st->dw_grad = (double)((int)(dwg * 20.0 + 0.5)) / 20.0;
            st->dw_win = (double)((int)(sgauto_clampd(dww, 0.4, 3.0) * 10.0 + 0.5)) / 10.0;
            st->dw_min = (double)((int)(sgauto_clampd(dwm, 0.4, 6.0) * 10.0 + 0.5)) / 10.0;
            st->dw_max = dwmx;
        }
    }

    if (st->slow_tail > 0.0 && in->suction_state < 2 &&
        (in_raft || (in->z_mm >= 0.0 && in->z_mm < 5.0))) {
        /* Grow the window without relaxing the allowed change in grams.
         * Do not stack with a longer viscosity-based window. */
        double target = 0.5 + 0.7 * st->slow_tail;
        if (target > st->dw_win)
            st->dw_win = (double)((int)(target * 10.0 + 0.5)) / 10.0;
        if (st->dw_min < st->dw_win)
            st->dw_min = st->dw_win;
    }
    st->flags = fl;
}

#endif
