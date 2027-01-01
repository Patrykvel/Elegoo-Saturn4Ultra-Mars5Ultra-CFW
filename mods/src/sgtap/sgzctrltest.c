/*
 * sgzctrltest.c - Host ASan/UBSan unit tests for sgzctrl.h (Z-Squish + Hybrid Z-Lift + safety guards).
 * Compile & run:
 *   gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgzctrltest mods/src/sgtap/sgzctrltest.c -lm && /tmp/sgzctrltest
 */
#include <stdio.h>
#include <math.h>
#include <assert.h>
#include "sgzctrl.h"

static void base_in(sgzc_in_t *in)
{
    memset(in, 0, sizeof *in);
    in->now_ms = 1000u;
    in->is_40hz = 1;
    in->z_homed = 1;
    in->z_armed = 1;
    in->z_idle = 1;
    in->tilt_is_zero = 1;
    in->z_zero_mm = 5.0;
    in->z_target_mm = 10.0;
    in->z_now_mm = 13.0;
    in->z_max_mm = 220.0;
    in->foreign_cap_g = 2000.0;
    in->gauge_fresh = 1;
    in->gauge_age_ms = 25u;
    in->force_comp_g = 50.0;
    in->df_dt_gs = 5.0;
}

static void test_40hz_squish_pause_resume_and_settle(void)
{
    sgzc_cfg_t cfg;
    sgzc_state_t st;
    sgzc_in_t in;
    sgzc_cmd_t cmd;

    sgzc_cfg_defaults(&cfg);
    cfg.squish_on = 1;
    sgzc_reset(&st);
    base_in(&in);

    /* Fast descent to cushion (10.0 + 0.5 = 10.5 mm) */
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_FAST);
    assert(cmd.do_move == 1 && fabs(cmd.target_mm - 10.5) < 1e-4 && fabs(cmd.speed_mms - 3.0) < 1e-4);

    /* Reach cushion -> enters closed-loop descent */
    in.now_ms = 2000u; in.z_now_mm = 10.5; in.z_idle = 1; in.force_comp_g = 120.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_CLOSED);
    assert(cmd.do_move == 1 && fabs(cmd.target_mm - 10.0) < 1e-4);
    assert(cmd.speed_mms > cfg.v_min_mms && cmd.speed_mms < cfg.v_max_mms);

    /* Compression spikes to f_cap (600 g) -> instant Z stop + HOLD */
    in.now_ms = 2100u; in.z_now_mm = 10.2; in.z_idle = 0; in.force_comp_g = 620.0; in.df_dt_gs = 200.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_HOLD);
    assert(cmd.do_stop == 1 && st.stops_n == 1);

    /* Force still high -> stays in HOLD */
    in.now_ms = 2300u; in.z_idle = 1; in.force_comp_g = 500.0; in.df_dt_gs = -50.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_HOLD);
    assert(cmd.do_move == 0);

    /* Force relaxes <= 70% cap (420 g) & |dF/dt| <= 30 -> resumes at v_min */
    in.now_ms = 2600u; in.force_comp_g = 380.0; in.df_dt_gs = -18.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_CLOSED);
    assert(cmd.do_move == 1 && fabs(cmd.speed_mms - cfg.v_min_mms) < 1e-4);

    /* Arrives at z_target -> SETTLE until |dF/dt| <= 15 g/s */
    in.now_ms = 3000u; in.z_now_mm = 10.001; in.df_dt_gs = -25.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_SETTLE);
    in.now_ms = 3200u; in.df_dt_gs = -10.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_DONE);
    assert(st.layers_squished == 1);
    printf("  [ok] 40 Hz Z-Squish fast -> closed -> force-cap hold -> resume -> settle\n");
}

static void test_5hz_rejected_to_fallback(void)
{
    sgzc_cfg_t cfg;
    sgzc_state_t st;
    sgzc_in_t in;
    sgzc_cmd_t cmd;

    sgzc_cfg_defaults(&cfg);
    cfg.squish_on = 1;
    sgzc_reset(&st);
    base_in(&in);
    in.is_40hz = 0;

    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_FALLBACK);
    assert(cmd.do_move == 0 && st.fallbacks == 1);
    printf("  [ok] 5 Hz gauge cleanly falls back to stock (40 Hz required)\n");
}

static void test_hard_safety_guards(void)
{
    sgzc_cfg_t cfg;
    sgzc_state_t st;
    sgzc_in_t in;
    sgzc_cmd_t cmd;
    sgzc_cfg_defaults(&cfg);
    cfg.squish_on = 1;

    /* 1. Hard force cap (5000 g) -> instant stop + ABORT_FORCE */
    sgzc_reset(&st); base_in(&in);
    in.force_comp_g = 5050.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_ABORT_FORCE);
    assert(cmd.do_stop == 1 && st.aborts == 1);

    /* 2. Tilt not at 0 deg below z_target + 3 mm -> instant stop + FALLBACK */
    sgzc_reset(&st); base_in(&in);
    in.z_now_mm = 12.5; in.tilt_is_zero = 0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_FALLBACK);
    assert(cmd.do_stop == 1 && st.fallbacks == 1);

    /* 3. Stale gauge (> 500 ms at 40 Hz) -> instant stop + FALLBACK */
    sgzc_reset(&st); base_in(&in);
    in.gauge_age_ms = 600u;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_FALLBACK);
    assert(cmd.do_stop == 1);

    /* 4. Not homed / not armed -> FALLBACK without moving */
    sgzc_reset(&st); base_in(&in);
    in.z_homed = 0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_FALLBACK);
    assert(cmd.do_move == 0);

    /* 5. LCD glass clamp: z_target below z_zero is clamped up to z_zero */
    assert(fabs(sgzc_clamp_z(4.5, 5.0, 4.5, 220.0) - 5.0) < 1e-6);
    /* 6. Upper Z clamp on Mars 5 Ultra (165 mm -> 163 mm max) */
    assert(fabs(sgzc_clamp_z(164.8, 5.0, 160.0, 165.0) - 163.0) < 1e-6);
    /* 7. Backlash rule: if already at/below target, never moves upward */
    sgzc_reset(&st); base_in(&in);
    in.z_now_mm = 9.99;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_DONE);
    assert(cmd.do_move == 0);

    printf("  [ok] all 7 hard safety guards (force cap, tilt interlock, stale, homed, LCD/Zmax clamps, backlash)\n");
}

static void test_hybrid_z_lift_policy(void)
{
    sgzc_cfg_t cfg;
    double dst = 0.0;
    sgzc_cfg_defaults(&cfg);
    cfg.hybrid_on = 1;
    cfg.hybrid_lift_mm = 4.0;

    /* Bottom layer never triggers hybrid lift */
    assert(sgzc_plan_hybrid_lift(&cfg, 1, 2, 1, 60.0, 5000.0, 5.1, 5.0, 220.0, &dst) == 0);
    /* Normal clean body layer -> stays pure tilt */
    assert(sgzc_plan_hybrid_lift(&cfg, 0, 0, 0, 10.0, 1200.0, 20.0, 5.0, 220.0, &dst) == 0);
    /* Confirmed suction or persistent cavity -> triggers +4.0 mm */
    assert(sgzc_plan_hybrid_lift(&cfg, 0, 2, 0, 10.0, 1200.0, 20.0, 5.0, 220.0, &dst) == 1);
    assert(fabs(dst - 24.0) < 1e-4);
    assert(sgzc_plan_hybrid_lift(&cfg, 0, 0, 1, 10.0, 1200.0, 20.0, 5.0, 220.0, &dst) == 1);
    /* Prev-layer peel force trigger (>= 3500 g) */
    assert(sgzc_plan_hybrid_lift(&cfg, 0, 0, 0, 10.0, 3600.0, 20.0, 5.0, 220.0, &dst) == 1);
    assert(fabs(dst - 24.0) < 1e-4);
    /* Clamped to M5U Z_max - 2.0 = 163.0 mm near top */
    assert(sgzc_plan_hybrid_lift(&cfg, 0, 2, 0, 10.0, 1200.0, 161.5, 5.0, 165.0, &dst) == 1);
    assert(fabs(dst - 163.0) < 1e-4);
    printf("  [ok] Hybrid Z-Lift policy (bottom skip, clean tilt, suction/cav_persist, M5U Zmax clamp)\n");
}

static void test_adaptive_gate_and_reactive_brake(void)
{
    sgzc_cfg_t cfg;
    sgzc_state_t st;
    sgzc_in_t in;
    sgzc_cmd_t cmd;

    sgzc_cfg_defaults(&cfg);
    cfg.squish_on = 1;

    /* Self-calibrating gate: bottom, prev_wait >= 2000 ms, anti-ping-pong prev_s1_pk >= 50% f_cap, or solid jump */
    assert(sgzc_should_squish(&cfg, 1, 0u, 0.0, 1, 21.4, 0.0) == 1);          /* bottom layer */
    assert(sgzc_should_squish(&cfg, 0, 11800u, 100.0, 1, 9.1, 9.1) == 1);    /* wait >= 2s */
    assert(sgzc_should_squish(&cfg, 0, 800u, 320.0, 1, 9.1, 9.1) == 1);      /* anti-ping-pong: force >= 300g */
    assert(sgzc_should_squish(&cfg, 0, 600u, 120.0, 1, 10.0, 10.0) == 0);    /* thin warm resin: wait < 2s & low force -> 0.0s skip! */
    assert(sgzc_should_squish(&cfg, 0, 420u, 3.0, 1, 0.5, 0.5) == 0);        /* light body layer -> 0.0s skip */
    assert(sgzc_should_squish(&cfg, 0, 4500u, 100.0, 1, 3.0, 3.0) == 1);     /* cold thick resin on small 3 cm^2 -> wait >= 2s engages */
    assert(sgzc_should_squish(&cfg, 0, 420u, 3.0, 1, 15.0, 0.5) == 1);       /* sudden support->solid jump (>=8 cm^2 & >=2x prev) */
    assert(sgzc_should_squish(&cfg, 0, 420u, 100.0, 0, 0.0, 0.0) == 0);      /* unknown geom, low wait & low force -> skip */

    /* max_settle_ms == 0 finishes immediately on arrival (hands settling to CPL Dynamic Wait 40 Hz) */
    {
        sgzc_cfg_t c0 = cfg;
        c0.max_settle_ms = 0u;
        sgzc_reset(&st); base_in(&in);
        in.z_now_mm = 10.2; in.force_comp_g = 100.0;
        assert(sgzc_squish_step(&st, &c0, &in, &cmd) == SGZC_CLOSED);
        in.now_ms = 1500u; in.z_now_mm = 10.001; in.df_dt_gs = -80.0;
        assert(sgzc_squish_step(&st, &c0, &in, &cmd) == SGZC_DONE);
        assert(st.layers_squished == 1);
    }

    /* Reactive brake: benign force -> SGZC_IDLE (stock runs full speed) */
    sgzc_reset(&st); base_in(&in);
    in.z_now_mm = 10.3; in.force_comp_g = 220.0;
    assert(sgzc_reactive_brake(&st, &cfg, &in, &cmd) == SGZC_IDLE);
    assert(cmd.do_stop == 0 && st.reactive_brakes == 0);

    /* Unexpected compression spike >= f_cap -> SGZC_HOLD, then seamlessly finishes via sgzc_squish_step */
    in.now_ms = 2000u; in.force_comp_g = 630.0;
    assert(sgzc_reactive_brake(&st, &cfg, &in, &cmd) == SGZC_HOLD);
    assert(cmd.do_stop == 1 && st.reactive_brakes == 1 && st.stops_n == 1);
    in.now_ms = 2500u; in.force_comp_g = 350.0; in.df_dt_gs = -15.0; in.z_idle = 1;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_CLOSED);
    assert(cmd.do_move == 1 && fabs(cmd.speed_mms - cfg.v_min_mms) < 1e-4);
    in.now_ms = 3000u; in.z_now_mm = 10.001; in.df_dt_gs = -8.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_SETTLE);
    in.now_ms = 3100u; in.df_dt_gs = -5.0;
    assert(sgzc_squish_step(&st, &cfg, &in, &cmd) == SGZC_DONE);
    assert(st.layers_squished == 1);

    /* Reactive brake hard cap (5000 g) -> ABORT_FORCE */
    sgzc_reset(&st); base_in(&in);
    in.force_comp_g = 5100.0;
    assert(sgzc_reactive_brake(&st, &cfg, &in, &cmd) == SGZC_ABORT_FORCE);
    assert(cmd.do_stop == 1 && st.aborts == 1);

    printf("  [ok] Adaptive Z-Squish gate (0.0 s light skip) + 40 Hz reactive brake & handoff\n");
}

int main(void)
{
    printf("sgzctrltest:\n");
    test_40hz_squish_pause_resume_and_settle();
    test_5hz_rejected_to_fallback();
    test_hard_safety_guards();
    test_hybrid_z_lift_policy();
    test_adaptive_gate_and_reactive_brake();
    printf("ALL OK\n");
    return 0;
}
