/*
 * sgcpl_fsm.h - Pure C Custom Print Loop state machine (STAGE2 Wait + 1/N-pass LCD+UV,
 * plus STAGE3 scaffold) for libsgtap.so, host-testable via sgcpltest.c.
 *
 * Design invariants:
 *   - Non-blocking per-tick FSM matching chitu's (fsm, msg) event ABI:
 *       2 = ENTER, 3 = TICK, 4 = EXIT, 5 = PAUSE, 6 = STOP.
 *   - Single guaranteed UV-off cleanup path (sgcpl_safe_uv_off) on every STOP, EXIT,
 *     overheat (>= 65 C), or SPI stream failure.
 *   - Zero-risk fallback (CPL_ACT_DELEGATE) for stock calibration (emode != -1),
 *     ENTER/PAUSE/STOP, or unhandled states.
 *   - Clean end-of-exposure handoff (CPL_ACT_HANDOFF_STOCK_END) so stock chitu runs
 *     its exact elapsed-time, history, CS1237 recorder stop, Power-Loss checkpoint,
 *     and STAGE3 transition.
 */
#ifndef SGCPL_FSM_H
#define SGCPL_FSM_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define CPL_EV_ENTER         2
#define CPL_EV_TICK          3
#define CPL_EV_EXIT          4
#define CPL_EV_PAUSE         5
#define CPL_EV_STOP          6

#define CPL_MAX_PASS         8
#define CPL_UV_OVERHEAT_C    65.0
#define CPL_S3_MOVE_TIMEOUT_MS 30000u
#define CPL_S3_START_GRACE_MS  60u

typedef enum {
    CPL_ACT_HANDLED = 0,
    CPL_ACT_DELEGATE = 1,
    CPL_ACT_HANDOFF_STOCK_END = 2
} sgcpl_act_t;

typedef enum {
    CPL_S2_IDLE = 0,
    CPL_S2_WAIT = 1,
    CPL_S2_EXPO = 2,
    CPL_S2_DWELL = 3,
    CPL_S2_DONE = 4
} sgcpl_s2_phase_t;

typedef enum {
    CPL_S3_IDLE = 0,
    CPL_S3_WAIT_CURE = 1,
    CPL_S3_PEEL = 2,
    CPL_S3_LIFT = 3,
    CPL_S3_RETURN = 4,
    CPL_S3_WAIT_LIFT = 5,
    CPL_S3_DONE = 6
} sgcpl_s3_phase_t;

typedef struct {
    int      valid;
    uint32_t wait_after_cure_ms;
    uint32_t wait_after_lift_ms;
    double   tilt_deg;       /* target tilt release angle (deg) */
    double   tilt_spd_ds;    /* tilt release speed (deg/s) */
    double   ret_spd_ds;     /* tilt return speed (deg/s) for Normal mode (tmode=1) */
    double   z_dst_mm;       /* target Z lift height (mm) */
    double   z_spd_mms;      /* Z lift speed (mm/s, <= 0 = skip Z move) */
    int      z_after_tilt;   /* 0 = parallel (mode 0), 1 = sequential Tilt then Z (Hybrid Z-Lift / mode 1) */
    int      tilt_return_in_s3; /* 1 = Normal mode (tmode=1): STAGE3 returns tilt to 0 deg before STAGE1 */
    int      is_hybrid;      /* 1 = Hybrid Z-Lift triggered */
} sgcpl_s3_plan_t;

typedef struct {
    uint32_t dur_ms;         /* exposure duration of this pass (ms) */
    uint32_t dwell_ms;       /* dark dwell after this pass before next pass (ms, 0 = none) */
    uint8_t  pwm;            /* UV PWM 0..255 */
    uint8_t  need_stream;    /* 1 = call hal->stream_pass before lcd_commit */
} sgcpl_pass_t;

typedef struct {
    int          valid;
    int          n_pass;     /* 1..CPL_MAX_PASS */
    uint32_t     min_wait_ms;
    uint32_t     max_wait_ms;
    sgcpl_pass_t pass[CPL_MAX_PASS];
} sgcpl_plan_t;

typedef struct {
    uint64_t (*now_ms)(void *ctx);
    int      (*wait_ready)(void *ctx, uint64_t wait_el_ms, uint32_t min_ms, uint32_t max_ms);
    int      (*heater_ready)(void *ctx);
    int      (*plan_layer)(void *ctx, int layer0, sgcpl_plan_t *out);
    int      (*stream_pass)(void *ctx, int layer0, int pass_idx);
    void     (*lcd_commit)(void *ctx);
    void     (*fan_set)(void *ctx, int mode);
    void     (*uv_on)(void *ctx, uint8_t pwm);
    void     (*uv_off)(void *ctx);
    void     (*set_flags)(void *ctx, int wait_st, int expo_flag, uint64_t xstart_ms);
    double   (*uv_temp_c)(void *ctx);
    void     (*on_pass_done)(void *ctx, int layer0, int pass_idx, uint32_t actual_ms);
    void     (*on_layer_done)(void *ctx, int layer0, int ok);
    /* STAGE3 direct Tilt Peel + Hybrid Z-Lift HAL */
    int      (*plan_stage3)(void *ctx, int layer0, sgcpl_s3_plan_t *out);
    void     (*tilt_move)(void *ctx, double deg, double spd_ds);
    void     (*tilt_return)(void *ctx, double deg, double spd_ds);
    int      (*tilt_idle)(void *ctx);
    void     (*z_move)(void *ctx, double dst_mm, double spd_mms);
    int      (*z_idle)(void *ctx);
} sgcpl_hal_t;

typedef struct {
    sgcpl_s2_phase_t s2_phase;
    sgcpl_s3_phase_t s3_phase;
    int              layer0;
    int              s3_layer0;
    int              pass_idx;
    int              uv_is_on;
    int              pause_req;
    uint64_t         wait_t0_ms;
    uint64_t         pass_t0_ms;
    uint64_t         dwell_t0_ms;
    uint64_t         s3_t0_ms;
    uint64_t         s3_move_t0_ms;
    uint32_t         last_wait_ms;
    sgcpl_plan_t     plan;
    sgcpl_s3_plan_t  s3_plan;
    /* Telemetry counters */
    uint32_t         layers_done;
    uint32_t         passes_done;
    uint32_t         s3_peels_done;
    uint32_t         fallbacks;
    uint32_t         aborts;
    int              last_err; /* 0=ok, 1=plan, 2=stream, 3=overheat, 4=stop, 5=s3_timeout */
} sgcpl_state_t;

static inline void sgcpl_reset(sgcpl_state_t *st)
{
    memset(st, 0, sizeof *st);
    st->layer0 = -1;
    st->s3_layer0 = -1;
}

static inline void sgcpl_uv_dark(sgcpl_state_t *st, const sgcpl_hal_t *hal, void *ctx)
{
    if (st->uv_is_on) {
        if (hal && hal->uv_off)
            hal->uv_off(ctx);
        if (hal && hal->fan_set)
            hal->fan_set(ctx, 1);
        st->uv_is_on = 0;
    }
}

static inline void sgcpl_safe_uv_off(sgcpl_state_t *st, const sgcpl_hal_t *hal, void *ctx)
{
    if (st->uv_is_on) {
        sgcpl_uv_dark(st, hal, ctx);
        if (hal && hal->set_flags)
            hal->set_flags(ctx, 0, 0, 0u);
    }
}

static inline void sgcpl_finish_layer_abort(sgcpl_state_t *st, const sgcpl_hal_t *hal, void *ctx)
{
    int was_active = (st->s2_phase == CPL_S2_WAIT || st->s2_phase == CPL_S2_EXPO || st->s2_phase == CPL_S2_DWELL);
    int was_uv = st->uv_is_on;
    sgcpl_safe_uv_off(st, hal, ctx);
    if (was_active) {
        if (!was_uv && hal && hal->set_flags)
            hal->set_flags(ctx, 0, 0, 0u);
        if (hal && hal->on_layer_done)
            hal->on_layer_done(ctx, st->layer0, 0);
    }
}

static int sgcpl_begin_pass(sgcpl_state_t *st, const sgcpl_hal_t *hal, void *ctx,
                            int pass_idx, uint64_t now)
{
    const sgcpl_pass_t *p = &st->plan.pass[pass_idx];
    uint64_t t_on;
    if (p->need_stream && hal->stream_pass) {
        if (hal->stream_pass(ctx, st->layer0, pass_idx) != 0) {
            st->last_err = 2;
            st->aborts++;
            return -1;
        }
    }
    if (hal->lcd_commit && !p->need_stream)
        hal->lcd_commit(ctx);
    st->pass_idx = pass_idx;
    if (p->dur_ms > 0u && p->pwm > 0u) {
        if (hal->fan_set)
            hal->fan_set(ctx, 2);
        if (hal->uv_on)
            hal->uv_on(ctx, p->pwm);
        st->uv_is_on = 1;
    }
    t_on = hal->now_ms ? hal->now_ms(ctx) : now;
    st->pass_t0_ms = t_on;
    if (hal->set_flags)
        hal->set_flags(ctx, 0, 1, pass_idx == 0 ? t_on : 0u);
    return 0;
}

/* Process one STAGE2 FSM event.
 * emode: *(int *)(SG_UI + SG_UI_EMODE); stock normal print is -1.
 * stock_wait_t0_ms: P + SG_PO_START (ms) set by STAGE1 when entering wait-after-retract. */
static sgcpl_act_t sgcpl_on_stage2(sgcpl_state_t *st, const sgcpl_hal_t *hal, void *ctx,
                                   int ev, int layer0, int emode, uint64_t stock_wait_t0_ms)
{
    uint64_t now;
    if (!st || !hal || !hal->now_ms)
        return CPL_ACT_DELEGATE;

    /* Stock calibration mode: always delegate completely to stock chitu */
    if (emode != -1) {
        sgcpl_finish_layer_abort(st, hal, ctx);
        st->s2_phase = CPL_S2_IDLE;
        st->fallbacks++;
        return CPL_ACT_DELEGATE;
    }

    if (ev == CPL_EV_ENTER) {
        sgcpl_finish_layer_abort(st, hal, ctx);
        st->s2_phase = CPL_S2_IDLE;
        st->layer0 = layer0;
        st->pass_idx = 0;
        st->pause_req = 0;
        st->last_err = 0;
        st->wait_t0_ms = stock_wait_t0_ms;
        st->dwell_t0_ms = 0u;
        memset(&st->plan, 0, sizeof st->plan);
        /* Let stock STAGE2 ENTER wait on P+0xf0 image queue & emit UI status 10 */
        return CPL_ACT_DELEGATE;
    }

    if (ev == CPL_EV_PAUSE) {
        st->pause_req = 1;
        /* Stock sets P+0x2fc = 1 so STAGE3 pauses cleanly after peel */
        return CPL_ACT_DELEGATE;
    }

    if (ev == CPL_EV_STOP) {
        sgcpl_finish_layer_abort(st, hal, ctx);
        st->s2_phase = CPL_S2_IDLE;
        st->last_err = 4;
        return CPL_ACT_DELEGATE;
    }

    if (ev == CPL_EV_EXIT) {
        sgcpl_finish_layer_abort(st, hal, ctx);
        st->s2_phase = CPL_S2_IDLE;
        return CPL_ACT_DELEGATE;
    }

    if (ev != CPL_EV_TICK)
        return CPL_ACT_DELEGATE;

    now = hal->now_ms(ctx);

    if (st->s2_phase == CPL_S2_IDLE) {
        st->layer0 = layer0;
        st->wait_t0_ms = stock_wait_t0_ms ? stock_wait_t0_ms : now;
        memset(&st->plan, 0, sizeof st->plan);
        if (!hal->plan_layer || hal->plan_layer(ctx, layer0, &st->plan) != 0 ||
            !st->plan.valid || st->plan.n_pass < 1 || st->plan.n_pass > CPL_MAX_PASS) {
            st->last_err = 1;
            st->fallbacks++;
            return CPL_ACT_DELEGATE;
        }
        st->s2_phase = CPL_S2_WAIT;
    }

    if (st->s2_phase == CPL_S2_WAIT) {
        uint64_t el = now >= st->wait_t0_ms ? (now - st->wait_t0_ms) : 0u;
        int w_ok = hal->wait_ready ? hal->wait_ready(ctx, el, st->plan.min_wait_ms, st->plan.max_wait_ms)
                                   : (el >= st->plan.max_wait_ms);
        if (!w_ok)
            return CPL_ACT_HANDLED;
        if (hal->heater_ready && !hal->heater_ready(ctx))
            return CPL_ACT_HANDLED;
        st->last_wait_ms = (uint32_t)(el > 0xFFFFFFFFu ? 0xFFFFFFFFu : el);
        /* Refresh plan after Wait/pre-swap completes (picks up EFC/AW/MX pre-swapped during Wait) */
        if (hal->plan_layer) {
            sgcpl_plan_t fresh;
            memset(&fresh, 0, sizeof fresh);
            if (hal->plan_layer(ctx, st->layer0, &fresh) == 0 &&
                fresh.valid && fresh.n_pass >= 1 && fresh.n_pass <= CPL_MAX_PASS) {
                st->plan = fresh;
            }
        }
        /* Wait & heater gate cleared -> start pass 0 */
        if (sgcpl_begin_pass(st, hal, ctx, 0, now) != 0) {
            sgcpl_finish_layer_abort(st, hal, ctx);
            st->s2_phase = CPL_S2_DONE;
            return CPL_ACT_HANDOFF_STOCK_END;
        }
        st->s2_phase = CPL_S2_EXPO;
        return CPL_ACT_HANDLED;
    }

    if (st->s2_phase == CPL_S2_DWELL) {
        const sgcpl_pass_t *prev_p = &st->plan.pass[st->pass_idx];
        uint64_t el = now >= st->dwell_t0_ms ? (now - st->dwell_t0_ms) : 0u;
        if (el < (uint64_t)prev_p->dwell_ms)
            return CPL_ACT_HANDLED;
        if (sgcpl_begin_pass(st, hal, ctx, st->pass_idx + 1, now) != 0) {
            sgcpl_finish_layer_abort(st, hal, ctx);
            st->s2_phase = CPL_S2_DONE;
            return CPL_ACT_HANDOFF_STOCK_END;
        }
        st->s2_phase = CPL_S2_EXPO;
        return CPL_ACT_HANDLED;
    }

    if (st->s2_phase == CPL_S2_EXPO) {
        uint64_t el;
        /* UV LED overheat safety guard */
        if (hal->uv_temp_c) {
            double tc = hal->uv_temp_c(ctx);
            if (tc >= CPL_UV_OVERHEAT_C) {
                sgcpl_finish_layer_abort(st, hal, ctx);
                st->last_err = 3;
                st->aborts++;
                st->s2_phase = CPL_S2_DONE;
                return CPL_ACT_HANDOFF_STOCK_END;
            }
        }
        {
            const sgcpl_pass_t *p = &st->plan.pass[st->pass_idx];
            el = now >= st->pass_t0_ms ? (now - st->pass_t0_ms) : 0u;
            if (el < (uint64_t)p->dur_ms)
                return CPL_ACT_HANDLED;
        }
        /* Current pass finished -> UV off immediately (keep SG_PO_FLAG=1 across intermediate passes) */
        sgcpl_uv_dark(st, hal, ctx);
        st->passes_done++;
        if (hal->on_pass_done)
            hal->on_pass_done(ctx, st->layer0, st->pass_idx, (uint32_t)el);

        if (st->pass_idx + 1 < st->plan.n_pass) {
            if (st->plan.pass[st->pass_idx].dwell_ms > 0u) {
                st->dwell_t0_ms = now;
                st->s2_phase = CPL_S2_DWELL;
                return CPL_ACT_HANDLED;
            }
            if (sgcpl_begin_pass(st, hal, ctx, st->pass_idx + 1, now) != 0) {
                sgcpl_finish_layer_abort(st, hal, ctx);
                st->s2_phase = CPL_S2_DONE;
                return CPL_ACT_HANDOFF_STOCK_END;
            }
            return CPL_ACT_HANDLED;
        }

        /* All passes complete -> hand off to stock end-of-exposure accounting & STAGE3 */
        if (hal->on_layer_done)
            hal->on_layer_done(ctx, st->layer0, 1);
        st->layers_done++;
        st->s2_phase = CPL_S2_DONE;
        return CPL_ACT_HANDOFF_STOCK_END;
    }

    /* CPL_S2_DONE: let stock finish transition */
    return CPL_ACT_DELEGATE;
}

/* Process one STAGE3 FSM event (Wait After Cure -> Direct Tilt Peel + Parallel/Sequential Hybrid Z-Lift -> Wait After Lift -> stock handoff). */
static inline sgcpl_act_t sgcpl_on_stage3(sgcpl_state_t *st, const sgcpl_hal_t *hal, void *ctx,
                                   int ev, int layer0, int emode, uint64_t stock_t0_ms)
{
    uint64_t now;
    if (!st || !hal || !hal->now_ms)
        return CPL_ACT_DELEGATE;

    if (ev == CPL_EV_ENTER || ev == CPL_EV_STOP)
        sgcpl_safe_uv_off(st, hal, ctx);

    /* Stock calibration mode: delegate completely */
    if (emode != -1) {
        st->s3_phase = CPL_S3_IDLE;
        return CPL_ACT_DELEGATE;
    }

    if (ev == CPL_EV_ENTER) {
        st->s3_phase = CPL_S3_IDLE;
        st->s3_layer0 = layer0;
        st->s3_t0_ms = stock_t0_ms;
        memset(&st->s3_plan, 0, sizeof st->s3_plan);
        /* Let stock STAGE3 ENTER do UV/fan off, queue next layer decode, UI status 11 */
        return CPL_ACT_DELEGATE;
    }

    if (ev == CPL_EV_PAUSE) {
        st->pause_req = 1;
        return CPL_ACT_DELEGATE;
    }

    if (ev == CPL_EV_STOP || ev == CPL_EV_EXIT) {
        st->s3_phase = CPL_S3_IDLE;
        return CPL_ACT_DELEGATE;
    }

    if (ev != CPL_EV_TICK)
        return CPL_ACT_DELEGATE;

    now = hal->now_ms(ctx);

    if (st->s3_phase == CPL_S3_IDLE) {
        int pr;
        st->s3_layer0 = layer0;
        st->s3_t0_ms = stock_t0_ms ? stock_t0_ms : now;
        memset(&st->s3_plan, 0, sizeof st->s3_plan);
        pr = hal->plan_stage3 ? hal->plan_stage3(ctx, layer0, &st->s3_plan) : -1;
        if (pr > 0) {
            /* Clean delegation to stock STAGE3 (e.g. Normal mode where Tilt Return lives in STAGE3) */
            st->s3_phase = CPL_S3_DONE;
            return CPL_ACT_DELEGATE;
        }
        if (pr != 0 || !st->s3_plan.valid ||
            !(st->s3_plan.tilt_deg > 0.0 && st->s3_plan.tilt_spd_ds > 0.0)) {
            st->s3_phase = CPL_S3_DONE;
            st->fallbacks++;
            return CPL_ACT_DELEGATE;
        }
        st->s3_phase = CPL_S3_WAIT_CURE;
    }

    if (st->s3_phase == CPL_S3_WAIT_CURE) {
        uint64_t el = now >= st->s3_t0_ms ? (now - st->s3_t0_ms) : 0u;
        if (el < (uint64_t)st->s3_plan.wait_after_cure_ms)
            return CPL_ACT_HANDLED;
        /* Launch direct Tilt Release (and parallel Z-Lift if not sequential Hybrid Z-Lift) */
        if (hal->tilt_move)
            hal->tilt_move(ctx, st->s3_plan.tilt_deg, st->s3_plan.tilt_spd_ds);
        if (!st->s3_plan.z_after_tilt && st->s3_plan.z_spd_mms > 0.0 && hal->z_move)
            hal->z_move(ctx, st->s3_plan.z_dst_mm, st->s3_plan.z_spd_mms);
        st->s3_move_t0_ms = now;
        st->s3_phase = CPL_S3_PEEL;
        return CPL_ACT_HANDLED;
    }

    if (st->s3_phase == CPL_S3_PEEL) {
        if (now >= st->s3_move_t0_ms && (now - st->s3_move_t0_ms) < CPL_S3_START_GRACE_MS)
            return CPL_ACT_HANDLED;
        if (hal->tilt_idle && !hal->tilt_idle(ctx)) {
            if (now >= st->s3_move_t0_ms && (now - st->s3_move_t0_ms) >= CPL_S3_MOVE_TIMEOUT_MS) {
                st->last_err = 5;
                st->aborts++;
                st->s3_phase = CPL_S3_DONE;
                return CPL_ACT_DELEGATE;
            }
            return CPL_ACT_HANDLED;
        }
        /* Tilt peel finished -> launch sequential Hybrid Z-Lift if planned */
        if (st->s3_plan.z_after_tilt && st->s3_plan.z_spd_mms > 0.0 && hal->z_move)
            hal->z_move(ctx, st->s3_plan.z_dst_mm, st->s3_plan.z_spd_mms);
        st->s3_move_t0_ms = now;
        st->s3_phase = CPL_S3_LIFT;
        return CPL_ACT_HANDLED;
    }

    if (st->s3_phase == CPL_S3_LIFT) {
        if (now >= st->s3_move_t0_ms && (now - st->s3_move_t0_ms) < CPL_S3_START_GRACE_MS)
            return CPL_ACT_HANDLED;
        if (hal->z_idle && !hal->z_idle(ctx)) {
            if (now >= st->s3_move_t0_ms && (now - st->s3_move_t0_ms) >= CPL_S3_MOVE_TIMEOUT_MS) {
                st->last_err = 5;
                st->aborts++;
                st->s3_phase = CPL_S3_DONE;
                return CPL_ACT_DELEGATE;
            }
            return CPL_ACT_HANDLED;
        }
        /* Normal mode (tmode=1): stock STAGE1 skips Tilt Return, so STAGE3 returns tilt to 0 deg */
        if (st->s3_plan.tilt_return_in_s3 && hal->tilt_return) {
            hal->tilt_return(ctx, st->s3_plan.tilt_deg, st->s3_plan.ret_spd_ds);
            st->s3_move_t0_ms = now;
            st->s3_phase = CPL_S3_RETURN;
            return CPL_ACT_HANDLED;
        }
        st->s3_t0_ms = now;
        st->s3_phase = CPL_S3_WAIT_LIFT;
        return CPL_ACT_HANDLED;
    }

    if (st->s3_phase == CPL_S3_RETURN) {
        if (now >= st->s3_move_t0_ms && (now - st->s3_move_t0_ms) < CPL_S3_START_GRACE_MS)
            return CPL_ACT_HANDLED;
        if (hal->tilt_idle && !hal->tilt_idle(ctx)) {
            if (now >= st->s3_move_t0_ms && (now - st->s3_move_t0_ms) >= CPL_S3_MOVE_TIMEOUT_MS) {
                st->last_err = 5;
                st->aborts++;
                st->s3_phase = CPL_S3_DONE;
                return CPL_ACT_DELEGATE;
            }
            return CPL_ACT_HANDLED;
        }
        st->s3_t0_ms = now;
        st->s3_phase = CPL_S3_WAIT_LIFT;
        return CPL_ACT_HANDLED;
    }

    if (st->s3_phase == CPL_S3_WAIT_LIFT) {
        uint64_t el = now >= st->s3_t0_ms ? (now - st->s3_t0_ms) : 0u;
        if (el < (uint64_t)st->s3_plan.wait_after_lift_ms)
            return CPL_ACT_HANDLED;
        st->s3_peels_done++;
        st->s3_phase = CPL_S3_DONE;
        return CPL_ACT_HANDOFF_STOCK_END;
    }

    /* CPL_S3_DONE: let stock finish layer++ / pause / stopping / STAGE1 transition */
    return CPL_ACT_DELEGATE;
}

#endif /* SGCPL_FSM_H */
