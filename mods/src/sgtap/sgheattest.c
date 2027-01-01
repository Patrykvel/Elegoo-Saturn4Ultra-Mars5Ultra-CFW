/*
 * sgheattest.c - host unit tests for sgheat_ctl.h (Continuous Print Heating controller).
 * Build & run:
 *   gcc -O2 -Wall -Wextra -Werror -o /tmp/sgheattest mods/src/sgtap/sgheattest.c -lm && /tmp/sgheattest
 */
#include <assert.h>
#include <stdio.h>
#include "sgheat_ctl.h"

static struct pheat_in base_in(uint64_t ms)
{
    struct pheat_in in;
    memset(&in, 0, sizeof in);
    in.now_ms = ms;
    in.now_us = ms * 1000ull;
    in.enabled = 1;
    in.p_valid = 1;
    in.layer = 0;
    in.temp_ok = 1;
    in.temp_c = 25.0;
    in.target_c = 35;
    in.max_c = 60;
    return in;
}

static void test_pre_print_and_stock_modes(void)
{
    struct pheat_ctl c;
    struct pheat_in in;
    pheat_reset(&c);

    in = base_in(1000);
    in.pre_print_phase = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);
    assert(!c.armed && !c.ours);

    /* Even if wait_active somehow appeared during calibrate/probe/level, pre_print_phase blocks heating */
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);
    assert(!c.armed && !c.ours);

    /* Stock warm-up (mode 1) and pre-heat (mode 3) are untouched */
    in = base_in(2000);
    in.hw_mode = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);
    in.hw_mode = 3;
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);

    /* Before first layer wait/UV/increment, controller stays unarmed */
    in = base_in(3000);
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);
    assert(!c.armed);
}

static void test_arm_and_continuous_cycle(void)
{
    struct pheat_ctl c;
    struct pheat_in in;
    pheat_reset(&c);

    /* Arm via layer 0 wait */
    in = base_in(1000);
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    in.wait_el_ms = 100.0;
    in.wait_t0 = 900;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    assert(c.armed && c.ours && c.layer_heated);

    /* Continuous heating through peel / tilt / Z lift / retract (wait_active=0, exposing=0) */
    in.now_ms = 6000;
    in.now_us = 6000000ull;
    in.wait_active = 0;
    in.layer = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    assert(c.ours);

    /* Arming via layer increment from seen_layer */
    pheat_reset(&c);
    in = base_in(1000);
    in.layer = 0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);
    in.now_ms = 2000;
    in.now_us = 2000000ull;
    in.layer = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    assert(c.armed && c.ours);
}

static void test_uv_guard_and_preuv_latch(void)
{
    struct pheat_ctl c;
    struct pheat_in in;
    pheat_reset(&c);

    /* Arm & heat in wait */
    in = base_in(1000);
    in.wait_active = 1;
    in.wait_max_ms = 4000.0;
    in.wait_el_ms = 100.0;
    in.wait_t0 = 900;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Approaching wait end (max - (GAP + POLL) = 4000 - 450 = 3550 ms) latches pre_uv OFF */
    in.now_ms = 4500;
    in.now_us = 4500000ull;
    in.wait_el_ms = 3600.0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    assert(c.pre_uv && !c.ours);

    /* Gap between wait end and UV start stays OFF */
    in.now_ms = 4900;
    in.now_us = 4900000ull;
    in.wait_active = 0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);

    /* UV exposure via exposing flag stays OFF */
    in.now_ms = 5100;
    in.now_us = 5100000ull;
    in.exposing = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);

    /* UV ends (1 -> 0): resumes immediately */
    in.now_ms = 7500;
    in.now_us = 7500000ull;
    in.exposing = 0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    assert(!c.pre_uv && c.ours);

    /* Real UV PWM readback alone also forces OFF */
    in.now_ms = 8000;
    in.now_us = 8000000ull;
    in.uv_pwm_on = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    in.now_ms = 8200;
    in.now_us = 8200000ull;
    in.uv_pwm_on = 0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Manual pheat_block_uv holds OFF and clears via 15 s fallback if UV never starts */
    assert(pheat_block_uv(&c, 10000) == 1);
    in.now_ms = 24000;
    in.now_us = 24000000ull;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    in.now_ms = 25050;
    in.now_us = 25050000ull;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
}

static void test_finish_pause_and_watchdog(void)
{
    struct pheat_ctl c;
    struct pheat_in in;
    pheat_reset(&c);

    in = base_in(1000);
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    in.wait_t0 = 900;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Print Finished screen: p_valid still 1, last_or_done=1 -> OFF & full reset */
    in.wait_active = 0;
    in.last_or_done = 1;
    in.now_ms = 2000;
    in.now_us = 2000000ull;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    assert(!c.armed && !c.ours && c.gov_off_us == 0 && c.last_tgt == 0);

    /* Pause/idle shuts OFF and cleanly re-arms on next layer */
    in = base_in(10000);
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    in.wait_t0 = 9900;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    in.log_paused_or_idle = 1;
    in.now_ms = 11000;
    in.now_us = 11000000ull;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    assert(!c.armed && !c.ours);
    in.log_paused_or_idle = 0;
    in.layer = 1;
    in.wait_t0 = 12000;
    in.now_ms = 12100;
    in.now_us = 12100000ull;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Activity watchdog: > 120 s with no layer/wait/UV change shuts OFF */
    in.wait_active = 0;
    in.now_ms = 12100 + PHEAT_STALL_MS - 1000;
    in.now_us = in.now_ms * 1000ull;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    in.now_ms = 12100 + PHEAT_STALL_MS;
    in.now_us = in.now_ms * 1000ull;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    assert(!c.armed && !c.ours);
}

static void test_thermostat_and_limits(void)
{
    struct pheat_ctl c;
    struct pheat_in in;
    pheat_reset(&c);

    in = base_in(1000);
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    in.wait_t0 = 900;
    in.target_c = 35;
    in.temp_c = 34.7;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Inside deadband (35.2 C) while already ON -> stays ON */
    in.now_ms = 1500;
    in.now_us = 1500000ull;
    in.temp_c = 35.2;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Hits target + 0.3 (35.3 C) -> OFF + 30 s hold */
    in.now_ms = 2000;
    in.now_us = 2000000ull;
    in.temp_c = 35.3;
    in.hw_mode = 2;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    assert(c.gov_off_us != 0 && !c.ours);

    /* Drops below target - 0.2 (34.8 C) during hold -> still OFF */
    in.now_ms = 20000;
    in.now_us = 20000000ull;
    in.temp_c = 34.6;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);

    /* After 30 s hold expires -> back ON */
    in.now_ms = 32000;
    in.now_us = 32000000ull;
    in.temp_c = 34.8;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Raising target clears hold immediately */
    in.now_ms = 33000;
    in.now_us = 33000000ull;
    in.temp_c = 35.4;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    in.now_ms = 34000;
    in.now_us = 34000000ull;
    in.target_c = 40;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Target above 45 C rejected -> OFF */
    in.now_ms = 35000;
    in.now_us = 35000000ull;
    in.target_c = 46;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);

    /* Temp >= hard ceiling (50 C or max_c - 1) -> OFF */
    in.target_c = 45;
    in.max_c = 48;
    in.temp_c = 47.0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    in.max_c = 60;
    in.temp_c = 50.0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);

    /* Starting already warm (> target - 0.2) stays OFF until <= target - 0.2 */
    pheat_reset(&c);
    in = base_in(1000);
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    in.target_c = 35;
    in.temp_c = 35.0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    in.now_ms = 2000;
    in.now_us = 2000000ull;
    in.temp_c = 34.8;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
}

static void test_runaway_and_disable_reset(void)
{
    struct pheat_ctl c;
    struct pheat_in in;
    pheat_reset(&c);

    in = base_in(1000);
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    in.target_c = 40;
    in.temp_c = 25.0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    /* Rise by >= 0.4 C within 12 min resets runaway timer */
    in.now_ms = 600000;
    in.now_us = 600000000ull;
    in.wait_t0 = in.now_ms;
    in.temp_c = 25.4;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    assert(!c.runaway && !c.runaway_alert);

    /* Keep updating wait_t0 so activity watchdog does not fire; stay flat for 12 min */
    in.now_ms = 600000 + 400000;
    in.now_us = in.now_ms * 1000ull;
    in.wait_t0 = in.now_ms;
    in.temp_c = 25.7; /* only +0.3 C */
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);

    in.now_ms = 600000 + 720000;
    in.now_us = in.now_ms * 1000ull;
    in.wait_t0 = in.now_ms;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    assert(c.runaway && c.runaway_alert && !c.ours);

    /* Stays latched OFF even if temperature stays low */
    in.now_ms += 1000;
    in.now_us = in.now_ms * 1000ull;
    in.wait_t0 = in.now_ms;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);

    /* Disabling resets everything (including runaway) cleanly */
    in.enabled = 0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);
    assert(!c.runaway && !c.armed && c.gov_off_us == 0 && c.last_tgt == 0);

    /* Turning off while actively heating returns PHEAT_ACT_OFF once, then NONE */
    in = base_in(2000000);
    in.wait_active = 1;
    in.wait_max_ms = 5000.0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
    in.enabled = 0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
    assert(pheat_step(&c, &in) == PHEAT_ACT_NONE);
}

static void test_warmup_plateau_guard(void)
{
    struct wup_ctl w;
    struct wup_in in;
    uint64_t t;
    wup_reset(&w);

    memset(&in, 0, sizeof in);
    in.enabled = 1;
    in.p_valid = 1;
    in.in_warmup = 1;
    in.temp_ok = 1;
    in.target_c = 45;
    in.once_lim_min = 35;

    /* 1. Steady heating (+0.5 C every 3 min up to 21 min) never triggers */
    in.now_ms = 1000;
    in.temp_c = 20.0;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    assert(w.active && !w.released);
    for (int i = 1; i <= 7; i++) {
        in.now_ms = 1000 + (uint64_t)i * 180000ull;
        in.temp_c = 20.0 + i * 0.5;
        assert(wup_step(&w, &in) == WUP_ACT_NONE);
    }

    /* 2. Normal completion (in_warmup -> 0) resets cleanly */
    in.in_warmup = 0;
    in.now_ms += 1000;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    assert(!w.active && !w.spoofing && !w.released);

    /* 3. Thermal ceiling plateau: 18 -> 38.2 C in 10 min, then flat (< 0.3 C) for 5 min */
    in.in_warmup = 1;
    in.now_ms = 10000;
    in.temp_c = 18.0;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    in.now_ms = 10000 + 600000ull;
    in.temp_c = 38.2;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    in.now_ms = 10000 + 600000ull + 299000ull;
    in.temp_c = 38.4;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    in.now_ms = 10000 + 600000ull + 300000ull;
    assert(wup_step(&w, &in) == WUP_ACT_RELEASE);
    assert(w.spoofing && w.released && w.alert_why == WUP_WHY_PLATEAU);
    /* Restores immediately once chitu leaves warm-up */
    in.in_warmup = 0;
    in.now_ms += 200;
    assert(wup_step(&w, &in) == WUP_ACT_RESTORE);
    assert(!w.spoofing && !w.active && !w.released);

    /* 4. Dead heater: 20.0 -> 20.1 C for 8 min -> WUP_WHY_NOHEAT */
    wup_reset(&w);
    in.in_warmup = 1;
    in.now_ms = 1000;
    in.temp_c = 20.0;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    in.now_ms = 1000 + PHEAT_WUP_MIN_MS;
    in.temp_c = 20.1;
    assert(wup_step(&w, &in) == WUP_ACT_RELEASE);
    assert(w.alert_why == WUP_WHY_NOHEAT);

    /* 5. Slow continuous creep hitting P35 - 2 min (33 min) -> WUP_WHY_TIMEOUT */
    wup_reset(&w);
    in.in_warmup = 1;
    in.once_lim_min = 35;
    in.now_ms = 0;
    in.temp_c = 15.0;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    for (t = 120000ull; t < 33ull * 60000ull; t += 120000ull) {
        in.now_ms = t;
        in.temp_c += 0.4;
        assert(wup_step(&w, &in) == WUP_ACT_NONE);
    }
    in.now_ms = 33ull * 60000ull;
    in.temp_c += 0.4;
    assert(wup_step(&w, &in) == WUP_ACT_RELEASE);
    assert(w.alert_why == WUP_WHY_TIMEOUT);

    /* 6. 5 s safety fallback restores even if in_warmup stays 1; p_valid=0 restores immediately */
    in.now_ms += PHEAT_WUP_SPOOF_MS - 1;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    in.now_ms += 1;
    assert(wup_step(&w, &in) == WUP_ACT_RESTORE);
    assert(!w.spoofing && w.released);

    wup_reset(&w);
    in.in_warmup = 1;
    in.now_ms = 0;
    in.temp_c = 20.0;
    assert(wup_step(&w, &in) == WUP_ACT_NONE);
    in.now_ms = PHEAT_WUP_MIN_MS;
    assert(wup_step(&w, &in) == WUP_ACT_RELEASE);
    in.p_valid = 0;
    in.now_ms += 50;
    assert(wup_step(&w, &in) == WUP_ACT_RESTORE);
    assert(!w.spoofing && !w.active);
}

static void test_viscosity_auto_heat_boost(void)
{
    struct vboost_ctl vb;
    struct vboost_in in;
    vboost_reset(&vb);

    memset(&in, 0, sizeof in);
    in.now_ms = 10000;
    in.enabled = 0;
    in.heat_armed = 1;
    in.p_valid = 1;
    in.temp_ok = 1;
    in.temp_c = 27.0;
    in.base_target_c = 30;
    in.max_c = 50;
    in.layer = 50;
    in.visc_n = 10;
    in.visc_cls = 3;
    in.visc_thick_run = 6;
    in.visc_idx = 1.45;

    /* 1. Disabled -> always 0 */
    assert(vboost_step(&vb, &in) == 0 && !vb.stepped);

    /* 2. Enabled but insufficient run (< 5) -> 0 */
    in.enabled = 1;
    in.visc_thick_run = 4;
    assert(vboost_step(&vb, &in) == 0 && !vb.stepped);

    /* 3. Confirmed Viscous (>= 5 layers) -> +2 C first step */
    in.visc_thick_run = 5;
    assert(vboost_step(&vb, &in) == 2 && vb.stepped && vb.alert_eff_c == 32);

    /* 4. Cooldown blocks immediate second step (both time & layers required) */
    in.now_ms += 300000ull; /* only 5 min */
    in.layer += 20;
    assert(vboost_step(&vb, &in) == 2 && !vb.stepped);

    in.now_ms += 300000ull; /* now 10 min elapsed, >= 10 layers -> +4 C */
    assert(vboost_step(&vb, &in) == 4 && vb.stepped && vb.alert_eff_c == 34);

    /* 5. Third step hits +6 C max add cap (36 C), fourth step does not exceed +6 C */
    in.now_ms += VBOOST_COOLDOWN_MS;
    in.layer += VBOOST_COOLDOWN_LAYERS;
    assert(vboost_step(&vb, &in) == 6 && vb.stepped && vb.alert_eff_c == 36);
    in.now_ms += VBOOST_COOLDOWN_MS;
    in.layer += VBOOST_COOLDOWN_LAYERS;
    assert(vboost_step(&vb, &in) == 6 && !vb.stepped);

    /* 6. Hard 40 C cap respected when base_target_c is 38 C (max +2 C -> 40 C) */
    in.base_target_c = 38;
    assert(vboost_step(&vb, &in) == 0); /* manual target change resets boost */
    in.now_ms += 1000;
    assert(vboost_step(&vb, &in) == 2 && vb.stepped && vb.alert_eff_c == 40);
    in.now_ms += VBOOST_COOLDOWN_MS;
    in.layer += VBOOST_COOLDOWN_LAYERS;
    assert(vboost_step(&vb, &in) == 2 && !vb.stepped);

    /* 7. Disarming (print end / idle) resets boost to 0 */
    in.heat_armed = 0;
    assert(vboost_step(&vb, &in) == 0 && vb.boost_c == 0);
}

static void test_print_target_30_to_35(void)
{
    struct pheat_ctl c;
    struct pheat_in in = base_in(1000);
    pheat_reset(&c);
    in.wait_active = 1;
    in.wait_max_ms = 5000;
    in.temp_c = 30.3;
    in.target_c = 30;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF && !strcmp(c.decision, "hold"));
    in.target_c = 35;
    for (int tick = 1; tick <= 60; tick++) {
        in.now_ms += 50;
        in.now_us = in.now_ms * 1000;
        in.wait_el_ms = tick * 50;
        in.temp_c = tick < 30 ? 30.1 : 31.1;
        assert(pheat_step(&c, &in) == PHEAT_ACT_ON && !strcmp(c.decision, "request"));
    }
    in.wait_el_ms = 4700;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF && !strcmp(c.decision, "pre_uv"));
    in.wait_active = 0;
    in.uv_pwm_on = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF && !strcmp(c.decision, "uv_pwm"));
    in.uv_pwm_on = 0;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON && !strcmp(c.decision, "request"));
}

static void test_stock_restart_band(void)
{
    for (int target = 35; target <= 45; target += 10) {
        struct pheat_ctl c;
        struct pheat_in in = base_in(1000);
        int32_t range = 5, saved = 0;
        pheat_reset(&c);
        in.target_c = target;
        in.temp_c = target - 0.3;
        in.exposing = 1;
        assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
        in.exposing = 0;
        assert(pheat_step(&c, &in) == PHEAT_ACT_ON);
        assert(!(in.temp_c < target - range)); /* stock would refuse */
        pheat_range_update(&range, &saved, 1);
        pheat_range_update(&range, &saved, 1);
        assert(range == 0 && saved == 5 && in.temp_c < target - range);
        pheat_range_update(&range, &saved, 0); /* machine save */
        assert(range == 5 && !saved);
        pheat_range_update(&range, &saved, 1);
        in.temp_c = target + 0.3;
        assert(pheat_step(&c, &in) == PHEAT_ACT_OFF);
        pheat_range_update(&range, &saved, c.ours);
        assert(range == 5 && !saved);
    }
    int32_t range = 5, saved = 0;
    pheat_range_update(&range, &saved, 1);
    range = 3; /* another writer changed it before release */
    pheat_range_update(&range, &saved, 0);
    assert(range == 3 && !saved);
    range = 1;
    pheat_range_update(&range, &saved, 1);
    assert(range == 0 && saved == 1);
    pheat_range_update(&range, &saved, 0);
    assert(range == 1 && !saved);
    range = 0;
    pheat_range_update(&range, &saved, 1);
    assert(range == 0 && !saved);
}

static void test_peel_phase_psu_guard(void)
{
    struct pheat_ctl c;
    struct pheat_in in = base_in(1000);
    pheat_reset(&c);

    /* Exposure arms controller, heater stays OFF */
    in.exposing = 1;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF && !strcmp(c.decision, "exposure"));

    /* Immediately after UV ends, peel/release ("lift") with unknown/fast speed keeps heater OFF for 144 W PSU headroom */
    in.exposing = 0;
    in.peel_phase = 1;
    in.peel_speed_ds = 0.0;
    in.now_ms += 500;
    in.now_us = in.now_ms * 1000;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF && !strcmp(c.decision, "peel") && !c.ours && c.armed);

    /* Slow peel (<= 35 deg/s, e.g. viscous resin pinned at 10 deg/s) allows heating */
    in.peel_speed_ds = 10.0;
    in.now_ms += 500;
    in.now_us = in.now_ms * 1000;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON && !strcmp(c.decision, "request") && c.ours && c.armed);

    /* Boundary 35.0 deg/s still allowed */
    in.peel_speed_ds = PHEAT_SLOW_PEEL_DS;
    in.now_ms += 500;
    in.now_us = in.now_ms * 1000;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON && !strcmp(c.decision, "request") && c.ours);

    /* Mid-peel acceleration (vfast / snap > 35 deg/s) immediately turns heater OFF without disarming */
    in.peel_speed_ds = 50.0;
    in.now_ms += 500;
    in.now_us = in.now_ms * 1000;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF && !strcmp(c.decision, "peel") && !c.ours && c.armed && !c.runaway);

    /* Peel finishes -> heater turns ON cleanly */
    in.peel_phase = 0;
    in.peel_speed_ds = 0.0;
    in.now_ms += 2500;
    in.now_us = in.now_ms * 1000;
    assert(pheat_step(&c, &in) == PHEAT_ACT_ON && !strcmp(c.decision, "request") && c.ours);

    /* Entering fast peel while heating -> immediately turns OFF without disarming or runaway */
    in.peel_phase = 1;
    in.peel_speed_ds = 100.0;
    in.now_ms += 500;
    in.now_us = in.now_ms * 1000;
    assert(pheat_step(&c, &in) == PHEAT_ACT_OFF && !strcmp(c.decision, "peel") && !c.ours && c.armed && !c.runaway);
}

int main(void)
{
    test_pre_print_and_stock_modes();
    test_arm_and_continuous_cycle();
    test_uv_guard_and_preuv_latch();
    test_finish_pause_and_watchdog();
    test_thermostat_and_limits();
    test_runaway_and_disable_reset();
    test_warmup_plateau_guard();
    test_viscosity_auto_heat_boost();
    test_print_target_30_to_35();
    test_stock_restart_band();
    test_peel_phase_psu_guard();
    puts("sgheattest: ALL PASSED (11 suites)");
    return 0;
}
