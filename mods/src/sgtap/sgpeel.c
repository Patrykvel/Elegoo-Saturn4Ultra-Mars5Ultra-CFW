/*
 * sgpeel.c - Unified Peel & Separation Detector (Option A: shared by Dynamic Lift & Dynamic Tilt).
 *
 * #included by sgtap.c before sgtilt.c (which executes the fq6630 hardware stop, Dynamic Lift
 * vfast switch, and axis->cur_steps sync), and unit-tested standalone on host (sgpeeltest.c).
 *
 * Zero libm dependency (uses tiny pure-C sqrt / acos helpers).
 *
 * How it works on every release move (0..140 deg eccentric crank rotation):
 *   1. Feed-forward Geometry Gate from sglayer.c (row 0 = front dropping edge, row MAX = rear vat hinge):
 *        - Switchable On/Off (vis_mode: 0 = Off, 1 = On).
 *        - Multi-part layers (zones >= 2 or missing image): gates both vfast and stop until theta_geom
 *          so an early front-part peel never accelerates or stops before the rear hinge object peels.
 *        - Single-part layers (zones == 1): scales only the no-peel angle by hinge lever arm (1 / lever)
 *          to protect small rear-hinge supports from premature 20 deg cutoff, while keeping vfast_gate = 0
 *          for real force peaks so single-part layers are NEVER artificially slowed down.
 *   2. Unified Separation Detector (drives BOTH Dynamic Lift and Dynamic Tilt):
 *        - Tracks layer_min_g (most negative force) and peak_deg (angle of peak).
 *        - Separation confirmed (peak_sep = 1) when:
 *            a) -layer_min_g >= peak_min (calibrated 0.27 * plate_g or SG_PEEL_PEAKMIN),
 *            b) SP_DL_NRISE consecutive samples held above rebound_pct (cfg.rebound_pct, default 35%).
 *        - No-peel confirmed (nopeel = 1) when deg >= nopeel_deg and -layer_min_g < peak_min.
 *        - Dynamic Lift vfast (bit 1) fires once when (peak_sep || nopeel), deg >= vfast_gate,
 *          and !sec_pull (recording vfast_deg = sep_deg).
 *   3. Dynamic Tilt early-stop (bit 0):
 *        - Suppressed on base/transition layers (1-based layer <= cfg.base_layers -> full 140 deg stroke).
 *        - Otherwise fires once after separation (vfast_fired == 1), at:
 *            deg >= max(gate_deg, sep_deg + cfg.win_deg)   (win_deg = Follow-through angle)
 *        - Live secondary-pull guard holds braking if a >150 g deeper pull occurs during follow-through.
 */
#ifndef SGPEEL_C
#define SGPEEL_C

#include <stdint.h>
#include <string.h>

#define SP_MAX_DEG    140.0
#define SP_STOP_MARGIN 6.0   /* minimum angle before 140 deg to bother braking (matches sgtilt.c) */
#define SP_CRANK_140  1.766044443118978 /* 1 - cos(140 deg) */
#ifndef SG_GAUGE_CS1237
#define SG_GAUGE_CS1237 0
#endif
#ifndef SG_GAUGE_K_DEFAULT
#define SG_GAUGE_K_DEFAULT (SG_GAUGE_CS1237 ? 400.0 : 100.33)
#endif
#ifndef SG_PEEL_PEAKMIN
#define SG_PEEL_PEAKMIN 100.0
#endif
#if defined(SG_LCD_MM_W) && defined(SG_LCD_MM_H)
#define SP_LCD_AREA_CM2   ((SG_LCD_MM_W * SG_LCD_MM_H) / 100.0)
#define SP_LCD_MM_H       SG_LCD_MM_H
#else
#define SP_LCD_AREA_CM2   250.0
#define SP_LCD_MM_H       122.88
#endif
#define SP_DL_PEAKMIN     SG_PEEL_PEAKMIN   /* per-target fallback buoyancy-clearing peel threshold (g) */
#define SP_PLATE_BUOY_K   0.27              /* submerged buoyancy wave + margin vs dry build-plate weight */
#define SP_PEAKMIN_LO     80.0              /* lower clamp for plate-derived peel threshold (g) */
#define SP_PEAKMIN_HI     800.0             /* upper clamp for plate-derived peel threshold (g) */
#define SP_DL_NRISE       (SG_GAUGE_CS1237 ? 4 : 2) /* 40 Hz CS1237: 4 samples (~100 ms); 5 Hz UART: 2 samples (~400 ms) */
#define SP_DL_NOPEEL      20.0              /* base deg with < peak_min = no peel at front edge */

#define SP_BRAKE_DEFF_INIT 1400.0           /* deg/s^2 seed (first shortened layer lead ~1.6 deg @ 72 deg/s, avoids 4.5 deg undershoot) */
#define SP_BRAKE_DEFF_MIN  40.0
#define SP_BRAKE_DEFF_MAX  4000.0           /* 12K TMC5130 stops from 75 deg/s in ~0.7 deg (~4000 deg/s^2) */
#define SP_BRAKE_LEAD_K    0.85             /* under-predict slightly so we never stop short */
#define SP_BRAKE_LEAD_MAX  24.0
#define SP_BRAKE_MIN_TRIG  24.0             /* hard floor before braking lead may fire */

struct sp_cfg {
    int on;            /* 0 = OFF (observe-only), 1 = active dynamic tilt shortening */
    int min_deg;       /* hard minimum tilt angle for normal layers (40..130, default 45) */
    int base_deg;      /* fixed 140 (full stroke on base layers; kept for 9-field wire compatibility) */
    int base_layers;   /* 1-based layer count running full 140 deg stroke (0..999, synced with Layer switch N) */
    double win_deg;    /* follow-through angle after separation in degrees (0..40, default 12.0) */
    double rebound_pct;     /* rebound % from peel peak required for separation (10..80, default 35.0) */
    double band_g;     /* legacy reserved field (0.0) */
    int vis_mode;      /* Geometry gate: 0 = Off, 1 = On (smart hinge protection) */
    int geom_pct;      /* fixed 100 (kept for 9-field wire compatibility) */
    int snap;          /* 0 = off (default), 1 = final 12 deg high-speed vfast snap-off burst before brake */
    int auto_min;      /* 1 = minimum angle follows the part size (sp_auto_gate); 0 = min_deg alone */
};

struct sp_geom {
    int valid;             /* 1 = decoded layer image available */
    double cm2;            /* lit area cm^2 */
    double ymin;           /* front-most lit row [0..1] */
    double ymax;           /* rear-most lit row [0..1] (closest to vat hinge) */
    int zones;             /* distinct front-to-back object bands */
    double chord_mm;       /* area-weighted contiguous chord width (mm, 0 = legacy/unknown) */
    double mono;           /* monolith factor [0..1] (0 = thin supports/islands, 1 = solid monolith) */
    int auto_slow;         /* 1 = Auto-Slow transition active on this layer (extra Geometry Gate guard) */
    double max_island_cm2; /* largest single connected island area (cm^2, 0 = legacy/unknown) */
    int island_count;      /* number of distinct connected islands (0 = legacy/unknown) */
    double max_island_ymax;/* rear-most row [0..1] of largest island (0 = legacy/unknown) */
    double max_cav_cm2;    /* largest closed black cavity area (cm^2, 0 = none/unknown) */
    double tot_cav_cm2;    /* total closed black cavity area (cm^2) */
    double max_cav_ymax;   /* rear-most row [0..1] of largest closed cavity [0..1] */
    int cav_cnt;           /* number of closed interior cavities */
    int suction_state;     /* 0 = none, 1 = vented cavity, 2 = confirmed active suction cup */
    int suction_protect;   /* 1 = Suction Cup Protection active */
};

#define SP_SUC_MIN_CAV_CM2  0.50   /* single closed cavity floor (~8 mm dia) */
#define SP_SUC_TOT_CAV_CM2  0.80   /* multi-cavity combined floor */
#define SP_SUC_CLEAR_CM2    0.30   /* immediate clear below this cavity area */

/* Hybrid Suction Cup classifier: combines RLE closed-cavity geometry with 40 Hz gauge stress
 * and retract squish/wait decay so vented hollow parts never false-alarm while real unvented
 * suction cups trigger after 2 consecutive confirmed layers. */
struct sp_suc {
    double ema_stress;     /* running EMA of normal non-cavity peel stress (g/cm^2) */
    double ema_sq_stress;  /* running EMA of normal non-cavity squish stress (g/cm^2) */
    double ema_wait_s;     /* running EMA of normal non-cavity wait duration (s) */
    int ema_n;             /* non-cavity peel baseline layer count */
    int sq_n;              /* non-cavity squish/wait baseline layer count */
    int hit_run;           /* consecutive layers with cavity + physical suction signal */
    int clear_run;         /* consecutive cavity layers with normal physical readings */
    int state;             /* 0 = none, 1 = vented, 2 = confirmed suction cup */
    int alerted;           /* 1 = once-per-print suction cup alert already emitted */
    int trigger_kind;      /* 1 = peel stress, 2 = hydraulic squish/wait, 3 = both */
    int first_layer;       /* 1-based layer where state first reached 2 */
    double first_cav;      /* cavity area (cm^2) at confirmation */
    double first_stress;   /* peel stress (g/cm^2) at confirmation */
    double first_sq;       /* retract squish (g) at confirmation */
    double first_wait;     /* wait duration (s) at confirmation */
};

static void sp_suc_reset(struct sp_suc *s)
{
    memset(s, 0, sizeof *s);
}

static int sp_suc_update(struct sp_suc *s, int layer1, int base_layers,
                         double cm2, double max_isl_cm2,
                         double max_cav_cm2, double tot_cav_cm2,
                         double peak_g, double peak_min,
                         double squish_g, double wait_s, double ema_wait_s, int wait_max)
{
    double stress = (cm2 >= 0.2 && peak_g > 0.0) ? (peak_g / cm2) : 0.0;
    double ref_area = max_isl_cm2 >= 0.2 ? max_isl_cm2 : (cm2 >= 0.2 ? cm2 : 0.0);
    double sq_stress = (ref_area > 0.0 && squish_g > 0.0) ? (squish_g / ref_area) : 0.0;
    int has_cav = (max_cav_cm2 >= SP_SUC_MIN_CAV_CM2 || tot_cav_cm2 >= SP_SUC_TOT_CAV_CM2);
    if (layer1 > 0 && layer1 <= base_layers) {
        s->hit_run = 0;
        s->clear_run = 0;
        s->state = has_cav ? 1 : 0;
        return s->state;
    }
    if (!has_cav) {
        if (max_cav_cm2 < SP_SUC_CLEAR_CM2 && tot_cav_cm2 < SP_SUC_CLEAR_CM2) {
            if (cm2 >= 0.5 && peak_g >= peak_min && stress > 0.0) {
                s->ema_stress = (s->ema_n == 0) ? stress : (0.8 * s->ema_stress + 0.2 * stress);
                s->ema_n++;
            }
            if (ref_area >= 0.5 && wait_s > 0.0) {
                s->ema_sq_stress = (s->sq_n == 0) ? sq_stress : (0.8 * s->ema_sq_stress + 0.2 * sq_stress);
                s->ema_wait_s = (s->sq_n == 0) ? wait_s : (0.8 * s->ema_wait_s + 0.2 * wait_s);
                s->sq_n++;
            }
            s->hit_run = 0;
            s->clear_run = 0;
            s->state = 0;
        }
        return s->state;
    }
    {
        double eff_cav = max_cav_cm2 >= 0.7 * tot_cav_cm2 ? max_cav_cm2 : 0.7 * tot_cav_cm2;
        double stress_thr = (s->ema_n >= 3) ? (s->ema_stress * 1.65) : 500.0;
        double ref_w = (s->sq_n >= 3 && s->ema_wait_s > 0.0) ? s->ema_wait_s : ema_wait_s;
        double sq_thr = (s->sq_n >= 3 && s->ema_sq_stress > 0.0) ? (s->ema_sq_stress * 1.8) : 180.0;
        int peel_sig, wait_sig, vented_veto, phys_hit;
        if (stress_thr < 350.0) stress_thr = 350.0;
        if (stress_thr > 900.0) stress_thr = 900.0;
        if (sq_thr < 160.0) sq_thr = 160.0;
        if (sq_thr > 320.0) sq_thr = 320.0;
        peel_sig = (peak_g >= peak_min && cm2 >= 0.2 && stress >= stress_thr);
        /* Vented-cup hydraulic veto: when live wait data shows tiny retract squish (< 80 g/cm^2)
         * and fast settling (< 1.8 s), resin/air is escaping freely through a vent hole, so a
         * fast thin-wall peel peak must not false-alarm (unless peel stress is extreme >= 1200 g/cm^2). */
        vented_veto = (wait_s > 0.1 && !wait_max && sq_stress < 80.0 && wait_s < 1.8 && stress < 1200.0);
        if (vented_veto)
            peel_sig = 0;
        /* Hydraulic retract confirmation (squish_g / max_isl + slow settle):
         * stays elevated even when Auto-Slow successfully lowers peel peak_g! */
        wait_sig = (eff_cav >= 1.0 &&
                    ((wait_max && sq_stress >= 150.0) ||
                     (sq_stress >= sq_thr && wait_s >= 2.5 && (ref_w <= 0.0 || wait_s >= ref_w * 0.7))));
        phys_hit = peel_sig || wait_sig;
        if (phys_hit) {
            s->hit_run++;
            s->clear_run = 0;
            if (s->hit_run >= 2) {
                if (s->state != 2) {
                    s->trigger_kind = (peel_sig ? 1 : 0) | (wait_sig ? 2 : 0);
                    if (!s->first_layer) {
                        s->first_layer = layer1;
                        s->first_cav = eff_cav;
                        s->first_stress = stress;
                        s->first_sq = squish_g;
                        s->first_wait = wait_s;
                    }
                }
                s->state = 2;
            } else if (s->state == 0) {
                s->state = 1;
            }
        } else {
            s->hit_run = 0;
            if (s->state == 2) {
                s->clear_run++;
                if (s->clear_run >= 2) {
                    s->state = 1;
                    s->clear_run = 0;
                }
            } else {
                s->state = 1;
            }
        }
    }
    return s->state;
}

/* On-printer Detachment Guard (2-tier: WARN alert vs AUTO-PAUSE, pure C, host-testable).
 * Mirrors Telemetry Studio's 4 independent checks with squish & suction vetoes for Auto-Pause
 * so brief glitches (e.g. missed 40 Hz sample with intact ~300 g retract squish) or active
 * suction cups never falsely pause a healthy print. */
#define SP_DET_EV_WARN    1
#define SP_DET_EV_PAUSE   2

#define SP_DET_R_EARLYREB  1
#define SP_DET_R_EARLY     2
#define SP_DET_R_LOWSTRESS 4
#define SP_DET_R_NOPEEL    8
#define SP_DET_R_ZERO      16

struct sp_det_fail {
    int state;              /* 0 = ok, 1 = warn, 2 = pause requested, 3 = ignored */
    int reb_run;            /* consecutive R1 early bare-plate layers */
    int lo_run;             /* consecutive R3 low peel stress (<75 g/cm^2) layers */
    int np_run;             /* consecutive R4 solid no-peel layers */
    int zero_run;           /* consecutive R5 dead-zero collapse layers */
    uint8_t early_win[6];   /* sliding 6-layer window for R2 early angle + stress collapse */
    int early_wi;
    int last_layer;
    uint8_t recent_warn[6];  /* evidence for cross-rule confirmation, not lifetime history */
    int hits_mask;          /* SP_DET_R_* bitmask triggered at WARN level */
    int pause_mask;         /* SP_DET_R_* bitmask triggered at PAUSE level */
    int first_layer;        /* 1-based layer of first WARN */
    int pause_layer;        /* 1-based layer of AUTO-PAUSE */
    int first_rule;         /* first SP_DET_R_* bit that fired at WARN */
    int pause_rule;         /* first SP_DET_R_* bit that fired at PAUSE */
    int auto_paused;        /* request latched, not confirmation of printer state */
    int pause_failed;       /* request failed, retry only on persistent evidence */
    int ignored;            /* 1 = dismissed for this job */
    double ema_stress;      /* running EMA of healthy solid peel stress (g/cm^2) */
    int ema_n;
    double ema_peak_g;      /* running EMA of healthy peel peak (g) for R5 small/hollow cliff drop */
    int ema_peak_n;
    double last_peak_g;
    double last_peak_min;
    double last_cm2;
    double last_stress;
    double last_sep_deg;
    double last_geom_deg;
    double last_reb_end;
    double last_squish_g;
};

static void sp_det_fail_reset(struct sp_det_fail *d)
{
    memset(d, 0, sizeof *d);
}

static const char *sp_det_rule_name(int r)
{
    if (r & SP_DET_R_NOPEEL)    return "nopeel";
    if (r & SP_DET_R_ZERO)      return "zeroDrop";
    if (r & SP_DET_R_LOWSTRESS) return "lowStress";
    if (r & SP_DET_R_EARLYREB)  return "earlyReb";
    if (r & SP_DET_R_EARLY)     return "early";
    return "";
}

static int sp_det_first_bit(int mask)
{
    if (mask & SP_DET_R_NOPEEL)    return SP_DET_R_NOPEEL;
    if (mask & SP_DET_R_ZERO)      return SP_DET_R_ZERO;
    if (mask & SP_DET_R_LOWSTRESS) return SP_DET_R_LOWSTRESS;
    if (mask & SP_DET_R_EARLYREB)  return SP_DET_R_EARLYREB;
    if (mask & SP_DET_R_EARLY)     return SP_DET_R_EARLY;
    return 0;
}

/* Count distinct physical failure families (angular early-peel {R1|R2}, low-stress R3, no-peel R4, zero-drop R5)
 * so correlated R1+R2 angular hits never double-count as 2 independent confirmations. */
static int sp_det_families(int m)
{
    int c = 0;
    if (m & (SP_DET_R_EARLYREB | SP_DET_R_EARLY)) c++;
    if (m & SP_DET_R_LOWSTRESS) c++;
    if (m & SP_DET_R_NOPEEL)    c++;
    if (m & SP_DET_R_ZERO)      c++;
    return c;
}

static const char *sp_det_rule_human(int rule)
{
    if (rule == SP_DET_R_NOPEEL)    return "No peel resistance on solid layers";
    if (rule == SP_DET_R_ZERO)      return "Peel force collapsed to zero";
    if (rule == SP_DET_R_LOWSTRESS) return "Peel force far below normal";
    if (rule == SP_DET_R_EARLYREB)  return "Early bare-plate peel release";
    if (rule == SP_DET_R_EARLY)     return "Early peel with very low force";
    return "Possible detachment detected";
}

/* Feed one finished layer. mode: 0 = off, 1 = alert only, 2 = alert + auto-pause.
 * kind: 0 = sep, 1 = nopeel, 2 = none.
 * dl_throttling: 1 if Dynamic Lift is actively slowing tilt or capping peel force near its limit
 *   (suppresses R3 lowStress so large healthy prints capped at e.g. 2000 g on 40 cm^2 never false-alarm).
 * squish_g: peak retract squish (g), squish_hold_g: sustained hydraulic squish +0.45..0.75 s after peak
 *   (g, or < 0 if wait finished before +450 ms).
 * Returns bitmask of newly-fired events (SP_DET_EV_WARN | SP_DET_EV_PAUSE). */
static int sp_det_fail_update(struct sp_det_fail *d, int mode,
                              int layer1, int bot_layers, int kind,
                              double peak_g, double peak_min,
                              double sep_deg, double geom_deg, double gate_deg, double reb_end,
                              double cm2, double max_isl_cm2,
                              int suction_state, int dl_throttling,
                              double squish_g, double squish_hold_g)
{
    int ev = 0, solid, is_base_full, bare_force, suction_veto, squish_veto;
    int early_hit = 0, early_sum = 0, w_now = 0, p_now = 0, np_min_layer;
    double stress, sq_area, sq_hold_stress, sq_zero;

    if (mode <= 0)
        return 0;
    if (d->ignored) {
        d->state = 3;
        return 0;
    }

    if (layer1 != d->last_layer + 1) {
        d->reb_run = d->lo_run = d->np_run = d->zero_run = 0;
        memset(d->early_win, 0, sizeof d->early_win);
        memset(d->recent_warn, 0, sizeof d->recent_warn);
    }
    d->last_layer = layer1;
    solid = (cm2 >= 1.5) && (max_isl_cm2 > 0.0 ? (max_isl_cm2 >= 1.2 || cm2 >= 6.0) : 1);
    stress = (cm2 >= 0.2 && peak_g >= 0.0) ? (peak_g / cm2) : 0.0;
    sq_area = max_isl_cm2 >= 0.2 ? max_isl_cm2 : (cm2 >= 0.2 ? cm2 : 0.0);
    sq_hold_stress = (sq_area > 0.0 && squish_hold_g > 0.0) ? (squish_hold_g / sq_area) : 0.0;
    is_base_full = (gate_deg >= 139.0);
    suction_veto = (suction_state == 2);
    /* Physical veto for Auto-Pause: sustained hydraulic squish (+0.45..0.75 s after return peak)
     * proves a solid part is still displacing resin (filters sensor glitches while ignoring <0.25 s
     * bare-plate return splashes at low Z, completely independent of min_wait or Dynamic Wait). */
    squish_veto = (squish_hold_g >= 150.0 && sq_hold_stress >= 35.0);
    /* An incomplete hold cannot disprove a large return squish. Keep the
     * alert, but don't auto-pause on this layer without the follow-up. */
    if (squish_hold_g < 0.0 && squish_g >= 150.0 && sq_area > 0.0 && squish_g >= 35.0 * sq_area)
        squish_veto = 1;
    sq_zero = (squish_hold_g >= 0.0) ? squish_hold_g : squish_g;
    bare_force = (peak_min > 0.0) ? (peak_g < peak_min * 1.85) : (peak_g < 900.0);
    np_min_layer = bot_layers > 5 ? bot_layers : 5;

    if (solid && layer1 > 20 && !is_base_full && kind == 0 && peak_g >= peak_min && !suction_veto && stress >= 120.0) {
        d->ema_stress = (d->ema_n == 0) ? stress : (0.85 * d->ema_stress + 0.15 * stress);
        d->ema_n++;
    }
    if (layer1 > 20 && cm2 >= 0.20 && peak_g >= 60.0) {
        d->ema_peak_g = (d->ema_peak_n == 0) ? peak_g : (0.85 * d->ema_peak_g + 0.15 * peak_g);
        d->ema_peak_n++;
    }

    /* R5 (Dead-Zero Collapse): catches small/hollow parts (cm2 >= 0.20 cm^2, even < 1.5 cm^2)
     * whose peel force drops to dead zero (< 15 g and < 10% of healthy baseline) with no sustained squish. */
    if (layer1 > 20 && cm2 >= 0.20 && d->ema_peak_n >= 10 && d->ema_peak_g >= 60.0 &&
        peak_g < 15.0 && peak_g < d->ema_peak_g * 0.10 && sq_zero < 25.0) {
        d->zero_run++;
    } else {
        d->zero_run = 0;
    }

    if (solid) {
        if (!is_base_full && kind == 0 && !suction_veto &&
            geom_deg >= 40.0 && (geom_deg - sep_deg) >= 18.0 &&
            reb_end >= 65.0 && bare_force && stress < 190.0) {
            d->reb_run++;
        } else {
            d->reb_run = 0;
        }
        if (!is_base_full && kind == 0 && !suction_veto &&
            geom_deg >= 40.0 && sep_deg < 22.0 && sep_deg < geom_deg * 0.45 &&
            bare_force && stress < 190.0) {
            early_hit = 1;
        }
        /* R3 (Low Peel Stress): ignore when Dynamic Lift is actively capping peel force
         * or absolute peel force is still heavy (>= 2200 g on a huge flat slab). */
        if (layer1 > 20 && stress < 75.0 && !dl_throttling && peak_g < 2200.0)
            d->lo_run++;
        else
            d->lo_run = 0;
        if (layer1 > np_min_layer && kind == 1)
            d->np_run++;
        else
            d->np_run = 0;
    } else {
        d->reb_run = 0;
        d->lo_run = 0;
        d->np_run = 0;
    }

    d->early_win[d->early_wi % 6] = (uint8_t)early_hit;
    d->early_wi++;
    for (int i = 0; i < 6; i++)
        early_sum += (int)d->early_win[i];

    if (d->reb_run >= 4)  w_now |= SP_DET_R_EARLYREB;
    if (early_sum >= 4)   w_now |= SP_DET_R_EARLY;
    if (d->lo_run >= 5)   w_now |= SP_DET_R_LOWSTRESS;
    if (d->np_run >= 3)   w_now |= SP_DET_R_NOPEEL;
    if (d->zero_run >= 3) w_now |= SP_DET_R_ZERO;

    int recent = 0;
    d->recent_warn[(unsigned)layer1 % 6] = (uint8_t)w_now;
    for (int i = 0; i < 6; i++)
        recent |= d->recent_warn[i];
    if (!squish_veto && !suction_veto) {
        if (d->reb_run >= 5)  p_now |= SP_DET_R_EARLYREB;
        if (early_sum >= 5)   p_now |= SP_DET_R_EARLY;
        if (d->lo_run >= 6)   p_now |= SP_DET_R_LOWSTRESS;
        if (d->np_run >= 5)   p_now |= SP_DET_R_NOPEEL;
        if (d->zero_run >= 5) p_now |= SP_DET_R_ZERO;
        if (w_now && sp_det_families(recent) >= 2)
            p_now |= w_now;
    }

    if (w_now) {
        d->hits_mask |= w_now;
        if (d->state == 0) {
            d->state = 1;
            d->first_layer = layer1;
            d->first_rule = sp_det_first_bit(w_now);
            d->last_peak_g = peak_g;
            d->last_peak_min = peak_min;
            d->last_cm2 = cm2;
            d->last_stress = stress;
            d->last_sep_deg = sep_deg;
            d->last_geom_deg = geom_deg;
            d->last_reb_end = reb_end;
            d->last_squish_g = squish_g;
            ev |= SP_DET_EV_WARN;
        }
    }

    if (mode >= 2 && !d->auto_paused && p_now &&
        (!d->pause_failed || layer1 >= d->pause_layer + 3)) {
        d->pause_failed = 0;
        d->pause_mask |= p_now;
        d->auto_paused = 1;
        d->state = 2;
        d->pause_layer = layer1;
        d->pause_rule = sp_det_first_bit(p_now);
        if (!d->first_layer) {
            d->first_layer = layer1;
            d->first_rule = d->pause_rule;
        }
        d->last_peak_g = peak_g;
        d->last_peak_min = peak_min;
        d->last_cm2 = cm2;
        d->last_stress = stress;
        d->last_sep_deg = sep_deg;
        d->last_geom_deg = geom_deg;
        d->last_reb_end = reb_end;
        d->last_squish_g = squish_g;
        ev |= SP_DET_EV_PAUSE;
    }

    return ev;
}

struct sp_det {
    const char *gate_reason;   /* fixed at arm time, even if settings change during release */
    double base_raw, k;
    double peak_min;           /* active buoyancy-clearing peel threshold (g, from plate_g or SG_PEEL_PEAKMIN) */
    double gate_deg;           /* hard minimum angle before stop is allowed */
    double geom_deg;           /* geometry-computed minimum angle (telemetry & multi-part gate) */
    double vfast_gate;         /* minimum angle before Dynamic Lift vfast speedup is allowed */
    double nopeel_deg;         /* minimum angle before below-floor reading counts as nopeel */
    int defer_events;        /* finish queued readings before acting on any of them */
    int full_stroke;           /* 1 = base layer running full 140 deg stroke (no early stop) */
    double layer_min_g;        /* most negative force seen so far on this release */
    double peak_deg;           /* tilt angle at layer_min_g */
    double last_g;             /* most recent force reading (g) */
    double prev_g;             /* previous sample (g) */
    int n;                     /* total samples fed */
    double last_sample_deg;    /* tilt angle of most recent live gauge sample */
    int nrise;                 /* required consecutive rebound samples (0 -> SP_DL_NRISE default; 4 at >=15 Hz, 2 at 5 Hz) */
    int reb_hold;              /* consecutive samples held above rebound_pct threshold */
    int buoy_hold;             /* consecutive samples held on post-peak buoyancy drain (>=15% reb, >=20 deg past peak) */
    int peak_sep;              /* 1 = peak-recovery seen (-min >= peak_min + reb_hold >= NRISE) */
    int reb_lost;              /* 1 = force pulled back below rebound threshold after peak_sep (holds brake) */
    int nopeel;                /* 1 = no-peel seen (deg >= nopeel_deg & -min < peak_min) */
    int vfast_fired;           /* 1 = unified detector approved Dynamic Lift vfast speedup */
    int vfast_boosted;         /* 1 = tilt motor actually sped up (vfast/snap): freeze DL peak */
    int snap_fired;            /* 1 = final 12 deg high-speed snap-off burst fired (suppresses drag sec_pull) */
    int full_auto, pull_rises, pull_guard, unstable;
    double pending_snap_ds;
    double recovered_g, repull_g; /* best recovery and largest renewed tension before acceleration */
    double s2_ds, s2_deg, snap_ds, snap_deg, brake_deg; /* executed commands, zero if absent */
    double pre_vfast_min_g;    /* most negative force at start_ds (before vfast/snap speed-up) */
    double sep_deg;            /* angle at which peak_sep or nopeel confirmed (stop_target base) */
    double vfast_deg;          /* angle at which Dynamic Lift vfast fired */
    double sep_min_g;          /* layer_min_g at the moment separation confirmed */
    double snap_reb;           /* rebound % snapshot taken right before snap_fired */
    int long_single;           /* 1 = long single-zone part stretching near hinge (vfast guard) */
    double brake_lead;         /* TMC5130 braking lead compensation (deg) for current speed */
    int triggered;             /* 1 = Dynamic Tilt early-stop condition met */
    double trig_deg;           /* angle at which stop triggered */
};

static double sp_sqrt(double x)
{
    double r;
    if (x <= 0.0)
        return 0.0;
    r = x > 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 16; i++)
        r = 0.5 * (r + x / r);
    return r;
}

/* Pure-C acos(x) in degrees, accurate to < 0.05 deg across [-1, 1] (Abramowitz & Stegun 4.4.45) */
static double sp_acos_deg(double x)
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
    ret = ret * sp_sqrt(1.0 - x);
    ret = ret * (180.0 / 3.14159265358979323846);
    return neg ? 180.0 - ret : ret;
}

static void sp_cfg_defaults(struct sp_cfg *c)
{
    c->on = 0;
    c->min_deg = 45;
    c->base_deg = 140;
    c->base_layers = 20;
    c->win_deg = 11.0;
    c->rebound_pct = 35.0;  /* rebound % */
    c->band_g = 0.0;
    c->vis_mode = 1;   /* Geometry gate ON by default (switchable Off in GUI) */
    c->geom_pct = 100;
    c->snap = 0;       /* Snap-off burst OFF by default (opt-in in Dynamic Tilt GUI) */
    c->auto_min = 0;   /* the caller turns it on (sgtilt.c sp_load); Full Auto computes its own minimum */
}

static void sp_cfg_clamp(struct sp_cfg *c)
{
    c->on = c->on ? 1 : 0;
    if (c->min_deg < 40) c->min_deg = 40;
    if (c->min_deg > 130) c->min_deg = 130;
    c->base_deg = 140; /* base layers always run full 140 deg stroke */
    if (c->base_layers < 0) c->base_layers = 0;
    if (c->base_layers > 999) c->base_layers = 999;
    if (c->win_deg < 0.0) c->win_deg = 0.0;
    if (c->win_deg > 40.0) c->win_deg = 40.0;
    if (c->rebound_pct < 10.0) c->rebound_pct = 10.0;
    if (c->rebound_pct > 80.0) c->rebound_pct = 80.0;
    c->band_g = 0.0;
    c->vis_mode = c->vis_mode > 0 ? 1 : 0; /* migrate legacy 1|2 -> 1 (On), 0 -> 0 (Off) */
    c->geom_pct = 100;
    c->snap = c->snap ? 1 : 0;
    c->auto_min = c->auto_min ? 1 : 0;
}

static double sp_hinge_lever_y(double ymax)
{
    if (ymax < 0.0) ymax = 0.0;
    if (ymax > 1.0) ymax = 1.0;
    return 1.0 - 0.68 * ymax; /* 1.00 at front dropping edge -> 0.32 at rear hinge */
}

static double sp_hinge_lever(const struct sp_geom *gm)
{
    if (!gm || !gm->valid || gm->cm2 <= 0.001)
        return 1.0;
    return sp_hinge_lever_y(gm->ymax);
}

static double sp_d_part(double eff_cm2, double ref_cm2)
{
    double area_f = sp_sqrt(eff_cm2 / ref_cm2);
    if (area_f > 1.0) area_f = 1.0;
    return 0.08 + 0.18 * area_f;
}

/* Area (cm^2) at which sp_geom_angle stops growing: 24% of the target LCD, at least 15 */
static double sp_ref_cm2(void)
{
    double ref_cm2 = 0.24 * SP_LCD_AREA_CM2;
    return ref_cm2 < 15.0 ? 15.0 : ref_cm2;
}

/* Geometry-based minimum crank angle (deg) from layer image (hinge at ymax = 1.0),
 * normalized to 24% of target LCD area so S4U 12K/16K and Mars 5 Ultra scale identically.
 * Uses exact connected-island metrics (max_island_cm2 + max_island_ymax) when present so
 * 30 tiny supports are never confused with a solid monolith and a front monolith + tiny rear
 * support does not over-penalize the rear hinge lever. */
static double sp_geom_angle(const struct sp_geom *gm)
{
    double cm2, ref_cm2, d_need, c;
    if (!gm || !gm->valid)
        return 128.0;                  /* conservative fallback when no layer image is available */
    if (gm->cm2 <= 0.001)
        return 45.0;                   /* blank layer */
    cm2 = gm->cm2 < 0.0 ? 0.0 : gm->cm2;
    ref_cm2 = sp_ref_cm2();
    if (gm->max_island_cm2 > 0.0) {
        double max_i = gm->max_island_cm2 > cm2 ? cm2 : gm->max_island_cm2;
        double rest = cm2 - max_i;
        double eff_all = max_i + 0.25 * rest;
        double lever_all = sp_hinge_lever_y(gm->ymax);
        if (gm->max_island_ymax > 0.0 && gm->max_island_ymax < gm->ymax - 0.02 && rest > 0.0) {
            double lever_dom = sp_hinge_lever_y(gm->max_island_ymax);
            double d_dom = sp_d_part(max_i, ref_cm2) / lever_dom;
            double rear_cm2 = rest < max_i ? rest : (max_i + 0.25 * (rest - max_i));
            double d_rear = sp_d_part(rear_cm2, ref_cm2) / lever_all;
            d_need = d_dom > d_rear ? d_dom : d_rear;
        } else {
            d_need = sp_d_part(eff_all, ref_cm2) / lever_all;
        }
    } else {
        if (gm->chord_mm > 0.0) {
            double m = gm->mono < 0.0 ? 0.0 : gm->mono > 1.0 ? 1.0 : gm->mono;
            cm2 *= (0.25 + 0.75 * m);  /* legacy fallback when island metrics unavailable */
        }
        d_need = sp_d_part(cm2, ref_cm2) / sp_hinge_lever(gm);
    }
    if (gm->suction_protect && gm->suction_state == 2 &&
        (gm->max_cav_cm2 >= SP_SUC_MIN_CAV_CM2 || gm->tot_cav_cm2 >= SP_SUC_TOT_CAV_CM2)) {
        double eff_cav = gm->max_cav_cm2 >= 0.7 * gm->tot_cav_cm2 ? gm->max_cav_cm2 : 0.7 * gm->tot_cav_cm2;
        double cav_ym = gm->max_cav_ymax > 0.0 ? gm->max_cav_ymax : gm->ymax;
        double dom_ym = gm->max_island_ymax > 0.0 ? gm->max_island_ymax : gm->ymax;
        double cav_base = gm->max_island_cm2 > 0.0 ? gm->max_island_cm2 : cm2;
        double d_cav;
        if (dom_ym > cav_ym)
            cav_ym = dom_ym;
        d_cav = sp_d_part(cav_base + eff_cav, ref_cm2) / sp_hinge_lever_y(cav_ym);
        if (d_cav > d_need)
            d_need = d_cav;
    }
    if (d_need >= 0.96)
        return 128.0;
    c = 1.0 - SP_CRANK_140 * d_need;
    return sp_acos_deg(c);
}

/* Buoyancy-clearing peel floor (g) derived from calibrated dry build-plate weight (50..5000 g) */
static double sp_peakmin_from_plate(double plate_g)
{
    double pm;
    if (plate_g < 50.0 || plate_g > 5000.0)
        return SP_DL_PEAKMIN;
    pm = plate_g * SP_PLATE_BUOY_K;
    if (pm < SP_PEAKMIN_LO) pm = SP_PEAKMIN_LO;
    if (pm > SP_PEAKMIN_HI) pm = SP_PEAKMIN_HI;
    return pm;
}

/* Buoyancy-compensated peel floor (g): when the build plate is submerged in resin during
 * exposure, base_raw sits above the air/idle zero reference by +buoy_g (e.g. +195 g at Z=3 mm).
 * Losing that upward buoyancy as the vat tilts away drops the reading by -buoy_g before any
 * real FEP suction occurs; adding clamp(buoy_g, 0, 0.75 * base_pmin) keeps nopeel accurate at
 * low Z while returning to the exact base_pmin once the plate clears the resin surface. */
static double sp_peakmin_with_buoy(double base_pmin, double buoy_g)
{
    double max_add = base_pmin * 0.75;
    if (buoy_g <= 0.0)
        return base_pmin;
    if (buoy_g > max_add)
        buoy_g = max_add;
    return base_pmin + buoy_g;
}

/* Physical reflow minimum tilt angle (deg), shared with sgauto.h:
 * Required resin gap grows with equivalent island radius R = 10 * sqrt(A / pi) (mm),
 * independent of LCD area, and is converted to eccentric crank angle via the real
 * vat opening h_max(y) = 0.077 * SP_LCD_MM_H * lever(y) (~3 deg vat tilt at 140 deg crank).
 * Continuous up to SP_MAX_DEG - SP_STOP_MARGIN (no cliff at a fixed % of LCD area). */
static double sp_reflow_angle(const struct sp_geom *gm, double base_min)
{
    double isl, r_mm, h_need, y_ref, lever, h_max, frac, deg;
    if (!gm || !gm->valid || gm->cm2 <= 0.001)
        return base_min;
    isl = gm->max_island_cm2 > 0.0 ? gm->max_island_cm2 : gm->cm2;
    r_mm = 5.641895835477563 * sp_sqrt(isl); /* 10 * sqrt(isl / pi) */
    h_need = 0.15 + 0.045 * r_mm;
    y_ref = gm->max_island_ymax > 0.0 ? gm->max_island_ymax : gm->ymax;
    if (y_ref < 0.0) y_ref = 0.0;
    if (y_ref > 1.0) y_ref = 1.0;
    lever = sp_hinge_lever_y(y_ref);
    h_max = 0.077 * SP_LCD_MM_H * lever;
    if (h_max <= 0.01)
        return SP_MAX_DEG - SP_STOP_MARGIN;
    frac = h_need / h_max;
    if (frac >= 0.96)
        return SP_MAX_DEG - SP_STOP_MARGIN;
    deg = sp_acos_deg(1.0 - SP_CRANK_140 * frac);
    if (deg < base_min) deg = base_min;
    if (deg > SP_MAX_DEG - SP_STOP_MARGIN)
        deg = SP_MAX_DEG - SP_STOP_MARGIN;
    return deg;
}

/* Automatic minimum: physical reflow-gap angle counts for every layer, also with a single part,
 * with min_deg as floor. Smoothly reaches LARGE_PART (full 140 deg) only when the needed gap
 * approaches the vat's physical stroke at that hinge position; missing image stays full stroke. */
static double sp_auto_gate(const struct sp_geom *gm, double min_deg, const char **why)
{
    double gdeg;
    if (!gm || !gm->valid) {
        *why = "NO_GEOMETRY";
        return SP_MAX_DEG - SP_STOP_MARGIN;
    }
    if (gm->cm2 <= 0.001)
        return min_deg;                    /* nothing exposed, nothing to refill */
    gdeg = sp_reflow_angle(gm, 44.0);
    if (gdeg >= SP_MAX_DEG - SP_STOP_MARGIN) {
        *why = "LARGE_PART";
        return SP_MAX_DEG - SP_STOP_MARGIN;
    }
    if (gdeg <= min_deg)
        return min_deg;
    *why = "AUTO_ANGLE";
    return gdeg;
}

/* The resin has to refill for the NEXT layer, and its picture may arrive only during the release: raise the gate, never lower it. */
static void sp_det_next_geom(struct sp_det *d, const struct sp_cfg *cfg, const struct sp_geom *gm)
{
    const char *why = d->gate_reason;
    double g;
    if (!cfg->auto_min || d->full_stroke || d->triggered)
        return;
    g = sp_auto_gate(gm, d->gate_deg, &why);
    if (g > d->gate_deg) {
        d->gate_deg = g;
        d->gate_reason = why;
    }
}

static void sp_det_start(struct sp_det *d, const struct sp_cfg *cfg,
                         const struct sp_geom *gm, int layer1,
                         double base_raw, double k)
{
    double gate, gdeg, npdeg = SP_DL_NOPEEL;
    int multi_or_blind;
    memset(d, 0, sizeof *d);
    d->base_raw = base_raw;
    d->k = k != 0.0 ? k : SG_GAUGE_K_DEFAULT;
    d->peak_min = SP_DL_PEAKMIN;
    gdeg = sp_geom_angle(gm);
    d->geom_deg = gdeg;
    d->full_stroke = (layer1 >= 1 && layer1 <= cfg->base_layers) ? 1 : 0;

    gate = (double)cfg->min_deg;
    d->gate_reason = "MIN_ANGLE";
    if (cfg->vis_mode > 0) {
        int minor_tail = (gm && gm->valid && gm->cm2 > 0.0 &&
                          gm->max_island_cm2 >= 0.65 * gm->cm2 &&
                          ((gm->cm2 - gm->max_island_cm2) < 1.5 ||
                           ((gm->cm2 - gm->max_island_cm2) < 2.5 &&
                            (gm->ymax - gm->max_island_ymax) <= 0.16)));
        int staggered_multi = (gm && gm->valid && gm->zones == 1 && gm->island_count >= 2 &&
                               gm->max_island_cm2 >= 1.5 && (gm->ymax - gm->ymin) >= 0.25 &&
                               gm->max_island_ymax > 0.0 && gm->max_island_ymax < gm->ymax - 0.08 &&
                               !minor_tail);
        multi_or_blind = (!gm || !gm->valid || gm->zones >= 2 || staggered_multi);
        if (multi_or_blind) {
            /* Multi-part or missing image: full geometry gate blocks early front-part false trigger.
             * On pure thin-support multi-part layers (mono < 0.15, no solid island >= 1.5 cm^2,
             * no Auto-Slow jump), relax both vfast_gate and nopeel_deg to 0.75 * gdeg so supports
             * accelerate and clear nopeel sooner while keeping full gdeg for the stop angle. */
            int pure_supports = (gm && gm->valid && !gm->auto_slow &&
                                 (gm->max_island_cm2 > 0.0
                                     ? (gm->max_island_cm2 < 1.5)
                                     : (gm->chord_mm > 0.0 && gm->mono < 0.15)));
            if (pure_supports) {
                double vf = gdeg * 0.75;
                d->vfast_gate = vf > SP_DL_NOPEEL ? vf : SP_DL_NOPEEL;
                if (d->vfast_gate > npdeg)
                    npdeg = d->vfast_gate;
            } else {
                d->vfast_gate = gdeg;
                if (gdeg > npdeg)
                    npdeg = gdeg;
            }
            if (gdeg > gate) {
                gate = gdeg;
                d->gate_reason = !gm || !gm->valid ? "NO_GEOMETRY" : "MULTI_GATE";
            }
        } else if (gm->cm2 > 0.001) {
            /* Single-part (zones == 1): do NOT hold back real force peaks (zero single-layer slowdown!),
             * only scale nopeel_deg by 1/lever so small rear-hinge supports never cut off at 20 deg.
             * Long single-zone parts reaching near the hinge set long_single to require deeper rebound
             * (or 0.55 * geom_deg) before engaging vfast.
             * If Auto-Slow is active on a sudden supports->solid jump, also guard the stop angle with gdeg. */
            double lever = sp_hinge_lever(gm);
            double rear_np = SP_DL_NOPEEL / lever;
            if (rear_np > gdeg)
                rear_np = gdeg;
            if (rear_np > npdeg)
                npdeg = rear_np;
            d->vfast_gate = 0.0;
            if (gm->cm2 >= 2.0 && (gm->ymax - gm->ymin) >= 0.40 && gm->ymax >= 0.75)
                d->long_single = 1;
            if ((gm->auto_slow || (gm->suction_protect && gm->suction_state == 2)) && gdeg > gate) {
                gate = gdeg;
                d->gate_reason = gm->suction_protect && gm->suction_state == 2 ? "SUCTION_GATE" : "AUTO_SLOW_GATE";
            }
        }
    }
    if (cfg->auto_min) {
        const char *why = d->gate_reason;
        double g = sp_auto_gate(gm, gate, &why);
        if (g > gate) {
            gate = g;
            d->gate_reason = why;
        }
    }
    d->nopeel_deg = npdeg;
    if (d->full_stroke) {
        d->gate_deg = SP_MAX_DEG;
    } else {
        if (gate > SP_MAX_DEG - SP_STOP_MARGIN)
            gate = SP_MAX_DEG - SP_STOP_MARGIN;
        d->gate_deg = gate;
    }
}

/* Rebound % of current reading relative to layer_min_g (0..100+ when peak < 0, else 100).
 * Frozen at pre-snap value once snap_fired is set so high-speed snap drag does not corrupt telemetry. */
static double sp_rebound_pct(const struct sp_det *d)
{
    if (d->snap_fired)
        return d->snap_reb;
    if (d->layer_min_g >= -1.0)
        return 100.0;
    return ((d->last_g - d->layer_min_g) / (-d->layer_min_g)) * 100.0;
}

/* Peak peel force (positive g) measured at start_ds before vfast/snap acceleration */
static double sp_det_dl_peak_g(const struct sp_det *d)
{
    return d->pre_vfast_min_g < 0.0 ? -d->pre_vfast_min_g : 0.0;
}

/* 1 = live secondary pull (>150 g deeper than sep_min_g) or rebound loss after peak_sep holding braking & snap */
static int sp_det_sec_pull(const struct sp_det *d)
{
    double pmin = d->peak_min > 0.0 ? d->peak_min : SP_DL_PEAKMIN;
    if (d->snap_fired)
        return 0;
    if (d->reb_lost || d->pull_guard || d->pull_rises)
        return 1;
    return (d->peak_sep || d->nopeel) &&
           (-d->layer_min_g >= pmin) && (d->layer_min_g < d->sep_min_g - 150.0);
}

/* Planned Dynamic Tilt stop angle: max(gate_deg, sep_deg + win_deg) */
static double sp_det_stop_target(const struct sp_det *d, const struct sp_cfg *cfg)
{
    double base = (d->peak_sep || d->nopeel) ? d->sep_deg : d->vfast_deg;
    double stop_target = base + cfg->win_deg;
    if (d->gate_deg > stop_target)
        stop_target = d->gate_deg;
    return stop_target;
}

/* Report the binding constraint, independently of the sensor classification (kind).
 * A tie goes to the gate. A simulated trigger is never an executed early stop. */
static const char *sp_tilt_reason(const struct sp_det *d, const struct sp_cfg *cfg,
                                  int active, int shortened, int sensor_lost, int raft)
{
    if (sensor_lost) return "SENSOR_LOST";
    if (!active) return "OBSERVE";
    if (d->full_stroke) return raft ? "RAFT" : "BASE";
    if (!shortened) {
        if (d->triggered) return "STOP_NOT_APPLIED";
        if (!d->n) return "NO_SAMPLES";
        if (d->reb_lost) return "REBOUND_LOST";
        if (sp_det_sec_pull(d)) return "SECOND_PULL";
        if (!d->peak_sep && !d->nopeel) return "NO_RELEASE";
        if (sp_det_stop_target(d, cfg) >= SP_MAX_DEG - SP_STOP_MARGIN)
            return cfg->auto_min && d->gate_deg >= SP_MAX_DEG - SP_STOP_MARGIN ? d->gate_reason : "STOP_MARGIN";
        return "LATE_TRIGGER";
    }
    if (d->gate_deg >= d->sep_deg + cfg->win_deg) return d->gate_reason;
    return d->peak_sep ? "FOLLOW" : "LIGHT_FOLLOW";
}

/* Mark snap-off burst active: snapshot pre-snap rebound % and freeze DL peak */
static void sp_det_mark_snap(struct sp_det *d)
{
    if (!d->snap_fired) {
        d->snap_reb = sp_rebound_pct(d);
        d->snap_fired = 1;
        d->vfast_boosted = 1;
    }
}

/* TMC5130 braking-distance lead compensation (deg) and self-calibrating D_eff EMA */
static double sp_brake_lead_deg(double v_ds, double deff_ds2)
{
    double lead;
    if (v_ds < 12.0 || deff_ds2 <= 0.0)
        return 0.0;
    if (deff_ds2 < SP_BRAKE_DEFF_MIN) deff_ds2 = SP_BRAKE_DEFF_MIN;
    if (deff_ds2 > SP_BRAKE_DEFF_MAX) deff_ds2 = SP_BRAKE_DEFF_MAX;
    lead = SP_BRAKE_LEAD_K * (v_ds * v_ds) / (2.0 * deff_ds2);
    if (lead < 0.0) lead = 0.0;
    if (lead > SP_BRAKE_LEAD_MAX) lead = SP_BRAKE_LEAD_MAX;
    return lead;
}

static double sp_brake_deff_update(double prev_deff, double brake_v_ds, double brake_dist_deg)
{
    double meas;
    if (prev_deff < SP_BRAKE_DEFF_MIN || prev_deff > SP_BRAKE_DEFF_MAX)
        prev_deff = SP_BRAKE_DEFF_INIT;
    if (brake_v_ds < 15.0 || brake_dist_deg < 0.15 || brake_dist_deg > 45.0)
        return prev_deff;
    meas = (brake_v_ds * brake_v_ds) / (2.0 * brake_dist_deg);
    if (meas < SP_BRAKE_DEFF_MIN) meas = SP_BRAKE_DEFF_MIN;
    if (meas > SP_BRAKE_DEFF_MAX) meas = SP_BRAKE_DEFF_MAX;
    return 0.75 * prev_deff + 0.25 * meas;
}

/* Full Auto: a requested flick is not permission to override an S2 veto.
 * A short run can defer its capped S2 until the final 12 degrees. */
static int sp_snap_ready(const struct sp_det *d, int limit_g)
{
    return !d->full_stroke && !d->unstable && !sp_det_sec_pull(d) &&
           (d->nopeel || (d->peak_sep && sp_rebound_pct(d) >= 70.0)) &&
           limit_g > 0 && -d->layer_min_g < limit_g;
}

static double sp_short_s2(double start, double requested, double remaining, double lead)
{
    if (remaining > 45.0)
        return requested;
    if (start >= 49.5 || remaining <= 12.0 + lead)
        return 0.0;
    return requested > 50.0 ? 50.0 : requested;
}

static double sp_auto_snap_ds(const struct sp_det *d, int limit_g, double current, double rem, double deff)
{
    if (rem > 12.0 || rem <= 1.0 || deff <= 0.0 ||
        d->pending_snap_ds <= current || !sp_snap_ready(d, limit_g))
        return 0.0;
    double cap = sp_sqrt(2.0 * deff * (rem - 1.0));
    double ds = d->pending_snap_ds < cap ? d->pending_snap_ds : cap;
    return ds > current ? ds : 0.0;
}

static int sp_det_eval_triggers(struct sp_det *d, const struct sp_cfg *cfg, double deg)
{
    int ev = 0;
    int sec_pull = sp_det_sec_pull(d);

    /* Never accelerate or early-stop without live gauge samples on this release */
    if (d->defer_events || d->n <= 0)
        return 0;

    /* Unified separation trigger -> approves Dynamic Lift vfast (bit 1) */
    if (!d->vfast_fired && deg >= d->vfast_gate && (d->peak_sep || d->nopeel) && !sec_pull) {
        int vf_ok = (!d->long_single || d->nopeel || sp_rebound_pct(d) >= 60.0 ||
                     deg >= d->geom_deg * 0.55);
        if (vf_ok) {
            d->vfast_fired = 1;
            d->vfast_deg = deg;
            ev |= 2;
        }
    }

    /* Unified Dynamic Tilt early-stop (bit 0): max(gate_deg, sep_deg + follow_through),
     * minus guarded TMC5130 braking lead (Manual snap-off retains its original timing). */
    if (!d->full_stroke && !d->triggered && d->vfast_fired && deg < SP_MAX_DEG - SP_STOP_MARGIN && !sec_pull) {
        double stop_target = sp_det_stop_target(d, cfg);
        double lead = (!d->full_auto && cfg->snap) ? 0.0 : d->brake_lead;
        double trig_at;
        if (lead < 0.0) lead = 0.0;
        if (lead > SP_BRAKE_LEAD_MAX) lead = SP_BRAKE_LEAD_MAX;
        trig_at = stop_target - lead;
        if (lead > 0.0) {
            double min_trig = ((d->peak_sep || d->nopeel) ? d->sep_deg : d->vfast_deg) + 3.0;
            if (d->vfast_gate > min_trig)
                min_trig = d->vfast_gate;
            if (min_trig < SP_BRAKE_MIN_TRIG)
                min_trig = SP_BRAKE_MIN_TRIG;
            if (trig_at < min_trig)
                trig_at = min_trig;
        }
        if (stop_target < SP_MAX_DEG - SP_STOP_MARGIN && deg >= trig_at) {
            d->triggered = 1;
            d->trig_deg = deg;
            ev |= 1;
        }
    }
    return ev;
}

/* A second part can start pulling without crossing the original rebound
 * threshold. Only use fresh pre-boost conversions: drag after S2 is ambiguous.
 * Latch through this stroke, retaining the original 140 degree target at S1. */
static void sp_track_pull(struct sp_det *d, double g)
{
    double peak = -d->sep_min_g;
    if (!d->peak_sep || d->snap_fired || d->vfast_boosted || d->triggered)
        return;
    if (g > d->recovered_g)
        d->recovered_g = g;
    double rise = d->recovered_g - g;
    if (rise > d->repull_g)
        d->repull_g = rise;
    if (!d->full_auto || d->full_stroke || peak < 1000.0 || peak < 2.0 * d->peak_min)
        return;
    /* Hold the gate on the first rising sample, require a second, stronger
     * one before committing to a full stroke. */
    if (g < d->last_g && rise >= 0.15 * peak) {
        if (++d->pull_rises >= 2 && -g >= 0.40 * peak && rise >= 0.25 * peak)
            d->pull_guard = 1;
    } else {
        d->pull_rises = 0;
    }
}

/* Feed one gauge sample (raw, deg):
 * Returns bitmask:
 *   bit 0 (1) = Dynamic Tilt early-stop condition met (once per release)
 *   bit 1 (2) = Dynamic Lift vfast speed-up approved (once per release)
 */
static int sp_det_feed(struct sp_det *d, const struct sp_cfg *cfg, double raw, double deg)
{
    double g, reb_frac, pmin = d->peak_min > 0.0 ? d->peak_min : SP_DL_PEAKMIN;
    double npdeg = d->nopeel_deg >= SP_DL_NOPEEL ? d->nopeel_deg : SP_DL_NOPEEL;
    int rebounded;
    if (deg < 0.0)
        return 0;
    g = (raw - d->base_raw) / d->k;
    reb_frac = cfg->rebound_pct / 100.0;
    if (reb_frac < 0.10) reb_frac = 0.10;
    if (reb_frac > 0.80) reb_frac = 0.80;

    if (!d->snap_fired && (d->n == 0 || g < d->layer_min_g)) {
        d->layer_min_g = g;
        d->peak_deg = deg;
        d->reb_hold = 0;
        d->buoy_hold = 0;
    }
    /* A below-floor release is provisional. Even a small later rise across
     * the floor requires a real rebound before braking or snap-off. */
    if (d->nopeel && !d->snap_fired && -d->layer_min_g >= pmin) {
        d->nopeel = 0;
        d->reb_lost = 1;
    }
    if (!d->vfast_boosted && !d->snap_fired && (d->n == 0 || g < d->pre_vfast_min_g))
        d->pre_vfast_min_g = g;
    sp_track_pull(d, g);
    d->prev_g = g;
    d->last_g = g;
    d->last_sample_deg = deg;
    d->n++;

    rebounded = (-d->layer_min_g < pmin) ||
                ((g - d->layer_min_g) >= reb_frac * (-d->layer_min_g));

    if (-d->layer_min_g >= pmin && rebounded)
        d->reb_hold++;
    else
        d->reb_hold = 0;

    /* Buoyancy-floor drain release: near-threshold submerged-plate wave (pmin..2*pmin) that has
     * stopped pulling deeper for >= 20 deg and already recovered >= 15% (draining, not stuck to FEP). */
    if (-d->layer_min_g >= pmin && -d->layer_min_g <= pmin * 2.0 &&
        deg - d->peak_deg >= 20.0 && (g - d->layer_min_g) >= 0.15 * (-d->layer_min_g))
        d->buoy_hold++;
    else
        d->buoy_hold = 0;

    /* If force pulls back below the separation rebound threshold after an early peak_sep
     * (even without exceeding sep_min_g by >150 g, e.g. 2-stage peel on a large flat monolith),
     * hold braking until a genuine nrise rebound confirms full detachment. */
    if (d->peak_sep && !d->snap_fired && -d->layer_min_g >= pmin) {
        if (-d->layer_min_g > pmin * 2.0) {
            if (!rebounded)
                d->reb_lost = 1;
        } else if ((g - d->layer_min_g) < 0.15 * (-d->layer_min_g)) {
            d->reb_lost = 1;
        }
    }

    if (d->reb_lost)
        d->unstable = 1;
    {
        int nrise = d->nrise > 0 ? d->nrise : SP_DL_NRISE;
        if (!d->peak_sep && -d->layer_min_g >= pmin &&
            (d->reb_hold >= nrise || d->buoy_hold >= nrise)) {
            d->peak_sep = 1;
            d->recovered_g = g;
            d->reb_lost = 0;
            d->sep_min_g = d->layer_min_g;
            d->sep_deg = deg;
        } else if (!d->snap_fired && (d->peak_sep || d->nopeel) &&
                   -d->layer_min_g >= pmin &&
                   (d->reb_lost || d->layer_min_g < d->sep_min_g - 150.0) &&
                   (d->reb_hold >= nrise || d->buoy_hold >= nrise)) {
            /* Secondary peel or post-relapse detachment confirmed with full nrise debounce:
             * clear reb_lost, advance sep_min_g and shift follow-through reference (sep_deg / vfast_deg). */
            d->peak_sep = 1;
            d->reb_lost = 0;
            d->sep_min_g = d->layer_min_g;
            d->sep_deg = deg;
            if (d->vfast_fired && !d->triggered)
                d->vfast_deg = deg;
        }
    }
    /* Require at least one live gauge sample near/past npdeg so a dead or stalled sensor
     * never triggers nopeel and reverses Dynamic Tilt early at min_deg (45 deg). */
    if (d->n > 0 && d->last_sample_deg >= npdeg - 10.0 &&
        !d->peak_sep && !d->nopeel && deg >= npdeg && -d->layer_min_g < pmin) {
        d->nopeel = 1;
        d->sep_min_g = d->layer_min_g;
        d->sep_deg = deg;
    }

    return sp_det_eval_triggers(d, cfg, deg);
}

/* Angle-only check between gauge samples (same bitmask as sp_det_feed):
 * ensures nopeel and follow-through stop angle fire with <1 deg precision even at high speed. */
static int sp_det_angle(struct sp_det *d, const struct sp_cfg *cfg, double deg)
{
    double pmin = d->peak_min > 0.0 ? d->peak_min : SP_DL_PEAKMIN;
    double npdeg = d->nopeel_deg >= SP_DL_NOPEEL ? d->nopeel_deg : SP_DL_NOPEEL;
    if (deg < 0.0)
        return 0;

    /* Require at least one live gauge sample near/past npdeg so a dead or stalled sensor
     * never triggers nopeel and reverses Dynamic Tilt early at min_deg (45 deg). */
    if (d->n > 0 && d->last_sample_deg >= npdeg - 10.0 &&
        !d->peak_sep && !d->nopeel && deg >= npdeg && -d->layer_min_g < pmin) {
        d->nopeel = 1;
        d->sep_min_g = d->layer_min_g;
        d->sep_deg = deg;
    }
    return sp_det_eval_triggers(d, cfg, deg);
}

#endif
