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

#define SGAUTO_PRESET_DELICATE 0   /* 220 g/cm^2: fragile miniatures, light supports, brittle resin */
#define SGAUTO_PRESET_BALANCED 1   /* 340 g/cm^2: everyday standard & ABS-like resins */
#define SGAUTO_PRESET_TOUGH    2   /* 480 g/cm^2: fast mode — sturdy supports, ABS-like/tough resin */

#define SGAUTO_STRESS_MIN      80
#define SGAUTO_STRESS_MAX      700

#define SGAUTO_F_ON            1   /* Full Auto active */
#define SGAUTO_F_RAFT          2   /* Auto-N: currently in base/raft phase */
#define SGAUTO_F_FEP_BOOST     4   /* FEP stretch / reb_lost compensation active */
#define SGAUTO_F_SUC_GUARD     8   /* Confirmed suction cup guard active */
#define SGAUTO_F_OVERHANG      16  /* New overhang/bridge pre-slowdown active */
#define SGAUTO_F_VISC_SLOW     32  /* High resin viscosity limiting Return S2 / Release S2 */
#define SGAUTO_F_WAVE_ADJ      64  /* Waveform scanner closed-loop auto-correction active */

struct sgauto_cfg {
    int on;          /* 0 = Manual, 1 = Full Auto overlay */
    int preset;      /* 0 = Delicate, 1 = Balanced, 2 = Tough */
    int stress_g;    /* 0 = preset default (220/340/480), else custom 80..700 g/cm^2 */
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
};

struct sgauto_state {
    /* Auto-N raft detector */
    int raft_done;           /* 1 = raft -> supports/body transition latched */
    int raft_end_layer;      /* 1-based layer where raft phase ended */
    int raft_jump_layer;     /* actual observed transition, never a late enable */
    int raft_low_run;        /* consecutive post-raft candidate layers (debounce >= 2) */
    int raft_last_layer;     /* last 1-based layer evaluated (prevents wait+lift double-count) */
    double raft_peak_cm2;    /* max area observed during early raft layers */
    double raft_peak_isl;    /* max island observed during early raft layers */

    /* FEP stretch / lag tracker */
    double fep_lag_deg;      /* EMA of (sep_deg - geom_deg) on clean solid non-suction layers */
    int fep_n;               /* sample count */
    int reb_lost_cnt, reb_clean; /* decay one loss per six healthy releases */

    /* Resin Viscosity Index */
    double visc_idx;         /* 1.0 = standard resin, <0.75 thin, >1.35 thick/cold */
    int visc_n;              /* sample count */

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

static double sgauto_pow075(double x)
{
    double s;
    if (x <= 0.0)
        return 0.0;
    s = sgauto_sqrt(x);
    return sgauto_sqrt(x * s);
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
        return 340;
    if (c->preset == SGAUTO_PRESET_DELICATE) return 220;
    if (c->preset == SGAUTO_PRESET_TOUGH)    return 480;
    return 340;
}

static void sgauto_state_reset(struct sgauto_state *st)
{
    memset(st, 0, sizeof *st);
    st->visc_idx = 1.0;
    st->lim_eff = 1800;
    st->rel_s1_ds = 70;
    st->rel_s2_ds = 128;
    st->ret_s1_ds = 136;
    st->ret_s2_ds = 44;
    st->ret_ang_deg = 50;
    st->min_deg = 45;
    st->win_deg = 12.0;
    st->rebound_pct = 35.0;
    st->dw_grad = 3.5;
    st->dw_win = 1.0;
    st->dw_min = 1.0;
    st->dw_max = 45.0;
}

/* Effective simultaneously-peeling front area (cm^2):
 *   - Uses peak_band_cm2 (~28-30 mm Y-front window) so multi-row full plates peel sequentially
 *     without inflating the force limit, while side-by-side rows in the same Y band sum naturally.
 *   - Pinpoint support forests (max_isl < 0.20 cm^2) use at least 0.5 cm^2 of front.
 *   - Large solid monoliths (max_isl > 4 cm^2) scale sub-linearly (A^0.75) so wide flat slabs stay
 *     gently controlled instead of ripping the FEP. */
static double sgauto_eff_peel_cm2(double cm2, double peak_band_cm2, double max_isl_cm2)
{
    double front, eff;
    if (cm2 <= 0.05 && peak_band_cm2 <= 0.05)
        return 0.0;
    front = peak_band_cm2 > 0.05 ? peak_band_cm2 : cm2;
    if (cm2 > 0.05) {
        double cap_cm2 = cm2 < 20.0 ? cm2 : 20.0;
        if (cap_cm2 * 0.70 > front)
            front = cap_cm2 * 0.70;
        if (front > cm2)
            front = cm2;
    }
    if (max_isl_cm2 > 0.0 && max_isl_cm2 < 0.20) {
        /* Support forests: hundreds of tips peel together across the front half */
        eff = front > 0.5 ? front : 0.5;
        return eff;
    }
    if (max_isl_cm2 > 4.0) {
        double mono_part = max_isl_cm2 < front ? max_isl_cm2 : front;
        double rest = front - mono_part;
        double mono_eff = 4.0 * sgauto_pow075(mono_part / 4.0);
        eff = mono_eff + 0.85 * rest;
    } else {
        eff = front;
    }
    return eff > 0.0 ? eff : 0.0;
}

/* Dynamic per-layer peel force limit (g) with buoyancy offset peak_min and safe mechanical clamps */
static int sgauto_limit_g(const struct sgauto_cfg *cfg, int geom_valid,
                          double cm2, double peak_band_cm2, double max_isl_cm2,
                          double peak_min, double *eff_cm2_out)
{
    double stress = (double)sgauto_stress_g(cfg);
    double pmin = peak_min > 50.0 ? peak_min : 180.0;
    double lim_min = pmin + stress * 3.0;
    double lim_max = SP_LCD_AREA_CM2 < 160.0 ? 4500.0 : 6000.0;
    double eff = 0.0, raw_lim;
    int rounded;
    if (lim_min < 350.0)
        lim_min = 350.0;
    if (!geom_valid) {
        if (eff_cm2_out) *eff_cm2_out = 0.0;
        raw_lim = pmin + stress * 8.5;
        raw_lim = sgauto_clampd(raw_lim, lim_min, lim_max);
        return ((int)(raw_lim + 5.0) / 10) * 10;
    }
    eff = sgauto_eff_peel_cm2(cm2, peak_band_cm2, max_isl_cm2);
    if (eff_cm2_out)
        *eff_cm2_out = eff;
    raw_lim = pmin + stress * eff;
    raw_lim = sgauto_clampd(raw_lim, lim_min, lim_max);
    rounded = ((int)(raw_lim + 5.0) / 10) * 10;
    if (rounded < 100)
        rounded = 100;
    return rounded;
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
    /* Resin Viscosity Index: combines hydraulic squish stress (g/cm^2) and settling duration */
    {
        double ref_a = max_isl_cm2 >= 0.5 ? max_isl_cm2 : (cm2 >= 0.5 ? cm2 : 0.0);
        if (ref_a >= 0.5 && (squish_hold_g >= 0.0 || squish_g > 15.0 || wait_s > 0.3)) {
            double v_sq = 1.0, v_w = 1.0, v_inst;
            if (squish_hold_g >= 0.0)
                v_sq = 0.55 + (squish_hold_g / ref_a) / 110.0;
            else if (squish_g > 0.0)
                v_sq = 0.55 + (squish_g / ref_a) / 180.0;
            v_sq = sgauto_clampd(v_sq, 0.55, 2.50);
            if (wait_s > 0.2)
                v_w = sgauto_clampd(0.60 + wait_s / 6.0, 0.60, 2.50);
            v_inst = sgauto_clampd(0.65 * v_sq + 0.35 * v_w, 0.55, 2.50);
            st->visc_idx = (st->visc_n == 0) ? v_inst : (0.80 * st->visc_idx + 0.20 * v_inst);
            st->visc_n++;
        }
    }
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
    double lim_min = pmin + stress * 3.0;
    double lim_max = SP_LCD_AREA_CM2 < 160.0 ? 4500.0 : 6000.0;
    if (lim_min < 350.0) lim_min = 350.0;
    st->cur_layer = 0;
    st->flags = (cfg && cfg->on) ? SGAUTO_F_ON : 0;
    st->eff_peel_cm2 = 8.5;
    st->peak_band_cm2 = 0.0;
    st->new_area_cm2 = 0.0;
    st->lim_eff = ((int)(sgauto_clampd(pmin + stress * 8.5, lim_min, lim_max) + 5.0) / 10) * 10;
    st->rel_s1_ds = pre == 0 ? 50 : pre == 2 ? 100 : 70;
    st->rel_s2_ds = pre == 0 ? 108 : pre == 2 ? 144 : 128;
    st->ret_s1_ds = pre == 0 ? 120 : pre == 2 ? 144 : 136;
    st->ret_s2_ds = pre == 0 ? 36 : pre == 2 ? 56 : 44;
    st->ret_ang_deg = 50;
    st->min_deg = pre == 0 ? 48 : 45;
    st->win_deg = pre == 0 ? 14.0 : pre == 2 ? 9.0 : 11.0;
    st->rebound_pct = pre == 0 ? 40.0 : pre == 2 ? 32.0 : 35.0;
    st->dw_grad = pre == 0 ? 2.8 : pre == 2 ? 4.5 : 3.5;
    st->dw_win = pre == 0 ? 1.2 : pre == 2 ? 0.5 : 1.0;
    st->dw_min = pre == 0 ? 1.4 : pre == 2 ? 0.5 : 1.0;
    st->dw_max = pre == 2 ? 30.0 : 45.0;
}

/* Compute complete per-layer effective policy for active printing */
static void sgauto_compute_layer(struct sgauto_state *st, const struct sgauto_cfg *cfg,
                                 const struct sgauto_in *in)
{
    int pre = cfg ? cfg->preset : SGAUTO_PRESET_BALANCED;
    int in_raft, fl = (cfg && cfg->on) ? SGAUTO_F_ON : 0;
    double eff_cm2 = 0.0, visc = st->visc_n > 0 ? st->visc_idx : 1.0;
    double y_ref, lever, win_base, win_scale, fep_add = 0.0, reb, min_d;
    double r1, r2, t1, t2;

    struct sgauto_state preview;
    if (in->preview)
        preview = *st;
    /* Keep the existing four-layer buffer, or the real transition if longer. */
    int base = in->bot_layers + (in->trans_layers > 4 ? in->trans_layers - 4 : 0);
    in_raft = sgauto_update_raft(in->preview ? &preview : st, in->layer1, base, in->z_mm,
                                in->geom_valid, in->cm2, in->max_isl_cm2, in->isl_cnt);
    if (in->layer1 <= in->bot_layers + in->trans_layers)
        in_raft = 1;
    if (in_raft)
        fl |= SGAUTO_F_RAFT;

    st->cur_layer = in->layer1;
    st->peak_band_cm2 = in->geom_valid ? in->peak_band_cm2 : 0.0;
    st->new_area_cm2 = in->geom_valid ? in->new_area_cm2 : 0.0;
    st->lim_eff = sgauto_limit_g(cfg, in->geom_valid, in->cm2, in->peak_band_cm2,
                                 in->max_isl_cm2, in->peak_min, &eff_cm2);
    st->eff_peel_cm2 = eff_cm2;

    /* New overhang/bridge pre-guard on normal layers */
    if (!in_raft && in->geom_valid && in->new_area_cm2 >= 1.5)
        fl |= SGAUTO_F_OVERHANG;
    if (in->suction_state == 2)
        fl |= SGAUTO_F_SUC_GUARD;

    /* Tilt Speeds: Release S1 ceiling, Release S2 (vfast), Return 2-stage (fast -> smooth ramp 1..5 cm^2 -> soft landing) */
    double ret_solid_u = 1.0;
    if (!in_raft && in->geom_valid && in->suction_state < 2)
        ret_solid_u = sgauto_clampd((in->max_isl_cm2 - 1.0) / 4.0, 0.0, 1.0);
    if (in_raft) {
        r1 = pre == 0 ? 24.0 : pre == 2 ? 36.0 : 30.0;
        r2 = pre == 0 ? 72.0 : pre == 2 ? 108.0 : 90.0;
        t1 = 100.0;
        t2 = pre == 0 ? 26.0 : pre == 2 ? 34.0 : 30.0;
    } else {
        double t2_light = pre == 0 ? 60.0 : pre == 2 ? 120.0 : 84.0;
        double t2_solid = pre == 0 ? 36.0 : pre == 2 ? 56.0 : 44.0;
        r1 = pre == 0 ? 50.0 : pre == 2 ? 100.0 : 70.0;
        r2 = pre == 0 ? 108.0 : pre == 2 ? 144.0 : 128.0;
        t1 = pre == 0 ? 120.0 : pre == 2 ? 144.0 : 136.0;
        t2 = t2_light + ret_solid_u * (t2_solid - t2_light);
    }
    /* Viscosity compensation on Release S2 and Return S2 soft landing */
    if (visc > 1.35) {
        double v_scale = sgauto_clampd(1.0 - (visc - 1.35) * 0.30, 0.65, 1.0);
        r2 *= v_scale;
        fl |= SGAUTO_F_VISC_SLOW;
    }
    if (ret_solid_u > 0.0) {
        double v_clamped = sgauto_clampd(visc, 0.85, 2.20);
        t2 /= (1.0 + ret_solid_u * (v_clamped - 1.0));
    }
    if (in->geom_valid && in->max_isl_cm2 >= 12.0)
        t2 *= 0.82;
    if (in->suction_state == 2 && t2 > 24.0)
        t2 = 24.0;
    /* Waveform closed-loop corrections (debounced M-peak, Plateau, Chatter) */
    {
        int ret_ang = sgauto_even_speed(20.0 + ret_solid_u * 30.0, 20, 50);
        if (!in_raft && st->wave_mpeak_lvl > 0) {
            ret_ang += 10 * st->wave_mpeak_lvl;
            if (ret_ang > 80) ret_ang = 80;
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
        st->rel_s1_ds = sgauto_even_speed(r1, 10, 144);
        st->rel_s2_ds = sgauto_even_speed(r2, 40, 144);
        st->ret_s1_ds = sgauto_even_speed(t1, 60, 144);
        st->ret_s2_ds = sgauto_even_speed(t2, 14, ret_solid_u < 0.99 ? 128 : 72);
        st->ret_ang_deg = ret_ang;
    }

    /* Dynamic Tilt: reflow-aware min_deg, hinge-lever + FEP compensated win_deg, SNR rebound % */
    min_d = pre == 0 ? 48.0 : 44.0;
    if (in->geom_valid && in->max_isl_cm2 > 2.0) {
        double isl_cap = in->max_isl_cm2 > 30.0 ? 30.0 : in->max_isl_cm2;
        min_d += 0.45 * isl_cap;
    }
    if (visc > 1.20)
        min_d += 6.0 * (visc - 1.20);
    st->min_deg = (int)(sgauto_clampd(min_d, 42.0, 75.0) + 0.5);

    y_ref = (in->geom_valid && in->max_isl_ymax > 0.0) ? in->max_isl_ymax : (in->geom_valid ? in->ymax : 0.6);
    y_ref = sgauto_clampd(y_ref, 0.0, 1.0);
    lever = 1.0 - 0.68 * y_ref; /* matches sp_hinge_lever_y: 1.00 front -> 0.32 hinge */
    win_base = pre == 0 ? 14.0 : pre == 2 ? 9.0 : 11.0;
    win_scale = sgauto_clampd(0.70 + 0.30 / lever, 1.0, 1.55);
    if (st->fep_n >= 4 && st->fep_lag_deg > 6.0)
        fep_add += sgauto_clampd((st->fep_lag_deg - 6.0) * 0.60, 0.0, 8.0);
    if (st->reb_lost_cnt >= 2)
        fep_add += sgauto_clampd((double)st->reb_lost_cnt * 1.5, 0.0, 6.0);
    if (fep_add >= 2.0)
        fl |= SGAUTO_F_FEP_BOOST;
    st->win_deg = win_base * win_scale + fep_add + (in->suction_state == 2 ? 5.0 : 0.0) +
                  (!in_raft ? 4.0 * (double)st->wave_plat_lvl : 0.0);
    st->win_deg = (double)((int)(sgauto_clampd(st->win_deg, 8.0, 28.0) * 2.0 + 0.5)) * 0.5;

    reb = pre == 0 ? 40.0 : pre == 2 ? 32.0 : 35.0;
    if (in->nfloor_g > 0.0 && st->lim_eff > 100) {
        double snr_reb = (in->nfloor_g * 6.0 / (double)st->lim_eff) * 100.0;
        if (snr_reb > reb)
            reb = snr_reb;
    }
    st->rebound_pct = (double)((int)(sgauto_clampd(reb, 30.0, 55.0) + 0.5));

    /* Dynamic Wait: shared Auto-N raft phase, noise-floor guarded grad, viscosity/island min & max */
    if (in_raft) {
        st->dw_grad = 6.5;
        st->dw_win = pre == 2 ? 0.5 : 1.0;
        st->dw_min = pre == 2 ? 1.0 : 2.0;
        st->dw_max = pre == 2 ? 20.0 : 25.0;
    } else {
        double dwg = pre == 0 ? 2.8 : pre == 2 ? 4.5 : 3.5;
        double dww = pre == 0 ? 1.2 : pre == 2 ? 0.5 : 1.0;
        double dwm = pre == 0 ? 1.4 : pre == 2 ? 0.5 : 1.0;
        double dwmx = pre == 2 ? 30.0 : 45.0;
        if (visc > 1.45) {
            if (pre != 2) {
                dww = dww < 1.5 ? 1.5 : dww;
                dwm += 0.6;
            }
            dwmx = pre == 2 ? 45.0 : 60.0;
        }
        if (pre != 2 && in->geom_valid && in->max_isl_cm2 >= 10.0) {
            double add = sgauto_clampd((in->max_isl_cm2 - 10.0) * 0.06, 0.3, 1.5);
            dwm += add;
        }
        if (in->geom_valid && in->cm2 > 3.0)
            dwg += (in->cm2 - 3.0) * 0.20;
        if (in->nfloor_g > 0.0 && in->nfloor_g * 2.2 > dwg)
            dwg = in->nfloor_g * 2.2;
        {
            double dwg_hi = pre == 0 ? 4.5 : pre == 2 ? 8.0 : 6.0;
            st->dw_grad = (double)((int)(sgauto_clampd(dwg, 1.5, dwg_hi) * 20.0 + 0.5)) / 20.0;
        }
        st->dw_win = (double)((int)(sgauto_clampd(dww, 0.5, 3.0) * 10.0 + 0.5)) / 10.0;
        st->dw_min = (double)((int)(sgauto_clampd(dwm, 0.5, 6.0) * 10.0 + 0.5)) / 10.0;
        st->dw_max = dwmx;
    }

    st->flags = fl;
}

#endif
