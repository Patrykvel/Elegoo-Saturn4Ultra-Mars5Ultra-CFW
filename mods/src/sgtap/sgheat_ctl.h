/*
 * sgheat_ctl.h - pure-C Continuous Print Heating controller & safety state machine.
 * Included by sgwait.c (inside libsgtap.so) and standalone by sgheattest.c on host.
 * Zero chitu globals, zero malloc, zero libc calls beyond <stdint.h> / <string.h>.
 *
 * Guarantees:
 *   - Never heats during pre-print phases (calibrate, probe, level, start, heat).
 *   - Leaves stock warm-up (mode 1) and pre-heat (mode 3) completely untouched.
 *   - Arms only once actual layer printing starts (wait, UV, or layer increment).
 *   - Turns OFF on last layer / print complete, pause, idle, or 120 s activity stall.
 *   - Guarantees OFF before & throughout UV exposure (both W_EXPO flag and UV PWM readback).
 *   - Guarantees OFF during fast tilt peel/release (phase "lift" > PHEAT_SLOW_PEEL_DS) for 144 W PSU headroom; allows heating during slow peel (<= 35 deg/s) so viscous lifts do not starve the vat heater.
 *   - Thermostat hysteresis (OFF at target + 0.3 C, 30 s hold, ON at <= target - 0.2 C).
 *   - Target capped to [PHEAT_TMIN, PHEAT_TMAX] (20..45 C); hard ceiling min(max_c - 1, 50 C).
 *   - Thermal runaway guard: 12 min continuous heating without >= 0.4 C rise -> latched OFF + alert.
 */
#ifndef SGHEAT_CTL_H
#define SGHEAT_CTL_H

#include <stdint.h>
#include <string.h>

#ifndef PHEAT_TMIN
#define PHEAT_TMIN            20
#endif
#ifndef PHEAT_TMAX
#define PHEAT_TMAX            45
#endif
#ifndef PHEAT_HARD_CAP_C
#define PHEAT_HARD_CAP_C      50.0
#endif
#ifndef PHEAT_OFF_BELOW
#define PHEAT_OFF_BELOW       (-0.3)
#endif
#ifndef PHEAT_ON_BELOW
#define PHEAT_ON_BELOW        0.2
#endif
#ifndef PHEAT_HOLD_US
#define PHEAT_HOLD_US         30000000ull
#endif
#ifndef PHEAT_GAP_MS
#define PHEAT_GAP_MS          350.0
#endif
#ifndef PHEAT_POLL_MS
#define PHEAT_POLL_MS         100.0
#endif
#ifndef PHEAT_REL_MS
#define PHEAT_REL_MS          350.0
#endif
#ifndef PHEAT_SHORT_WAIT_MS
#define PHEAT_SHORT_WAIT_MS   2500.0
#endif
#ifndef PHEAT_STALL_MS
#define PHEAT_STALL_MS        120000ull
#endif
#ifndef PHEAT_RUNAWAY_US
#define PHEAT_RUNAWAY_US      720000000ull
#endif
#ifndef PHEAT_RUNAWAY_MIN_C
#define PHEAT_RUNAWAY_MIN_C   0.4
#endif
#ifndef PHEAT_PREUV_TIMEOUT_MS
#define PHEAT_PREUV_TIMEOUT_MS 15000ull
#endif
#ifndef PHEAT_SLOW_PEEL_DS
#define PHEAT_SLOW_PEEL_DS    35.0
#endif

/* Stock mode 0 clears the latch before UV. Mode 2 then needs T < target
 * minus range2. Narrow wide restart bands to 0 only for our active pulse
 * so stock accepts T < target (centered hysteresis ON <= target - 0.2 C).
 * A saved value > 0 marks ownership. Never undo a concurrent stock edit. */
static inline void pheat_range_update(volatile int32_t *range, int32_t *saved, int pulse)
{
    int32_t cur = *range;
    if (*saved && cur != 0)
        *saved = 0;
    if (pulse && cur > 0) {
        *saved = cur;
        *range = 0;
    } else if (!pulse && *saved) {
        *range = *saved;
        *saved = 0;
    }
}

enum pheat_act {
    PHEAT_ACT_NONE = 0,
    PHEAT_ACT_OFF  = 1,
    PHEAT_ACT_ON   = 2
};

struct pheat_in {
    uint64_t now_ms;
    uint64_t now_us;
    int enabled;
    int p_valid;
    int last_or_done;
    int log_paused_or_idle;
    int pre_print_phase;
    uint32_t hw_mode;
    int exposing;
    int uv_pwm_on;
    int peel_phase;
    double peel_speed_ds;
    int wait_active;
    int wait_settled;
    double wait_el_ms;
    double wait_max_ms;
    int layer;
    uint64_t wait_t0;
    int temp_ok;
    double temp_c;
    int target_c;
    int max_c;
};

struct pheat_ctl {
    const char *decision; /* last controller tick, string literals only */
    int ours;
    int armed;
    int pre_uv;
    int uv_prev;
    int layer_heated;
    int last_tgt;
    int last_layer;
    int seen_layer;
    int runaway;
    int runaway_alert;
    uint64_t pre_uv_ms;
    uint64_t act_ms;
    uint64_t last_t0;
    uint64_t gov_off_us;
    uint64_t run_us;
    double run_start_c;
};

static void pheat_reset(struct pheat_ctl *c)
{
    memset(c, 0, sizeof *c);
    c->last_layer = -1;
    c->seen_layer = -1;
}

static int pheat_block_uv(struct pheat_ctl *c, uint64_t now_ms)
{
    int was_on = c->ours;
    c->ours = 0;
    c->pre_uv = 1;
    c->pre_uv_ms = now_ms;
    c->run_us = 0;
    return was_on;
}

static enum pheat_act pheat_step(struct pheat_ctl *c, const struct pheat_in *in)
{
    int uv_now, max_c;
    double hard_cap;

    /* 1. Disabled / invalid job / finished / paused / idle */
    if (!in->p_valid || !in->enabled || in->last_or_done || in->log_paused_or_idle) {
        int was_ours = c->ours;
        pheat_reset(c);
        c->decision = !in->p_valid ? "no_job" : !in->enabled ? "disabled" :
                      in->last_or_done ? "finished" : "paused_idle";
        return was_ours ? PHEAT_ACT_OFF : PHEAT_ACT_NONE;
    }

    /* 2. Stock print warm-up (1) or pre-heat (3): hands off */
    if (in->hw_mode == 1u || in->hw_mode == 3u) {
        c->decision = "stock";
        c->ours = 0;
        c->run_us = 0;
        return PHEAT_ACT_NONE;
    }

    /* 3. Pre-print phases (calibrate, probe, level, start, heat) */
    if (in->pre_print_phase) {
        c->decision = "pre_print";
        int was_ours = c->ours;
        c->ours = 0;
        c->armed = 0;
        c->run_us = 0;
        return was_ours ? PHEAT_ACT_OFF : PHEAT_ACT_NONE;
    }

    /* 4. Job arming & print-activity watchdog */
    uv_now = in->exposing || in->uv_pwm_on;
    if (in->wait_active || uv_now || (c->seen_layer >= 0 && in->layer >= 0 && in->layer != c->seen_layer))
        c->armed = 1;
    if (in->layer >= 0 && c->seen_layer < 0)
        c->seen_layer = in->layer;
    if (in->wait_active || uv_now || in->layer != c->last_layer || in->wait_t0 != c->last_t0) {
        c->act_ms = in->now_ms;
        c->last_layer = in->layer;
        c->last_t0 = in->wait_t0;
    }
    if (!c->armed) {
        c->decision = "unarmed";
        int was_ours = c->ours;
        c->ours = 0;
        c->run_us = 0;
        return was_ours ? PHEAT_ACT_OFF : PHEAT_ACT_NONE;
    }
    if (c->act_ms && in->now_ms > c->act_ms && (in->now_ms - c->act_ms) >= PHEAT_STALL_MS) {
        c->decision = "stall";
        c->armed = 0;
        c->ours = 0;
        c->run_us = 0;
        c->pre_uv = 0;
        return PHEAT_ACT_OFF;
    }

    /* 5. UV & pre-UV guard */
    if (c->uv_prev && !uv_now)
        c->pre_uv = 0;
    c->uv_prev = uv_now;
    if (c->pre_uv && !uv_now && in->now_ms > c->pre_uv_ms &&
        (in->now_ms - c->pre_uv_ms) >= PHEAT_PREUV_TIMEOUT_MS)
        c->pre_uv = 0;
    if (!uv_now && !c->pre_uv && in->wait_active &&
        (in->wait_settled || in->wait_el_ms >= in->wait_max_ms - PHEAT_GAP_MS - PHEAT_POLL_MS)) {
        c->pre_uv = 1;
        c->pre_uv_ms = in->now_ms;
    }
    if (uv_now || c->pre_uv) {
        c->decision = in->exposing ? "exposure" : in->uv_pwm_on ? "uv_pwm" : "pre_uv";
        c->ours = 0;
        c->run_us = 0;
        return PHEAT_ACT_OFF;
    }

    /* 5b. Peel / release phase guard: keep 128 W heater off during fast tilt moves (144 W PSU),
     * but allow heating during slow release (<= PHEAT_SLOW_PEEL_DS, e.g. viscous resin at 10-35 deg/s)
     * so long 5-10 s lifts do not starve the heater and cool the vat. */
    if (in->peel_phase &&
        !(in->peel_speed_ds > 0.0 && in->peel_speed_ds <= PHEAT_SLOW_PEEL_DS)) {
        c->decision = "peel";
        c->ours = 0;
        c->run_us = 0;
        return PHEAT_ACT_OFF;
    }

    /* 6. Hard ceiling & thermal runaway guard */
    if (c->runaway) {
        c->decision = "runaway";
        c->ours = 0;
        c->run_us = 0;
        return PHEAT_ACT_OFF;
    }
    max_c = (in->max_c >= 25 && in->max_c <= 65) ? in->max_c : 60;
    hard_cap = (double)max_c - 1.0;
    if (hard_cap > PHEAT_HARD_CAP_C)
        hard_cap = PHEAT_HARD_CAP_C;
    if (!in->temp_ok || in->target_c < PHEAT_TMIN || in->target_c > PHEAT_TMAX || in->temp_c >= hard_cap) {
        c->decision = !in->temp_ok ? "sensor" : in->temp_c >= hard_cap ? "ceiling" : "bad_target";
        c->ours = 0;
        c->run_us = 0;
        return PHEAT_ACT_OFF;
    }
    if (c->ours) {
        if (!c->run_us) {
            c->run_us = in->now_us ? in->now_us : 1ull;
            c->run_start_c = in->temp_c;
        } else if (in->temp_c >= c->run_start_c + PHEAT_RUNAWAY_MIN_C) {
            c->run_us = in->now_us ? in->now_us : 1ull;
            c->run_start_c = in->temp_c;
        } else if (in->now_us > c->run_us && (in->now_us - c->run_us) >= PHEAT_RUNAWAY_US) {
            c->decision = "runaway";
            c->runaway = 1;
            c->runaway_alert = 1;
            c->ours = 0;
            c->run_us = 0;
            return PHEAT_ACT_OFF;
        }
    }

    /* 7. Thermostat hysteresis (OFF at target + 0.3 C, 30 s hold, ON at <= target - 0.2 C) */
    if (in->target_c != c->last_tgt) {
        if (c->last_tgt > 0 && in->target_c > c->last_tgt)
            c->gov_off_us = 0;
        c->last_tgt = in->target_c;
    }
    if (!c->gov_off_us && in->temp_c >= (double)in->target_c - PHEAT_OFF_BELOW) {
        c->gov_off_us = in->now_us ? in->now_us : 1ull;
    } else if (c->gov_off_us && in->now_us >= c->gov_off_us &&
               (in->now_us - c->gov_off_us) >= PHEAT_HOLD_US &&
               in->temp_c <= (double)in->target_c - PHEAT_ON_BELOW) {
        c->gov_off_us = 0;
    }
    if (c->gov_off_us || (!c->ours && in->temp_c > (double)in->target_c - PHEAT_ON_BELOW)) {
        c->decision = c->gov_off_us ? "hold" : "deadband";
        c->ours = 0;
        c->run_us = 0;
        return PHEAT_ACT_OFF;
    }

    if (!c->ours) {
        c->run_us = in->now_us ? in->now_us : 1ull;
        c->run_start_c = in->temp_c;
    }
    c->decision = "request";
    c->ours = 1;
    c->layer_heated = 1;
    return PHEAT_ACT_ON;
}

/* ---- Warm-Up Plateau Guard (stock HEAT phase, mode == 1) ----
 * Stock chitu runs I7 P35 (35 min) in state 1 waiting to reach SG_MACH_TANK_PRINT (+ I7 X/Y/Z comp).
 * On timeout, UI thread clears tank_heat_switch = 0 in ui_param_ref.bin and halts at wait_reason 18.
 * This guard detects a physical thermal ceiling (5 min without >= 0.3 C rise after 8 min warm-up)
 * or pre-timeout (P35 - 2 min) and briefly spoofs SG_MACH_TANK_PRINT = 0 in RAM only so chitu
 * proceeds cleanly to print start, then restores the real target immediately. */
#ifndef PHEAT_WUP_MIN_MS
#define PHEAT_WUP_MIN_MS      480000ull
#endif
#ifndef PHEAT_WUP_WIN_MS
#define PHEAT_WUP_WIN_MS      300000ull
#endif
#ifndef PHEAT_WUP_RISE_C
#define PHEAT_WUP_RISE_C      0.3
#endif
#ifndef PHEAT_WUP_NOHEAT_C
#define PHEAT_WUP_NOHEAT_C    0.5
#endif
#ifndef PHEAT_WUP_MARGIN_MS
#define PHEAT_WUP_MARGIN_MS   120000ull
#endif
#ifndef PHEAT_WUP_DEF_LIM_MIN
#define PHEAT_WUP_DEF_LIM_MIN 35
#endif
#ifndef PHEAT_WUP_SPOOF_MS
#define PHEAT_WUP_SPOOF_MS    5000ull
#endif

enum wup_act {
    WUP_ACT_NONE    = 0,
    WUP_ACT_RELEASE = 1,
    WUP_ACT_RESTORE = 2
};

enum wup_reason {
    WUP_WHY_NONE    = 0,
    WUP_WHY_PLATEAU = 1,
    WUP_WHY_NOHEAT  = 2,
    WUP_WHY_TIMEOUT = 3
};

struct wup_in {
    uint64_t now_ms;
    int enabled;
    int p_valid;
    int in_warmup;
    int temp_ok;
    double temp_c;
    int target_c;
    int once_lim_min;
};

struct wup_ctl {
    int active;
    int spoofing;
    int released;
    enum wup_reason alert_why;
    double alert_temp_c;
    int alert_target_c;
    uint64_t start_ms;
    uint64_t spoof_ms;
    uint64_t peak_ms;
    double start_c;
    double peak_c;
};

static void wup_reset(struct wup_ctl *w)
{
    memset(w, 0, sizeof *w);
}

static enum wup_act wup_step(struct wup_ctl *w, const struct wup_in *in)
{
    uint64_t el_ms, flat_ms, lim_ms, deadline_ms;
    int lim_min;
    enum wup_reason why = WUP_WHY_NONE;

    if (w->spoofing) {
        if (!in->p_valid || !in->enabled || !in->in_warmup ||
            (in->now_ms > w->spoof_ms && (in->now_ms - w->spoof_ms) >= PHEAT_WUP_SPOOF_MS)) {
            w->spoofing = 0;
            if (!in->in_warmup || !in->p_valid || !in->enabled) {
                w->active = 0;
                w->released = 0;
            }
            return WUP_ACT_RESTORE;
        }
        return WUP_ACT_NONE;
    }

    if (!in->p_valid || !in->enabled || !in->in_warmup) {
        w->active = 0;
        w->released = 0;
        return WUP_ACT_NONE;
    }

    if (!w->active) {
        if (!in->temp_ok)
            return WUP_ACT_NONE;
        w->active = 1;
        w->released = 0;
        w->start_ms = in->now_ms;
        w->peak_ms = in->now_ms;
        w->start_c = in->temp_c;
        w->peak_c = in->temp_c;
        return WUP_ACT_NONE;
    }

    if (w->released || !in->temp_ok)
        return WUP_ACT_NONE;

    if (in->temp_c >= w->peak_c + PHEAT_WUP_RISE_C) {
        w->peak_c = in->temp_c;
        w->peak_ms = in->now_ms;
    }
    el_ms = (in->now_ms > w->start_ms) ? (in->now_ms - w->start_ms) : 0ull;
    flat_ms = (in->now_ms > w->peak_ms) ? (in->now_ms - w->peak_ms) : 0ull;
    lim_min = (in->once_lim_min >= 5 && in->once_lim_min <= 120) ? in->once_lim_min : PHEAT_WUP_DEF_LIM_MIN;
    lim_ms = (uint64_t)lim_min * 60000ull;
    deadline_ms = (lim_ms > PHEAT_WUP_MARGIN_MS + 60000ull) ? (lim_ms - PHEAT_WUP_MARGIN_MS) : (lim_ms / 2ull);

    if (el_ms >= deadline_ms) {
        why = WUP_WHY_TIMEOUT;
    } else if (el_ms >= PHEAT_WUP_MIN_MS && flat_ms >= PHEAT_WUP_WIN_MS) {
        why = ((in->temp_c - w->start_c) < PHEAT_WUP_NOHEAT_C) ? WUP_WHY_NOHEAT : WUP_WHY_PLATEAU;
    }

    if (why != WUP_WHY_NONE) {
        w->spoofing = 1;
        w->released = 1;
        w->spoof_ms = in->now_ms;
        w->alert_why = why;
        w->alert_temp_c = in->temp_c;
        w->alert_target_c = in->target_c;
        return WUP_ACT_RELEASE;
    }
    return WUP_ACT_NONE;
}

/* ---- Viscosity Auto-Heat Boost (opt-in closed-loop thermal trim, 16K) ----
 * Raises effective print heating target in RAM (+2 C steps, max +6 C above user target,
 * hard ceiling 40 C and max_c - 1) when Squish Viscosity Index confirms Viscous/Heavy resin
 * for >= 5 consecutive clean layers. Never lowers target below user setting, never writes flash,
 * and enforces a 10 min + 10 layer thermal settling cooldown between steps. */
#ifndef VBOOST_STEP_C
#define VBOOST_STEP_C          2
#endif
#ifndef VBOOST_MAX_ADD_C
#define VBOOST_MAX_ADD_C       6
#endif
#ifndef VBOOST_HARD_CAP_C
#define VBOOST_HARD_CAP_C      40
#endif
#ifndef VBOOST_MIN_SAMPLES
#define VBOOST_MIN_SAMPLES     4
#endif
#ifndef VBOOST_MIN_RUN
#define VBOOST_MIN_RUN         5
#endif
#ifndef VBOOST_COOLDOWN_MS
#define VBOOST_COOLDOWN_MS     600000ull
#endif
#ifndef VBOOST_COOLDOWN_LAYERS
#define VBOOST_COOLDOWN_LAYERS 10
#endif

struct vboost_in {
    uint64_t now_ms;
    int enabled;       /* user opt-in Viscosity Auto-Heat Boost switch */
    int heat_armed;    /* Auto-heat for prints enabled & past pre-print phases */
    int p_valid;
    int temp_ok;
    double temp_c;
    int base_target_c;
    int max_c;
    int layer;         /* 0-based current print layer */
    int visc_n;        /* total valid viscosity samples */
    int visc_cls;      /* >= 3 means Viscous or Heavy */
    int visc_thick_run;/* consecutive clean Viscous/Heavy layers */
    double visc_idx;
};

struct vboost_ctl {
    int boost_c;       /* current RAM offset added to base_target_c (0..+6 C) */
    int last_base_c;   /* tracks manual target edits -> resets boost */
    int last_layer;    /* layer at last boost step */
    uint64_t last_ms;  /* timestamp of last boost step */
    int stepped;       /* 1 on the tick a new +2 C step occurred (for one-shot alert) */
    int alert_eff_c;
    double alert_visc;
};

static void vboost_reset(struct vboost_ctl *v)
{
    memset(v, 0, sizeof *v);
    v->last_layer = -1;
}

static int vboost_step(struct vboost_ctl *v, const struct vboost_in *in)
{
    int cap, eff, next_boost;

    v->stepped = 0;
    if (!in->enabled || !in->heat_armed || !in->p_valid) {
        vboost_reset(v);
        return 0;
    }
    if (v->last_base_c != 0 && v->last_base_c != in->base_target_c) {
        vboost_reset(v);
        v->last_base_c = in->base_target_c;
        return 0;
    }
    v->last_base_c = in->base_target_c;

    cap = in->base_target_c + VBOOST_MAX_ADD_C;
    if (cap > VBOOST_HARD_CAP_C)
        cap = VBOOST_HARD_CAP_C;
    if (in->max_c > 1 && cap > in->max_c - 1)
        cap = in->max_c - 1;
    if (cap <= in->base_target_c) {
        v->boost_c = 0;
        return 0;
    }
    if (in->base_target_c + v->boost_c > cap)
        v->boost_c = cap - in->base_target_c;

    if (!in->temp_ok || in->visc_n < VBOOST_MIN_SAMPLES ||
        in->visc_cls < 3 || in->visc_thick_run < VBOOST_MIN_RUN)
        return v->boost_c;

    eff = in->base_target_c + v->boost_c;
    if (eff >= cap)
        return v->boost_c;

    /* Enforce cooldown between consecutive +2 C steps so resin has time to warm up */
    if (v->boost_c > 0) {
        if (in->now_ms <= v->last_ms || (in->now_ms - v->last_ms) < VBOOST_COOLDOWN_MS)
            return v->boost_c;
        if (v->last_layer >= 0 && in->layer < v->last_layer + VBOOST_COOLDOWN_LAYERS)
            return v->boost_c;
    }

    next_boost = v->boost_c + VBOOST_STEP_C;
    if (in->base_target_c + next_boost > cap)
        next_boost = cap - in->base_target_c;
    if (next_boost > v->boost_c) {
        v->boost_c = next_boost;
        v->last_ms = in->now_ms;
        v->last_layer = in->layer;
        v->stepped = 1;
        v->alert_eff_c = in->base_target_c + v->boost_c;
        v->alert_visc = in->visc_idx;
    }
    return v->boost_c;
}

#endif /* SGHEAT_CTL_H */
