/*
 * sgpeel.c - Unified Peel & Separation Detector (Option A: shared by Dynamic Lift & Dynamic Tilt).
 *
 * #included by sgtap.c before sgtilt.c (which executes the fq6630 hardware stop, Dynamic Lift
 * vfast switch, and axis->cur_steps sync), and unit-tested standalone on host (sgpeeltest.c).
 *
 * Zero libm dependency (uses tiny pure-C sqrt / acos helpers).
 *
 * How it works on every release move (0..140 deg eccentric crank rotation):
 *   1. Feed-forward Geometry Gate from sglayer.c (verified orientation on both 12K and 16K:
 *      row 0 = front dropping edge, row MAX = rear vat hinge):
 *        - ymax_frac in [0, 1] = rear-most lit row (closest to the vat hinge, peels LAST).
 *        - area_cm2 = lit cross-section area of the cured layer.
 *        - Computes theta_geom via eccentric crank cosine law (1 - cos(theta)) / (1 - cos(140 deg))
 *          scaled by hinge lever arm (1 - 0.68 * ymax_frac) and user-tunable geom_pct (50..150%).
 *        - Three modes (vis_mode): 0 = Off, 1 = Multi-part only (zones >= 2 or no image), 2 = Always.
 *        - Shared by BOTH Dynamic Lift (vfast_gate) and Dynamic Tilt (gate_deg).
 *   2. Unified Separation Detector (drives BOTH Dynamic Lift and Dynamic Tilt):
 *        - Tracks layer_min_g (most negative force) and peak_deg (angle of peak).
 *        - Separation confirmed (peak_sep = 1) when:
 *            a) -layer_min_g >= SP_DL_PEAKMIN (100 g),
 *            b) SP_DL_NRISE consecutive rising samples (> 2 g each: 4 on 12K 40 Hz, 2 on 16K 5 Hz),
 *            c) force has rebounded at least cfg.grad_g % (rebound_pct, default 35%) from layer_min_g.
 *        - No-peel confirmed (nopeel = 1) when deg >= SP_DL_NOPEEL (20 deg) and -layer_min_g < 100 g.
 *        - Dynamic Lift vfast (bit 1) fires once when (peak_sep || nopeel), deg >= vfast_gate,
 *          and force is currently rebounded >= rebound_pct (recording sep_deg = deg).
 *   3. Dynamic Tilt early-stop (bit 0):
 *        - Fires once after separation is confirmed (vfast_fired == 1), at:
 *            deg >= max(gate_deg, sep_deg + cfg.win_deg)   (win_deg = Follow-through angle)
 *        - Live secondary-pull guard: if a deeper/second pull drops current force back below
 *          rebound_pct during follow-through, braking is held until force rebounds again.
 *   4. Base / transition layers (1-based layer <= cfg.base_layers):
 *        - Enforces floor of cfg.base_deg (default 110 deg) so bottom layers always peel cleanly.
 */
#ifndef SGPEEL_C
#define SGPEEL_C

#include <stdint.h>
#include <string.h>

#define SP_MAX_DEG    140.0
#define SP_CRANK_140  1.766044443118978 /* 1 - cos(140 deg) */
#ifdef SGTAP_12K
#define SP_DL_PEAKMIN 350.0             /* 12K: plate buoyancy loss alone is ~300-325 g; <350 g = no peel */
#define SP_DL_NRISE   4                 /* 12K CS1237 40 Hz: 4 samples = ~100 ms */
#else
#define SP_DL_PEAKMIN 100.0             /* 16K: g, smaller = no peel */
#define SP_DL_NRISE   2                 /* 16K UART 5 Hz: 2 samples = ~400 ms */
#endif
#define SP_DL_NOPEEL  20.0              /* deg with < 100 g = no peel */

struct sp_cfg {
    int on;            /* 0 = OFF (observe-only), 1 = active dynamic tilt shortening */
    int min_deg;       /* hard minimum tilt angle for normal layers (40..130, default 40) */
    int base_deg;      /* minimum tilt angle for base/transition layers (60..140, default 110) */
    int base_layers;   /* 1-based layer count treated as base/transition (0..50, default 30) */
    double win_deg;    /* follow-through angle after separation in degrees (0..40, default 12.0) */
    double grad_g;     /* rebound % from peel peak required for separation (10..80, default 35.0) */
    double band_g;     /* legacy reserved field (kept for 9-field wire/snapshot compatibility) */
    int vis_mode;      /* 0 = off, 1 = multi-part only (zones >= 2), 2 = always */
    int geom_pct;      /* geometry gate scale in % (50..150, default 100) */
};

struct sp_geom {
    int valid;         /* 1 = decoded layer image available */
    double cm2;        /* lit area cm^2 */
    double ymin;       /* front-most lit row [0..1] */
    double ymax;       /* rear-most lit row [0..1] (closest to vat hinge) */
    int zones;         /* distinct front-to-back object bands */
};

struct sp_det {
    double base_raw, k;
    double gate_deg;           /* hard minimum angle before stop is allowed */
    double geom_deg;           /* geometry-computed minimum angle (for telemetry & vfast gate) */
    double vfast_gate;         /* minimum angle before Dynamic Lift vfast speedup is allowed */
    double layer_min_g;        /* most negative force seen so far on this release */
    double peak_deg;           /* tilt angle at layer_min_g */
    double last_g;             /* most recent force reading (g) */
    double prev_g;             /* previous sample (g) for rising-sample tracker */
    int n;                     /* total samples fed */
    int reb_hold;              /* consecutive samples held above rebound_pct threshold */
    int peak_sep;              /* 1 = peak-recovery seen (-min >= 100 g + reb_hold >= NRISE) */
    int nopeel;                /* 1 = no-peel seen (deg >= 20 & -min < 100 g) */
    int vfast_fired;           /* 1 = unified detector approved Dynamic Lift vfast speedup */
    double vfast_deg;          /* angle at which separation / vfast fired (sep_deg) */
    double sep_min_g;          /* layer_min_g at the moment vfast_fired became 1 */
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
    c->min_deg = 40;
    c->base_deg = 110;
    c->base_layers = 30;
    c->win_deg = 12.0;
    c->grad_g = 35.0;  /* rebound % */
    c->band_g = 0.0;   /* legacy reserved */
    c->vis_mode = 0;
    c->geom_pct = 100;
}

static void sp_cfg_clamp(struct sp_cfg *c)
{
    c->on = c->on ? 1 : 0;
    if (c->min_deg < 40) c->min_deg = 40;
    if (c->min_deg > 130) c->min_deg = 130;
    if (c->base_deg < 60) c->base_deg = 60;
    if (c->base_deg > 140) c->base_deg = 140;
    if (c->base_deg < c->min_deg) c->base_deg = c->min_deg;
    if (c->base_layers < 0) c->base_layers = 0;
    if (c->base_layers > 50) c->base_layers = 50;
    if (c->win_deg < 0.0) c->win_deg = 0.0;
    if (c->win_deg > 40.0) c->win_deg = 40.0;
    if (c->grad_g < 10.0) c->grad_g = 10.0;
    if (c->grad_g > 80.0) c->grad_g = 80.0;
    if (c->band_g < 0.0) c->band_g = 0.0;
    if (c->band_g > 100.0) c->band_g = 100.0;
    if (c->vis_mode < 0) c->vis_mode = 0;
    if (c->vis_mode > 2) c->vis_mode = 2;
    if (c->geom_pct < 50) c->geom_pct = 50;
    if (c->geom_pct > 150) c->geom_pct = 150;
}

/* Geometry-based minimum crank angle (deg) from layer image (hinge at ymax = 1.0) */
static double sp_geom_angle(const struct sp_geom *gm, int geom_pct)
{
    double ymax, cm2, lever, d_part, d_need, c, scale;
    if (!gm || !gm->valid)
        return 128.0;                  /* conservative fallback when no layer image is available */
    if (gm->cm2 <= 0.001)
        return 45.0;                   /* blank layer */
    ymax = gm->ymax;
    if (ymax < 0.0) ymax = 0.0;
    if (ymax > 1.0) ymax = 1.0;
    cm2 = gm->cm2 < 0.0 ? 0.0 : gm->cm2;
    scale = (geom_pct >= 50 && geom_pct <= 150) ? (double)geom_pct / 100.0 : 1.0;
    lever = 1.0 - 0.68 * ymax;         /* 1.00 at front dropping edge -> 0.32 at rear hinge */
    {
        double area_f = sp_sqrt(cm2 / 60.0);
        if (area_f > 1.0) area_f = 1.0;
        d_part = (0.08 + 0.18 * area_f) * scale; /* calibrated peel clearance + FEP tenting */
    }
    d_need = d_part / lever;
    if (d_need >= 0.96)
        return 128.0;
    c = 1.0 - SP_CRANK_140 * d_need;
    return sp_acos_deg(c);
}

static int sp_vis_active(const struct sp_cfg *cfg, const struct sp_geom *gm)
{
    if (cfg->vis_mode == 2)
        return 1;
    if (cfg->vis_mode == 1)
        return (!gm || !gm->valid || gm->zones >= 2) ? 1 : 0;
    return 0;
}

static void sp_det_start(struct sp_det *d, const struct sp_cfg *cfg,
                         const struct sp_geom *gm, int layer1,
                         double base_raw, double k)
{
    double gate, gdeg;
    int vact;
    memset(d, 0, sizeof *d);
    d->base_raw = base_raw;
    d->k = k > 0.0 ? k : 100.33;
    gdeg = sp_geom_angle(gm, cfg->geom_pct);
    vact = sp_vis_active(cfg, gm);
    d->geom_deg = gdeg;
    d->vfast_gate = vact ? gdeg : 0.0;
    gate = (double)cfg->min_deg;
    if (vact && gdeg > gate)
        gate = gdeg;
    if (layer1 <= cfg->base_layers && (double)cfg->base_deg > gate)
        gate = (double)cfg->base_deg;
    if (gate > SP_MAX_DEG - 4.0)
        gate = SP_MAX_DEG - 4.0;
    d->gate_deg = gate;
}

/* Rebound % of current reading relative to layer_min_g (0..100+ when peak < 0, else 100) */
static double sp_rebound_pct(const struct sp_det *d)
{
    if (d->layer_min_g >= -1.0)
        return 100.0;
    return ((d->last_g - d->layer_min_g) / (-d->layer_min_g)) * 100.0;
}

/* Feed one gauge sample (raw, deg):
 * Returns bitmask:
 *   bit 0 (1) = Dynamic Tilt early-stop condition met (once per release)
 *   bit 1 (2) = Dynamic Lift vfast speed-up approved (once per release)
 */
static int sp_det_feed(struct sp_det *d, const struct sp_cfg *cfg, double raw, double deg)
{
    double g, reb_frac;
    int ev = 0, rebounded, sec_pull;
    if (deg < 0.0)
        return 0;
    g = (raw - d->base_raw) / d->k;
    reb_frac = cfg->grad_g / 100.0;
    if (reb_frac < 0.10) reb_frac = 0.10;
    if (reb_frac > 0.80) reb_frac = 0.80;

    if (d->n == 0 || g < d->layer_min_g) {
        d->layer_min_g = g;
        d->peak_deg = deg;
        d->reb_hold = 0;
    }
    d->prev_g = g;
    d->last_g = g;
    d->n++;

    rebounded = (-d->layer_min_g < SP_DL_PEAKMIN) ||
                ((g - d->layer_min_g) >= reb_frac * (-d->layer_min_g));

    if (-d->layer_min_g >= SP_DL_PEAKMIN && rebounded)
        d->reb_hold++;
    else
        d->reb_hold = 0;

    if (!d->peak_sep && -d->layer_min_g >= SP_DL_PEAKMIN && d->reb_hold >= SP_DL_NRISE) {
        d->peak_sep = 1;
        d->sep_min_g = d->layer_min_g;
    }
    if (!d->peak_sep && !d->nopeel && deg >= SP_DL_NOPEEL &&
        -d->layer_min_g < SP_DL_PEAKMIN) {
        d->nopeel = 1;
        d->sep_min_g = d->layer_min_g;
    }

    /* Secondary-pull guard: only holds vfast/braking if a genuinely deeper pull (> 150 g deeper
     * than sep_min_g) occurred after separation and has not yet rebounded (immune to plate buoyancy). */
    sec_pull = (d->peak_sep || d->nopeel) && (d->layer_min_g < d->sep_min_g - 150.0) && !rebounded;

    /* Unified separation trigger -> approves Dynamic Lift vfast (bit 1) */
    if (!d->vfast_fired && deg >= d->vfast_gate && (d->peak_sep || d->nopeel) && !sec_pull) {
        d->vfast_fired = 1;
        d->vfast_deg = deg;
        ev |= 2;
    }

    /* Unified Dynamic Tilt early-stop (bit 0): max(gate_deg, sep_deg + follow_through). */
    if (!d->triggered && d->vfast_fired && deg < SP_MAX_DEG - 4.0 && !sec_pull) {
        double stop_target = d->vfast_deg + cfg->win_deg;
        if (d->gate_deg > stop_target)
            stop_target = d->gate_deg;
        if (deg >= stop_target) {
            d->triggered = 1;
            d->trig_deg = deg;
            ev |= 1;
        }
    }

    return ev;
}

/* Angle-only check between gauge samples (same bitmask as sp_det_feed):
 * ensures nopeel (20 deg) and follow-through stop angle fire with <1 deg precision even at high vfast. */
static int sp_det_angle(struct sp_det *d, const struct sp_cfg *cfg, double deg)
{
    double reb_frac;
    int ev = 0, rebounded, sec_pull;
    if (deg < 0.0)
        return 0;
    reb_frac = cfg->grad_g / 100.0;
    if (reb_frac < 0.10) reb_frac = 0.10;
    if (reb_frac > 0.80) reb_frac = 0.80;
    rebounded = (-d->layer_min_g < SP_DL_PEAKMIN) ||
                ((d->last_g - d->layer_min_g) >= reb_frac * (-d->layer_min_g));

    if (!d->peak_sep && !d->nopeel && deg >= SP_DL_NOPEEL && -d->layer_min_g < SP_DL_PEAKMIN) {
        d->nopeel = 1;
        d->sep_min_g = d->layer_min_g;
    }
    sec_pull = (d->peak_sep || d->nopeel) && (d->layer_min_g < d->sep_min_g - 150.0) && !rebounded;
    if (!d->vfast_fired && deg >= d->vfast_gate && (d->peak_sep || d->nopeel) && !sec_pull) {
        d->vfast_fired = 1;
        d->vfast_deg = deg;
        ev |= 2;
    }
    if (!d->triggered && d->vfast_fired && deg < SP_MAX_DEG - 4.0 && !sec_pull) {
        double stop_target = d->vfast_deg + cfg->win_deg;
        if (d->gate_deg > stop_target)
            stop_target = d->gate_deg;
        if (deg >= stop_target) {
            d->triggered = 1;
            d->trig_deg = deg;
            ev |= 1;
        }
    }
    return ev;
}

#endif
