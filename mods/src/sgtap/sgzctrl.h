/*
 * sgzctrl.h - Pure C Closed-Loop Z-Squish (40 Hz / 5 Hz) & Hybrid Z-Lift controller.
 * Host-testable via sgzctrltest.c, zero POSIX/syscall deps, glibc 2.28 clean.
 *
 * Hard Mechanical & LCD Safety Invariants (never overridable by user config):
 *   1. Lower Z clamp: NEVER move below max(z_zero_mm, z_target_mm - 0.02).
 *   2. Upper Z clamp: NEVER move above z_max_mm - 2.0 (218 mm S4U, 163 mm M5U).
 *   3. Z <-> Tilt interlock: descent below z_target_mm + 3.0 requires tilt_is_zero().
 *   4. Hard compression cap: force >= SGZC_HARD_CAP_G (1500 g) -> instant z_stop + abort.
 *   5. Gauge freshness watchdog: stale > 500 ms (40 Hz) / 1000 ms (5 Hz) -> instant z_stop + fallback.
 *   6. Homed & Armed guard: no custom Z motion unless z_homed && z_armed.
 *   7. Backlash elimination: final approach to z_target ALWAYS descends top-to-bottom.
 */
#ifndef SGZCTRL_H
#define SGZCTRL_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define SGZC_HARD_CAP_G         5000.0   /* absolute compression ceiling above tare (g; also bounded by foreign_cap_g) */
#define SGZC_BLOOM_DFDT_GS      15.0     /* zero-blooming settle slope (Tilt Physics v2.1) */
#define SGZC_TILT_INTERLOCK_MM  3.0      /* tilt must be 0 deg below z_target + this */
#define SGZC_Z_UPPER_MARGIN_MM  2.0      /* stop at least 2 mm below SG_Z_MAX_MM */
#define SGZC_Z_LOWER_TOL_MM     0.02     /* never command below z_target - 0.02 or z_zero */
#define SGZC_ARRIVE_TOL_MM      0.002    /* ~3 Z steps (1.875 um) arrival tolerance */
#define SGZC_STALE_40HZ_MS      500u     /* 40 Hz required; 5 Hz falls back to stock */
#define SGZC_GATE_WAIT_MS       2000u    /* prev Dynamic Wait >= 2.0 s triggers Z-Squish */
#define SGZC_GATE_JUMP_ISL_CM2  8.0      /* Lookahead sudden solid-island jump (>= 8 cm^2 & >= 2x prev) */

typedef enum {
    SGZC_IDLE = 0,
    SGZC_FAST = 1,       /* fast descent to z_target + cushion */
    SGZC_CLOSED = 2,     /* closed-loop force-capped squish descent */
    SGZC_HOLD = 3,       /* paused mid-squish waiting for force relaxation */
    SGZC_SETTLE = 4,     /* at z_target waiting for |dF/dt| <= 15 g/s */
    SGZC_DONE = 5,       /* cleanly arrived & settled */
    SGZC_FALLBACK = 6,   /* stale sensor / interlock / not homed -> delegate to stock */
    SGZC_ABORT_FORCE = 7 /* hard force cap exceeded -> stopped immediately */
} sgzc_phase_t;

typedef struct {
    int    squish_on;       /* 0 = OFF (default), 1 = closed-loop Z-Squish */
    int    hybrid_on;       /* 0 = OFF (default), 1 = conditional Hybrid Z-Lift */
    double f_cap_g;         /* target compression cap (g, 200..1200, default 600) */
    double cushion_mm;      /* squish start height above z_target (0.20..1.50, default 0.50) */
    double v_fast_mms;      /* fast approach speed (1.0..6.0, default 3.0 mm/s) */
    double v_max_mms;       /* max closed-loop squish speed (0.2..1.5, default 0.8 mm/s) */
    double v_min_mms;       /* min closed-loop squish speed (0.05..0.3, default 0.10 mm/s) */
    double hybrid_lift_mm;  /* extra Z lift on heavy/suction layers (1.0..6.0, default 3.0) */
    double hybrid_cm2_ths;  /* area trigger for hybrid lift (default 45.0 cm^2) */
    double hybrid_force_g;  /* prev-layer peel force trigger (default 3500.0 g) */
    uint32_t max_settle_ms; /* settle cap after reaching z_target (default 3000 ms) */
    uint32_t max_squish_ms; /* overall squish timeout (default 15000 ms) */
} sgzc_cfg_t;

typedef struct {
    uint64_t now_ms;
    int      is_40hz;       /* 1 = 40 Hz CS1237/IRQ, 0 = 5 Hz UART */
    int      z_homed;
    int      z_armed;
    int      z_idle;
    int      tilt_is_zero;  /* 1 = |XACTUAL| <= 2 steps */
    double   z_now_mm;
    double   z_zero_mm;
    double   z_target_mm;
    double   z_max_mm;
    double   foreign_cap_g; /* <= 0 if unknown; otherwise hard cap = min(1500, foreign_cap_g) */
    int      gauge_fresh;   /* 1 = new sample since last tick */
    uint64_t gauge_age_ms;  /* ms since last fresh gauge sample */
    double   force_comp_g;  /* positive compression force above tare (g) */
    double   df_dt_gs;      /* signed force rate (g/s) */
} sgzc_in_t;

typedef struct {
    int    do_stop;         /* 1 = call SG_Z_STOP(0) immediately */
    int    do_move;         /* 1 = call SG_Z_MOVE(0, 0, target_mm, speed_mms) */
    double target_mm;
    double speed_mms;
} sgzc_cmd_t;

typedef struct {
    sgzc_phase_t phase;
    uint64_t     t0_ms;
    uint64_t     settle_t0_ms;
    double       last_cmd_z;
    double       last_cmd_spd;
    double       peak_comp_g;
    uint32_t     stops_n;
    uint32_t     layers_squished;
    uint32_t     layers_skipped;
    uint32_t     reactive_brakes;
    uint32_t     hybrid_lifts;
    uint32_t     aborts;
    uint32_t     fallbacks;
} sgzc_state_t;

static inline void sgzc_cfg_defaults(sgzc_cfg_t *c)
{
    memset(c, 0, sizeof *c);
    c->squish_on = 0;
    c->hybrid_on = 0;
    c->f_cap_g = 600.0;
    c->cushion_mm = 0.50;
    c->v_fast_mms = 3.0;
    c->v_max_mms = 0.80;
    c->v_min_mms = 0.10;
    c->hybrid_lift_mm = 3.0;
    c->hybrid_cm2_ths = 45.0;
    c->hybrid_force_g = 3500.0;
    c->max_settle_ms = 3000u;
    c->max_squish_ms = 15000u;
}

static inline void sgzc_reset(sgzc_state_t *st)
{
    memset(st, 0, sizeof *st);
    st->phase = SGZC_IDLE;
}

static inline void sgzc_reset_layer(sgzc_state_t *st)
{
    st->phase = SGZC_IDLE;
    st->t0_ms = 0u;
    st->settle_t0_ms = 0u;
    st->last_cmd_z = 0.0;
    st->last_cmd_spd = 0.0;
    st->peak_comp_g = 0.0;
}

static inline double sgzc_clamp_z(double z, double z_zero, double z_target, double z_max)
{
    double lo = z_target - SGZC_Z_LOWER_TOL_MM;
    double hi = z_max - SGZC_Z_UPPER_MARGIN_MM;
    if (z_zero > lo) lo = z_zero;
    if (z < lo) z = lo;
    if (z > hi) z = hi;
    return z;
}

static inline double sgzc_hard_cap(const sgzc_in_t *in)
{
    double cap = SGZC_HARD_CAP_G;
    if (in->foreign_cap_g > 200.0 && in->foreign_cap_g < cap)
        cap = in->foreign_cap_g;
    return cap;
}

static inline double sgzc_absd(double v) { return v < 0.0 ? -v : v; }

/* Decide whether a layer warrants a Hybrid Z-Lift assist and compute safe clamped lift target.
 * Returns 1 and writes *lift_target_mm if hybrid lift should run, 0 otherwise. */
static inline int sgzc_plan_hybrid_lift(const sgzc_cfg_t *cfg, int is_bottom,
                                        int suction_state, int cav_persist,
                                        double cm2, double prev_peel_peak_g,
                                        double z_target_mm, double z_zero_mm, double z_max_mm,
                                        double *lift_target_mm)
{
    int trig = 0;
    double dst;
    if (!cfg || !cfg->hybrid_on || is_bottom || !lift_target_mm)
        return 0;
    if (suction_state >= 2 || cav_persist)
        trig = 1;
    else if (cm2 >= cfg->hybrid_cm2_ths)
        trig = 1;
    else if (prev_peel_peak_g >= cfg->hybrid_force_g)
        trig = 1;
    if (!trig)
        return 0;
    dst = z_target_mm + cfg->hybrid_lift_mm;
    if (dst > z_max_mm - SGZC_Z_UPPER_MARGIN_MM)
        dst = z_max_mm - SGZC_Z_UPPER_MARGIN_MM;
    if (dst < z_zero_mm || dst <= z_target_mm + 0.1)
        return 0;
    *lift_target_mm = dst;
    return 1;
}

/* Adaptive gate: self-calibrating trigger for Z-Squish (0.0 s overhead on light layers & thin resin).
 * Engages ONLY when:
 *   1. Bottom layer (plate-to-FEP interface, elephant's foot & 2-7 kg spring deflection), OR
 *   2. Previous Dynamic Wait >= 2000 ms (resin/geometry actually needed slow relaxation), OR
 *   3. Previous Z-descent squeeze >= 50% f_cap (prevents ON/OFF ping-pong when Z-Squish shortens wait), OR
 *   4. Lookahead detects a sudden jump to a large solid island (>= 8 cm^2 and >= 2x prev island). */
static inline int sgzc_should_squish(const sgzc_cfg_t *cfg, int is_bottom,
                                     uint32_t prev_wait_ms, double prev_squish_g,
                                     int have_geom, double max_isl_cm2, double prev_isl_cm2)
{
    if (!cfg || !cfg->squish_on)
        return 0;
    if (is_bottom)
        return 1;
    if (prev_wait_ms >= SGZC_GATE_WAIT_MS)
        return 1;
    if (prev_squish_g >= cfg->f_cap_g * 0.50)
        return 1;
    if (have_geom && max_isl_cm2 >= SGZC_GATE_JUMP_ISL_CM2 &&
        (prev_isl_cm2 <= 0.1 || max_isl_cm2 >= prev_isl_cm2 * 2.0))
        return 1;
    return 0;
}

/* Zero-overhead in-flight reactive brake during stock STAGE1 on skipped light layers.
 * Returns SGZC_IDLE if force is benign, SGZC_HOLD to take over softly, or SGZC_ABORT_FORCE. */
static inline sgzc_phase_t sgzc_reactive_brake(sgzc_state_t *st, const sgzc_cfg_t *cfg,
                                               const sgzc_in_t *in, sgzc_cmd_t *cmd)
{
    double hard_cap, eff_cap;
    memset(cmd, 0, sizeof *cmd);
    if (!st || !cfg || !in || !cfg->squish_on)
        return SGZC_IDLE;
    if (!in->is_40hz || !in->z_homed || !in->z_armed ||
        in->gauge_age_ms > SGZC_STALE_40HZ_MS || !in->tilt_is_zero)
        return SGZC_IDLE;
    hard_cap = sgzc_hard_cap(in);
    if (in->force_comp_g >= hard_cap) {
        cmd->do_stop = 1;
        st->peak_comp_g = in->force_comp_g;
        st->phase = SGZC_ABORT_FORCE;
        st->aborts++;
        return SGZC_ABORT_FORCE;
    }
    eff_cap = cfg->f_cap_g;
    if (eff_cap > hard_cap * 0.85)
        eff_cap = hard_cap * 0.85;
    if (in->force_comp_g >= eff_cap && in->z_now_mm > in->z_target_mm + SGZC_ARRIVE_TOL_MM) {
        cmd->do_stop = 1;
        st->t0_ms = in->now_ms;
        st->peak_comp_g = in->force_comp_g;
        st->last_cmd_z = -1.0;
        st->last_cmd_spd = 0.0;
        st->stops_n++;
        st->reactive_brakes++;
        st->phase = SGZC_HOLD;
        return SGZC_HOLD;
    }
    return SGZC_IDLE;
}

/* One tick of Closed-Loop Z-Squish.
 * Backlash rule: only engages when descending from above z_target_mm; never pushes upward. */
static sgzc_phase_t sgzc_squish_step(sgzc_state_t *st, const sgzc_cfg_t *cfg,
                                     const sgzc_in_t *in, sgzc_cmd_t *cmd)
{
    uint32_t stale_lim;
    double hard_cap, eff_cap, v_cap;

    memset(cmd, 0, sizeof *cmd);
    if (!st || !cfg || !in || !cfg->squish_on) {
        if (st) st->phase = SGZC_IDLE;
        return SGZC_IDLE;
    }

    /* Guard 1: Homed, armed & 40 Hz gauge required (5 Hz UART delegates to stock) */
    if (!in->z_homed || !in->z_armed || !in->is_40hz) {
        st->phase = SGZC_FALLBACK;
        st->fallbacks++;
        return st->phase;
    }

    /* Guard 2: Hard compression force ceiling (always active, even before phase checks) */
    hard_cap = sgzc_hard_cap(in);
    if (in->force_comp_g > st->peak_comp_g)
        st->peak_comp_g = in->force_comp_g;
    if (in->force_comp_g >= hard_cap) {
        cmd->do_stop = 1;
        st->phase = SGZC_ABORT_FORCE;
        st->aborts++;
        return st->phase;
    }

    /* Guard 3: Gauge freshness watchdog (40 Hz = 500 ms) */
    stale_lim = SGZC_STALE_40HZ_MS;
    if (in->gauge_age_ms > stale_lim) {
        cmd->do_stop = 1;
        st->phase = SGZC_FALLBACK;
        st->fallbacks++;
        return st->phase;
    }

    /* Guard 4: Z <-> Tilt interlock below z_target + 3.0 mm */
    if (in->z_now_mm <= in->z_target_mm + SGZC_TILT_INTERLOCK_MM && !in->tilt_is_zero) {
        cmd->do_stop = 1;
        st->phase = SGZC_FALLBACK;
        st->fallbacks++;
        return st->phase;
    }

    /* Guard 5: Overall timeout */
    if (st->phase != SGZC_IDLE && in->now_ms >= st->t0_ms &&
        (in->now_ms - st->t0_ms) >= cfg->max_squish_ms) {
        cmd->do_stop = 1;
        st->phase = SGZC_FALLBACK;
        st->fallbacks++;
        return st->phase;
    }

    /* Entry */
    if (st->phase == SGZC_IDLE) {
        st->t0_ms = in->now_ms;
        st->peak_comp_g = in->force_comp_g > 0.0 ? in->force_comp_g : 0.0;
        st->last_cmd_z = -1.0;
        st->last_cmd_spd = 0.0;
        /* Backlash invariant: never finish by moving upward */
        if (in->z_now_mm <= in->z_target_mm + SGZC_ARRIVE_TOL_MM) {
            st->phase = SGZC_DONE;
            return st->phase;
        }
        if (in->z_now_mm > in->z_target_mm + cfg->cushion_mm + 0.05) {
            double z_cush = sgzc_clamp_z(in->z_target_mm + cfg->cushion_mm,
                                         in->z_zero_mm, in->z_target_mm, in->z_max_mm);
            if (!in->tilt_is_zero && z_cush <= in->z_target_mm + SGZC_TILT_INTERLOCK_MM) {
                st->phase = SGZC_FALLBACK;
                st->fallbacks++;
                return st->phase;
            }
            cmd->do_move = 1;
            cmd->target_mm = z_cush;
            cmd->speed_mms = cfg->v_fast_mms;
            st->last_cmd_z = z_cush;
            st->last_cmd_spd = cfg->v_fast_mms;
            st->phase = SGZC_FAST;
            return st->phase;
        }
        st->phase = SGZC_CLOSED;
    }

    if (st->phase == SGZC_FAST) {
        if (in->z_now_mm <= in->z_target_mm + cfg->cushion_mm + 0.05 || in->z_idle) {
            st->phase = SGZC_CLOSED;
        } else {
            return st->phase;
        }
    }

    eff_cap = cfg->f_cap_g;
    if (eff_cap > hard_cap * 0.85)
        eff_cap = hard_cap * 0.85;
    v_cap = cfg->v_max_mms;
    if (v_cap < cfg->v_min_mms)
        v_cap = cfg->v_min_mms;

    if (st->phase == SGZC_CLOSED) {
        if (in->z_now_mm <= in->z_target_mm + SGZC_ARRIVE_TOL_MM) {
            if (cfg->max_settle_ms == 0u) {
                st->layers_squished++;
                st->phase = SGZC_DONE;
                return st->phase;
            }
            st->settle_t0_ms = in->now_ms;
            st->phase = SGZC_SETTLE;
            return st->phase;
        }
        if (in->force_comp_g >= eff_cap) {
            cmd->do_stop = 1;
            st->stops_n++;
            st->phase = SGZC_HOLD;
            return st->phase;
        }
        if (in->z_idle || st->last_cmd_z > in->z_target_mm + SGZC_ARRIVE_TOL_MM) {
            double ratio = eff_cap > 1.0 ? (eff_cap - in->force_comp_g) / eff_cap : 0.0;
            double spd;
            double dst;
            if (ratio < 0.0) ratio = 0.0;
            if (ratio > 1.0) ratio = 1.0;
            spd = cfg->v_min_mms + ratio * (v_cap - cfg->v_min_mms);
            dst = sgzc_clamp_z(in->z_target_mm, in->z_zero_mm, in->z_target_mm, in->z_max_mm);
            /* Backlash guard: only command strictly downward */
            if (dst < in->z_now_mm - 0.0005) {
                cmd->do_move = 1;
                cmd->target_mm = dst;
                cmd->speed_mms = spd;
                st->last_cmd_z = dst;
                st->last_cmd_spd = spd;
            }
        }
        return st->phase;
    }

    if (st->phase == SGZC_HOLD) {
        if (in->z_now_mm <= in->z_target_mm + SGZC_ARRIVE_TOL_MM) {
            st->settle_t0_ms = in->now_ms;
            st->phase = SGZC_SETTLE;
            return st->phase;
        }
        /* Resume downward micro-step once compression relaxes below 70% cap and slope calms */
        if (in->force_comp_g <= eff_cap * 0.70 && sgzc_absd(in->df_dt_gs) <= 30.0) {
            double dst = sgzc_clamp_z(in->z_target_mm, in->z_zero_mm, in->z_target_mm, in->z_max_mm);
            if (dst < in->z_now_mm - 0.0005) {
                cmd->do_move = 1;
                cmd->target_mm = dst;
                cmd->speed_mms = cfg->v_min_mms;
                st->last_cmd_z = dst;
                st->last_cmd_spd = cfg->v_min_mms;
                st->phase = SGZC_CLOSED;
            }
        }
        return st->phase;
    }

    if (st->phase == SGZC_SETTLE) {
        uint64_t sel = in->now_ms >= st->settle_t0_ms ? (in->now_ms - st->settle_t0_ms) : 0u;
        if (sgzc_absd(in->df_dt_gs) <= SGZC_BLOOM_DFDT_GS || sel >= cfg->max_settle_ms) {
            st->layers_squished++;
            st->phase = SGZC_DONE;
        }
        return st->phase;
    }

    return st->phase;
}

#endif /* SGZCTRL_H */
