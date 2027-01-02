/* Host unit tests for sgauto.h (Full Auto Tilt Control policy engine).
 * Compile & run:
 *   gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgautotest mods/src/sgtap/sgautotest.c && /tmp/sgautotest
 */
#include <assert.h>
#include <stdio.h>
#include "sgauto.h"

static void test_limit_geometry_scaling(void)
{
    struct sgauto_cfg cfg;
    double eff = 0.0;
    int lim_sup, lim_mini, lim_3row, lim_1row, lim_mono, lim_blind;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_BALANCED; /* 480 g/cm^2 */
    sgauto_cfg_clamp(&cfg);

    /* 1. Support forest (2.3 cm^2, peak_band 1.1) uses full area <= 6 cm^2, clamped by lim_min = pmin + 3.5*480 = 2145 g */
    lim_sup = sgauto_limit_g(&cfg, 1, 2.3, 1.1, 0.08, 465.0, &eff);
    assert(eff >= 2.29 && eff <= 2.31);
    assert(lim_sup >= 2140 && lim_sup <= 2160);

    /* 2. Small body (4.6 cm^2, peak_band 2.7, pmin 470) gets full 4.6 cm^2 -> 470 + 480*4.6 = 2678 g */
    lim_mini = sgauto_limit_g(&cfg, 1, 4.6, 2.7, 1.9, 470.0, &eff);
    assert(eff >= 4.59 && eff <= 4.61);
    assert(lim_mini >= 2670 && lim_mini <= 2690);

    /* 3. Large plate (60 cm^2, peak_band 14) scales linearly at 0.75 slope above 6 cm^2 -> eff = 46.5, capped at lim_max */
    int cap_del = SP_LCD_AREA_CM2 < 160.0 ? 5000 : 8000;
    int cap_bal = SP_LCD_AREA_CM2 < 160.0 ? 5500 : 8500;
    int cap_tgh = SP_LCD_AREA_CM2 < 160.0 ? 6500 : 10000;
    cfg.preset = SGAUTO_PRESET_DELICATE; /* 320 g/cm^2, lim_max = 8000 g (S4U) / 5000 g (M5U) */
    lim_3row = sgauto_limit_g(&cfg, 1, 60.0, 14.0, 3.0, 250.0, &eff);
    assert(eff >= 46.4 && eff <= 46.6);
    assert(lim_3row == cap_del);

    /* 4. Medium-large part (18 cm^2, peak_band 10): eff = 6 + 0.75*12 = 15.0 -> 250 + 320*15 = 5050 g (capped at 5000 on M5U) */
    lim_1row = sgauto_limit_g(&cfg, 1, 18.0, 10.0, 3.0, 250.0, &eff);
    assert(eff >= 14.9 && eff <= 15.1);
    if (SP_LCD_AREA_CM2 < 160.0)
        assert(lim_1row == 5000);
    else
        assert(lim_1row >= 5040 && lim_1row <= 5060);

    /* 5. Huge solid monolith (50 cm^2 single island): per-preset lim_max 8000/8500/10000 g (S4U) or 5000/5500/6500 g (M5U) */
    lim_mono = sgauto_limit_g(&cfg, 1, 50.0, 35.0, 35.0, 250.0, &eff);
    assert(eff >= 38.9 && eff <= 39.1);
    assert(lim_mono == cap_del);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    assert(sgauto_limit_g(&cfg, 1, 50.0, 35.0, 35.0, 250.0, &eff) == cap_bal);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    assert(sgauto_limit_g(&cfg, 1, 50.0, 35.0, 35.0, 250.0, &eff) == cap_tgh);

    /* 6. Missing RLE image falls back cleanly inside safe clamps (250 + 480*8.5 = 4330 g) */
    cfg.preset = SGAUTO_PRESET_BALANCED;
    lim_blind = sgauto_limit_g(&cfg, 0, 0.0, 0.0, 0.0, 250.0, &eff);
    assert(lim_blind >= 4320 && lim_blind <= 4340);

    /* 7. Delicate < Balanced < Tough monotonicity on medium layer (10 cm^2) */
    cfg.preset = SGAUTO_PRESET_DELICATE;
    int lim_del = sgauto_limit_g(&cfg, 1, 10.0, 8.0, 3.0, 250.0, &eff);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    int lim_bal = sgauto_limit_g(&cfg, 1, 10.0, 8.0, 3.0, 250.0, &eff);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    int lim_tgh = sgauto_limit_g(&cfg, 1, 10.0, 8.0, 3.0, 250.0, &eff);
    assert(lim_del < lim_bal && lim_bal < lim_tgh);

    /* 8. Custom stress override (380 g/cm^2 -> between Delicate 320 and Balanced 480) */
    cfg.stress_g = 380;
    sgauto_cfg_clamp(&cfg);
    assert(sgauto_stress_g(&cfg) == 380);
    int lim_cust = sgauto_limit_g(&cfg, 1, 10.0, 8.0, 3.0, 250.0, &eff);
    assert(lim_cust > lim_del && lim_cust < lim_bal);
}

static void test_auto_n_raft_detection(void)
{
    struct sgauto_state st;
    sgauto_state_reset(&st);

    /* Model with raft (5 bottom layers, 0.05 mm layers, raft ends at L12 -> supports at L13) */
    for (int l = 1; l <= 12; l++) {
        int in_r = sgauto_update_raft(&st, l, 5, l * 0.05, 1, 40.0, 18.0, 2);
        assert(in_r == 1);
    }
    /* L13: first support layer (debounce needs 2 consecutive layers; repeated WAIT+LIFT calls on L13 must NOT double-count!) */
    assert(sgauto_update_raft(&st, 13, 5, 13 * 0.05, 1, 3.0, 0.25, 45) == 1);
    assert(sgauto_update_raft(&st, 13, 5, 13 * 0.05, 1, 3.0, 0.25, 45) == 1);
    assert(st.raft_done == 0 && st.raft_low_run == 1);
    /* L14: second support layer -> latches raft_done = 1 */
    assert(sgauto_update_raft(&st, 14, 5, 14 * 0.05, 1, 3.2, 0.25, 48) == 0);
    assert(st.raft_done == 1 && st.raft_end_layer == 13);
    /* Once done, never re-enters raft even if body gets huge later */
    assert(sgauto_update_raft(&st, 50, 5, 2.50, 1, 80.0, 50.0, 1) == 0);

    /* Raftless solid model printed directly on plate at 0.025 mm -> smoothly exits around Z >= 1.2 mm */
    sgauto_state_reset(&st);
    int exited_at = 0;
    for (int l = 1; l <= 60; l++) {
        int in_r = sgauto_update_raft(&st, l, 5, l * 0.025, 1, 25.0, 25.0, 1);
        if (!in_r && !exited_at)
            exited_at = l;
    }
    assert(exited_at > 40 && exited_at <= 55);
}

static void test_fep_lag_viscosity_hinge_and_overhang(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_BALANCED;
    sgauto_state_reset(&st);
    st.raft_done = 1;

    /* Front part vs rear-hinge part -> hinge compensation widens win_deg */
    memset(&in, 0, sizeof in);
    in.layer1 = 30;
    in.bot_layers = 5;
    in.z_mm = 1.5;
    in.geom_valid = 1;
    in.cm2 = 10.0;
    in.peak_band_cm2 = 8.0;
    in.max_isl_cm2 = 6.0;
    in.max_isl_ymax = 0.15; /* front */
    in.ymax = 0.15;
    in.isl_cnt = 2;
    in.peak_min = 250.0;
    in.nfloor_g = 0.5;
    sgauto_compute_layer(&st, &cfg, &in);
    double win_front = st.win_deg;
    int ret_s2_normal = st.ret_s2_ds;
    assert((st.flags & SGAUTO_F_OVERHANG) == 0);
    assert((st.flags & SGAUTO_F_FEP_BOOST) == 0);

    in.max_isl_ymax = 0.90; /* near rear hinge */
    in.ymax = 0.90;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.win_deg > win_front + 3.0);

    /* Stretched FEP (sep_deg lagging geom_deg by +14 deg + 2 reb_lost events) -> adds FEP boost */
    for (int i = 0; i < 6; i++)
        sgauto_update_feedback(&st, 0, 0, 1, 10.0, 6.0, 50.0, 64.0, i < 2 ? 1 : 0, 0, 400.0, 220.0, 2.2);
    in.max_isl_ymax = 0.15;
    in.ymax = 0.15;
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_FEP_BOOST) != 0);
    assert(st.win_deg > win_front + 5.0);

    /* Thick cold resin (high squish_hold_g + long wait) -> visc_idx rises, Return S2 & Release S2 slow down */
    for (int i = 0; i < 10; i++)
        sgauto_update_feedback(&st, 0, 0, 1, 10.0, 6.0, 50.0, 54.0, 0, 0, 1600.0, 1100.0, 9.0);
    assert(st.visc_idx > 1.5);
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_VISC_SLOW) != 0);
    assert(st.ret_s2_ds < ret_s2_normal - 10);
    assert(st.dw_max >= 60.0);

    /* New overhang/bridge appearing on normal layer + noisy sensor floor (capped <= 6.0 g on Balanced) */
    in.new_area_cm2 = 2.4;
    in.nfloor_g = 2.4;
    in.suction_state = 2;
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_OVERHANG) != 0);
    assert((st.flags & SGAUTO_F_SUC_GUARD) != 0);
    assert(st.ret_s2_ds <= 24);
    assert(st.ret_ang_deg == 36);
    assert(st.dw_grad >= 2.4 * 2.2 - 0.1 && st.dw_grad <= 5.5);

    /* Thin support forest on Fast at normal body height & normal viscosity -> fast Return S2 (128 deg/s, 16 deg clean body),
     * 128 deg/s Release S1 & Geometry-Aware pure-support dw_grad (capped at <= 12.0 g / 0.4 s = 30 g/s Band 3 ceiling) */
    st.visc_idx = 1.0;
    st.visc_n = 0;
    st.last_squish_g = 200.0;
    cfg.preset = SGAUTO_PRESET_TOUGH;
    in.z_mm = 12.0;
    in.cm2 = 2.3;
    in.peak_band_cm2 = 1.5;
    in.max_isl_cm2 = 0.1;
    in.new_area_cm2 = 0.0;
    in.suction_state = 0;
    in.nfloor_g = 8.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.rel_s1_ds == 128);
    assert(st.ret_s2_ds == 128 && st.ret_ang_deg == 16);
    assert(st.dw_grad >= 11.9 && st.dw_grad <= 12.05);

    /* Detail islands >= 1.0 cm^2 stay on solid-wall Band 2 (no Geometry-Aware relaxation) */
    in.max_isl_cm2 = 1.0;
    in.nfloor_g = 0.5;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_grad >= 4.45 && st.dw_grad <= 4.55);

    /* Calibrated solid-wall dw_grad (max_isl >= 1.5 cm^2): 4.2-6.0 / 7.0-10.0 / 11.2-15.0 g/s on 40 Hz */
    in.nfloor_g = 0.5;
    in.max_isl_cm2 = 2.0;
    cfg.preset = SGAUTO_PRESET_DELICATE;
    in.cm2 = 2.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 2.5 && st.rel_s1_ds == 72);
    in.cm2 = 9.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad >= 3.05 && st.dw_grad <= 3.15);
    in.cm2 = 35.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 3.6);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    in.cm2 = 2.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 3.5 && st.rel_s1_ds == 100);
    in.cm2 = 35.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 5.0);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    in.cm2 = 2.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 4.5 && st.rel_s1_ds == 128);
    in.cm2 = 9.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad >= 5.3 && st.dw_grad <= 5.4);
    in.cm2 = 35.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 6.0);

    /* Waveform closed-loop feedback: 2 consecutive M-peak + Plateau + Chatter layers trigger auto-adjust */
    in.max_isl_cm2 = 6.0;
    in.cm2 = 10.0;
    in.peak_band_cm2 = 8.0;
    sgauto_compute_layer(&st, &cfg, &in);
    int r1_base = st.rel_s1_ds, t2_base = st.ret_s2_ds, ta_base = st.ret_ang_deg;
    double win_base = st.win_deg;
    /* Single anomaly layer (debounced) must NOT change policy yet */
    sgauto_update_wave_valid(&st, 0, 1 | 8 | 16, 1, 1);
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_WAVE_ADJ) == 0 && st.ret_ang_deg == ta_base);
    /* Second consecutive anomaly layer activates closed-loop corrections */
    sgauto_update_wave_valid(&st, 0, 1 | 8 | 16, 1, 1);
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_WAVE_ADJ) != 0);
    assert(st.ret_ang_deg == ta_base + 10 && st.ret_s2_ds < t2_base);
    assert(st.rel_s1_ds < r1_base && st.win_deg >= win_base + 3.5);
    for (int i = 0; i < 8; i++)
        sgauto_update_wave_valid(&st, 0, 0, 0, 0);
    assert(st.wave_plat_lvl && st.wave_chat_lvl && st.wave_mpeak_lvl);
    /* 6 clean layers decay all waveform adjustments back to 0 */
    for (int i = 0; i < 6; i++)
        sgauto_update_wave_valid(&st, 0, 0, 1, 1);
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_WAVE_ADJ) == 0 && st.ret_ang_deg == ta_base);
}

static void test_idle_preview(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st_del, st_bal, st_tgh;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    sgauto_state_reset(&st_del);
    sgauto_state_reset(&st_bal);
    sgauto_state_reset(&st_tgh);

    cfg.preset = SGAUTO_PRESET_DELICATE;
    sgauto_compute_idle(&st_del, &cfg, 250.0);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    sgauto_compute_idle(&st_bal, &cfg, 250.0);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    sgauto_compute_idle(&st_tgh, &cfg, 250.0);

    assert(st_del.lim_eff < st_bal.lim_eff && st_bal.lim_eff < st_tgh.lim_eff);
    assert(st_del.rel_s1_ds < st_bal.rel_s1_ds && st_bal.rel_s1_ds < st_tgh.rel_s1_ds);
    assert(st_del.ret_s2_ds < st_bal.ret_s2_ds && st_bal.ret_s2_ds < st_tgh.ret_s2_ds);
    assert(st_del.win_deg > st_bal.win_deg && st_bal.win_deg > st_tgh.win_deg);
    assert(st_tgh.dw_min == 0.4 && st_tgh.dw_win == 0.4 && st_tgh.dw_max == 30.0);
    assert(st_bal.dw_min == 0.5 && st_bal.dw_win == 0.5 && st_bal.dw_max == 45.0);
    assert(st_del.dw_min == 0.7 && st_del.dw_win == 0.6 && st_del.dw_max == 45.0);
    assert(st_bal.rel_s1_ds == 100 && st_bal.ret_s2_ds == 56);
    assert(st_bal.ret_ang_deg == 30);
    assert((st_bal.flags & SGAUTO_F_ON) != 0);
}

static void test_wait_preview_and_profile(void)
{
    struct sgauto_state s;
    struct sgauto_cfg cfg = {1, SGAUTO_PRESET_TOUGH, 0};
    struct sgauto_in in = {.bot_layers=16, .trans_layers=7, .peak_min=350};
    sgauto_state_reset(&s);
    for (int l = 1; l <= 25; ++l) {
        in.layer1 = l;
        in.z_mm = l * 0.05;
        in.preview = 1;
        in.geom_valid = 0;
        sgauto_compute_layer(&s, &cfg, &in);
        assert(s.raft_last_layer == l - 1);
        in.preview = 0;
        in.geom_valid = 1;
        in.cm2 = l < 10 ? 40 : 4;
        sgauto_compute_layer(&s, &cfg, &in);
        assert(s.raft_peak_cm2 == 40);
        if (l <= 23) assert(s.flags & SGAUTO_F_RAFT);
    }
    assert(s.raft_end_layer == 24 && s.raft_jump_layer == 25);
    sgauto_state_reset(&s);
    in.layer1 = 46;
    in.z_mm = 2.3;
    sgauto_compute_layer(&s, &cfg, &in);
    assert(s.raft_done && s.raft_jump_layer == 0);
    for (int l = 0; l < 14; l++)
        sgauto_update_feedback(&s, 0, 0, 1, 4, 3, 50, 40, l < 2, 0, 0, -1, 0);
    assert(!s.reb_lost_cnt);
}

static void test_viscous_low_z_and_raft_wait(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_BALANCED;
    sgauto_state_reset(&st);

    /* Raft phase gets full 60 s wait ceiling (45 s on Tough) so viscous resin isn't cut off at 25 s */
    memset(&in, 0, sizeof in);
    in.layer1 = 3;
    in.bot_layers = 8;
    in.z_mm = 0.12;
    in.geom_valid = 1;
    in.cm2 = 150.0;
    in.peak_band_cm2 = 50.0;
    in.max_isl_cm2 = 150.0;
    in.isl_cnt = 1;
    in.peak_min = 100.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_RAFT) != 0);
    assert(st.dw_max == 60.0);

    cfg.preset = SGAUTO_PRESET_TOUGH;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_max == 60.0);

    /* Post-raft low-Z viscous resin with small islands (max_isl < 1 cm^2):
     * plate proximity (Z = 1.0 mm) + high squish must keep Return S2 soft instead of jumping to 84 deg/s */
    cfg.preset = SGAUTO_PRESET_BALANCED;
    st.raft_done = 1;
    for (int i = 0; i < 6; i++)
        sgauto_update_feedback(&st, 0, 0, 1, 35.0, 0.8, 45.0, 46.0, 0, 0, 6200.0, 3200.0, 45.0);
    assert(st.visc_idx > 1.8 && st.last_squish_g == 6200.0);
    in.layer1 = 22;
    in.z_mm = 1.0;
    in.cm2 = 35.0;
    in.peak_band_cm2 = 12.0;
    in.max_isl_cm2 = 0.6;
    in.isl_cnt = 40;
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_VISC_SLOW) != 0);
    assert(st.ret_s2_ds <= 26);
    assert(st.ret_ang_deg == 36);

    /* High Z (15 mm) with calm squish -> small islands return fast again (Balanced t2_light = 108 deg/s) */
    st.last_squish_g = 600.0;
    in.layer1 = 300;
    in.z_mm = 15.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.ret_s2_ds == 108 && st.ret_ang_deg == 20);
}

static void test_squish_viscosity_index(void)
{
    struct sgauto_state st;
    /* Real 100 ms/bin wait waveforms from KorokDiorama (16K thick) vs Siraya Tech (12K normal) */
    const int korok_body[16] = {390, 815, 585, 386, 308, 255, 222, 185, 155, 134, 117, 102, 88, 76, 65, 55};
    const int korok_lowz[16] = {7354, 8094, 8554, 7216, 6593, 6111, 5700, 5350, 5050, 4800, 4550, 4313, 4050, 3800, 3600, 3400};
    const int thin_splash[10] = {2569, 2847, 2989, 25, 10, 5, 2, 1, 0, 0};
    const int tiny_pin[8]     = {35, 80, 40, 12, 5, 2, 0, 0};
    double r500 = -1.0, tt;

    /* 1. Pure viscous tail extraction skips 0..0.3 s inertial spike (308 -> 154 g in ~405 ms) */
    tt = sgauto_wait_tail_ms(korok_body, 16, &r500);
    assert(tt >= 380.0 && tt <= 450.0);
    assert(r500 > 0.20 && r500 < 0.35);

    tt = sgauto_wait_tail_ms(thin_splash, 10, &r500);
    assert(tt == 0.0 && r500 < 0.02);

    tt = sgauto_wait_tail_ms(tiny_pin, 8, &r500);
    assert(tt < 0.0); /* too weak -> ignored */

    /* 2. Early low-Z viscous resin registers Viscous/Heavy before body starts */
    sgauto_state_reset(&st);
    for (int i = 0; i < 4; i++)
        sgauto_update_viscosity(&st, 0, 1.0, 23.0, 0.5, 0, 8554.0, 5500.0, 40.0, korok_lowz, 16);
    assert(st.visc_n == 4 && st.visc_body_n == 0);
    assert(st.visc_cls >= SGAUTO_VISC_VISCOUS && st.visc_idx > 1.35);

    /* 3. Clean hollow body (large isl = 12.7 cm^2 where hold/isl is small!) STILL detects Viscous via t_tail */
    for (int i = 0; i < 8; i++)
        sgauto_update_viscosity(&st, 0, 30.0, 25.6, 12.7, 1, 815.0, 222.0, 5.5, korok_body, 16);
    assert(st.visc_body_n == 8);
    assert(st.visc_cls >= SGAUTO_VISC_VISCOUS && st.visc_idx >= 1.35);
    assert(st.visc_thick_run >= 5);
    assert(st.visc_base > 1.30);

    /* 4. Suction cup (suction == 2) must NEVER inflate viscosity index */
    sgauto_state_reset(&st);
    for (int i = 0; i < 5; i++)
        sgauto_update_viscosity(&st, 0, 20.0, 10.0, 5.0, 0, 600.0, 15.0, 1.2, thin_splash, 10);
    assert(st.visc_cls == SGAUTO_VISC_THIN && st.visc_idx < 0.80);
    double v_before = st.visc_idx;
    for (int i = 0; i < 5; i++)
        sgauto_update_viscosity(&st, 0, 25.0, 10.0, 5.0, 2, 4000.0, 2500.0, 20.0, korok_lowz, 16);
    assert(st.visc_idx == v_before && st.visc_cls == SGAUTO_VISC_THIN);

    /* 5. Tiny pins (< 200 g) must NOT wipe out an established viscosity reading */
    for (int i = 0; i < 6; i++)
        sgauto_update_viscosity(&st, 0, 60.0, 0.4, 0.2, 0, 80.0, 5.0, 0.6, tiny_pin, 8);
    assert(st.visc_idx == v_before);
}

static void test_physics_v2_support_neck_and_feedforward(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;
    int lim_solid, lim_neck;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_BALANCED;
    sgauto_state_reset(&st);
    st.raft_done = 1;
    memset(&in, 0, sizeof in);
    in.bot_layers = 5;
    in.z_mm = 10.0;
    in.geom_valid = 1;
    in.isl_cnt = 1;
    in.peak_min = 300.0;

    /* 1. preview=1 must NOT mutate neck window or neck_min_cm2 */
    in.layer1 = 20; in.cm2 = 1.5; in.max_isl_cm2 = 1.5; in.preview = 1;
    sgauto_compute_layer(&st, &cfg, &in);
    sgauto_compute_layer(&st, &cfg, &in);
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.neck_win_n == 0 && st.neck_min_cm2 == 0.0);

    /* 2. Solid base (KorokDiorama-like: 10.6 -> 22.0 cm^2, 1 outlier 0.3 cm^2 ignored by 3-layer median) */
    in.preview = 0;
    in.layer1 = 21; in.cm2 = 10.6; in.max_isl_cm2 = 10.6; sgauto_compute_layer(&st, &cfg, &in);
    in.layer1 = 22; in.cm2 = 0.30; in.max_isl_cm2 = 0.30; sgauto_compute_layer(&st, &cfg, &in);
    in.layer1 = 23; in.cm2 = 10.6; in.max_isl_cm2 = 10.6; sgauto_compute_layer(&st, &cfg, &in);
    assert(st.neck_min_cm2 >= 10.59 && st.neck_min_cm2 <= 10.61);
    in.layer1 = 24; in.cm2 = 22.0; in.max_isl_cm2 = 22.0; in.peak_band_cm2 = 10.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.neck_ratio > 2.0 && st.neck_ratio < 2.15);
    assert(st.f_neck > 0.98 && st.f_neck < 1.0);
    assert((st.flags & SGAUTO_F_NECK_GUARD) == 0);
    lim_solid = st.lim_eff;
    assert(st.rel_s1_ds == 100);

    /* 3. Lightly supported miniature (1.5 -> 12.0 cm^2 -> neck_ratio = 8.0, f_neck = 0.55) */
    sgauto_state_reset(&st);
    st.raft_done = 1;
    for (int i = 0; i < 3; i++) {
        in.layer1 = 20 + i; in.cm2 = 1.5; in.max_isl_cm2 = 1.5; in.peak_band_cm2 = 1.5;
        sgauto_compute_layer(&st, &cfg, &in);
    }
    assert(st.neck_min_cm2 == 1.5);
    in.layer1 = 23; in.cm2 = 12.0; in.max_isl_cm2 = 12.0; in.peak_band_cm2 = 8.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.neck_ratio == 8.0 && st.f_neck == 0.55);
    assert((st.flags & SGAUTO_F_NECK_GUARD) != 0);
    lim_neck = st.lim_eff;
    assert(lim_neck < lim_solid && lim_neck < 3500);
    assert(st.rel_s1_ds <= 56);

    /* 4. Suction & overhang feed-forward caps on Release S1 */
    in.suction_state = 2; in.new_area_cm2 = 0.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.rel_s1_ds <= 20);
    in.suction_state = 0; in.new_area_cm2 = 2.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.rel_s1_ds <= 24);

    /* 5. Immediate post-raft low-Z guard (Z = 2.0 mm, cm2 = 15.0, normal visc = 1.0, squish = 0) */
    sgauto_state_reset(&st);
    st.raft_done = 1;
    in.layer1 = 30; in.z_mm = 2.0; in.cm2 = 15.0; in.max_isl_cm2 = 0.5; in.new_area_cm2 = 0.0; in.suction_state = 0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.ret_s2_ds <= 70 && st.ret_ang_deg >= 30);
}

static void test_gauge_rate_window_raft_ramp_and_fast_tail(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;
    const int l460_bins[14] = {0, 14, 348, 125, 62, 36, 24, 17, 11, 7, 5, 3, 1, 0};
    double r500 = -1.0, tt;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    sgauto_state_reset(&st);
    memset(&in, 0, sizeof in);
    in.bot_layers = 5;
    in.geom_valid = 1;
    in.peak_min = 320.0;

    /* 1. 40 Hz vs 5 Hz adaptive dw_win/dw_min on body, raft, and thick resin */
    st.raft_done = 1;
    in.layer1 = 100; in.z_mm = 10.0; in.cm2 = 8.0; in.max_isl_cm2 = 2.0; in.isl_cnt = 4;

    cfg.preset = SGAUTO_PRESET_BALANCED;
    in.gauge_hz = 40;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.5 && st.dw_min == 0.5 && st.dw_max == 45.0);
    in.gauge_hz = 5;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.0 && st.dw_min == 1.0);

    cfg.preset = SGAUTO_PRESET_TOUGH;
    in.gauge_hz = 40;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.4 && st.dw_min == 0.4 && st.dw_max == 30.0);
    in.gauge_hz = 5;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.0 && st.dw_min == 1.0);

    cfg.preset = SGAUTO_PRESET_DELICATE;
    in.gauge_hz = 40;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.6 && st.dw_min == 0.7);
    in.gauge_hz = 5;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.2 && st.dw_min == 1.2);

    /* Thick resin (visc > 1.45):
     * - On 40 Hz small islands (<= 2 cm^2), keep crisp dw_win/dw_min while still raising dw_max.
     * - On larger islands (>= 6 cm^2) or 5 Hz, widen dw_win/dw_min for slow Stefan noise rejection. */
    st.visc_n = 10; st.visc_idx = 1.65;
    cfg.preset = SGAUTO_PRESET_BALANCED;
    in.gauge_hz = 40; in.max_isl_cm2 = 2.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.5 && st.dw_min == 0.5 && st.dw_max == 60.0);
    in.max_isl_cm2 = 6.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.0 && st.dw_min == 1.0 && st.dw_max == 60.0);
    in.gauge_hz = 5; in.max_isl_cm2 = 2.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.5 && st.dw_min == 1.5 && st.dw_max == 60.0);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    in.gauge_hz = 40; in.max_isl_cm2 = 2.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.4 && st.dw_min == 0.4 && st.dw_max == 45.0);
    in.max_isl_cm2 = 6.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.6 && st.dw_min == 0.6 && st.dw_max == 45.0);
    in.gauge_hz = 5; in.max_isl_cm2 = 2.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.0 && st.dw_min == 1.2 && st.dw_max == 45.0);
    cfg.preset = SGAUTO_PRESET_DELICATE;
    in.gauge_hz = 40; in.max_isl_cm2 = 2.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.6 && st.dw_min == 0.7 && st.dw_max == 60.0);
    in.max_isl_cm2 = 6.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.0 && st.dw_min == 1.2 && st.dw_max == 60.0);
    in.gauge_hz = 5; in.max_isl_cm2 = 2.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 1.5 && st.dw_min == 1.7 && st.dw_max == 60.0);

    /* 2. Scaled raft dw_grad across Delicate / Balanced / Tough (small vs 60 cm^2 raft) */
    sgauto_state_reset(&st);
    in.layer1 = 3; in.z_mm = 0.1; in.gauge_hz = 40; in.max_isl_cm2 = 15.0;
    cfg.preset = SGAUTO_PRESET_DELICATE;
    in.cm2 = 8.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 5.5 && st.dw_win == 0.8 && st.dw_max == 60.0);
    in.cm2 = 60.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 9.5 && st.dw_max == 60.0);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    in.cm2 = 8.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 5.5 && st.dw_win == 0.8 && st.dw_min == 2.0 && st.dw_max == 60.0);
    in.cm2 = 60.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 9.5 && st.dw_max == 60.0);
    in.cm2 = 120.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 9.5);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    in.cm2 = 8.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 5.5 && st.dw_win == 0.8 && st.dw_min == 2.0 && st.dw_max == 60.0);
    in.cm2 = 60.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 9.5 && st.dw_max == 60.0);
    in.cm2 = 120.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 9.5);

    /* 3. 4-layer smooth post-raft Return S2 and Release S2 ramp prevents 1-layer jump */
    sgauto_state_reset(&st);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    st.raft_done = 1;
    st.raft_end_layer = 30;
    in.z_mm = 6.0; in.cm2 = 4.0; in.max_isl_cm2 = 0.2; in.isl_cnt = 40; in.gauge_hz = 40;
    in.layer1 = 31; sgauto_compute_layer(&st, &cfg, &in); int t2_1 = st.ret_s2_ds, r2_1 = st.rel_s2_ds;
    in.layer1 = 32; sgauto_compute_layer(&st, &cfg, &in); int t2_2 = st.ret_s2_ds, r2_2 = st.rel_s2_ds;
    in.layer1 = 33; sgauto_compute_layer(&st, &cfg, &in); int t2_3 = st.ret_s2_ds, r2_3 = st.rel_s2_ds;
    in.layer1 = 34; sgauto_compute_layer(&st, &cfg, &in); int t2_4 = st.ret_s2_ds, r2_4 = st.rel_s2_ds;
    assert(t2_1 > 30 && t2_1 < 55);
    assert(t2_1 < t2_2 && t2_2 < t2_3 && t2_3 < t2_4);
    assert(t2_4 == 108);
    assert(r2_1 > 90 && r2_1 < 110);
    assert(r2_1 < r2_2 && r2_2 < r2_3 && r2_3 < r2_4);
    assert(r2_4 == 140);

    /* 4. Real L460 Tough fast-wait waveform (bins[pi+3] = 36 < 40) must NOT collapse to 0 ms / Thin */
    tt = sgauto_wait_tail_ms(l460_bins, 14, &r500);
    assert(tt >= 160.0 && tt <= 220.0);
    sgauto_state_reset(&st);
    for (int i = 0; i < 6; i++)
        sgauto_update_viscosity(&st, 0, 18.0, 8.76, 3.22, 0, 348.0, 20.0, 1.39, l460_bins, 14);
    assert(st.visc_cls == SGAUTO_VISC_NORMAL);
    assert(st.visc_idx >= 0.80 && st.visc_idx < 1.30);
    /* 5. Manual v2 sgauto_limit_g_ex() with custom stress budget, custom cap, and neck derating */
    {
        double eff = 0.0;
        int l_full = sgauto_limit_g_ex(350.0, 4500.0, 1, 10.0, 8.0, 5.0, 300.0, 1.0, &eff);
        int l_neck = sgauto_limit_g_ex(350.0, 4500.0, 1, 10.0, 8.0, 5.0, 300.0, 0.65, &eff);
        int l_cap  = sgauto_limit_g_ex(500.0, 4500.0, 1, 30.0, 20.0, 15.0, 300.0, 1.0, &eff);
        assert(eff >= 23.9 && eff <= 24.1);
        assert(l_full == 3450); /* 300 + 350 * 9.0 */
        assert(l_neck < l_full && l_neck >= 2340 && l_neck <= 2360); /* 300 + 350 * 9.0 * 0.65 */
        assert(l_cap == 4500);  /* capped cleanly at custom Manual cap */
    }

    /* 6. Wide raft must NOT inflate visc_idx or raise SGAUTO_F_VISC_SLOW while visc_n < 2 */
    {
        const int raft_bins[24] = {0, 100, 4200, 4100, 3900, 3600, 3300, 3000, 2700, 2400, 2100, 1800,
                                   1500, 1300, 1100, 950, 800, 700, 600, 500, 420, 350, 280, 220};
        sgauto_state_reset(&st);
        memset(&in, 0, sizeof in);
        cfg.preset = SGAUTO_PRESET_BALANCED;
        in.bot_layers = 5; in.layer1 = 3; in.z_mm = 0.1; in.geom_valid = 1;
        in.cm2 = 58.0; in.max_isl_cm2 = 15.0; in.isl_cnt = 4; in.peak_min = 320.0;
        sgauto_update_viscosity(&st, 1, 0.1, 58.0, 15.0, 0, 4200.0, 2800.0, 12.0, raft_bins, 24);
        assert(st.visc_n == 0);
        assert(st.last_squish_g == 4200.0);
        sgauto_compute_layer(&st, &cfg, &in);
        assert((st.flags & SGAUTO_F_VISC_SLOW) == 0);
    }

    /* 7. Smooth post-raft low-Z Return S2: no abrupt bang-bang jump across cm2 = 10 cm^2 / squish = 3000 g */
    {
        int s_hi, s_lo;
        sgauto_state_reset(&st);
        st.raft_done = 1; st.raft_end_layer = 30;
        st.last_squish_g = 2900.0;
        memset(&in, 0, sizeof in);
        cfg.preset = SGAUTO_PRESET_TOUGH;
        in.bot_layers = 5; in.layer1 = 52; in.z_mm = 1.9; in.geom_valid = 1;
        in.max_isl_cm2 = 1.3; in.isl_cnt = 20; in.peak_min = 320.0;
        in.cm2 = 10.3;
        sgauto_compute_layer(&st, &cfg, &in);
        s_hi = st.ret_s2_ds;
        in.layer1 = 53; in.cm2 = 9.8;
        sgauto_compute_layer(&st, &cfg, &in);
        s_lo = st.ret_s2_ds;
        assert(s_lo - s_hi <= 10 && s_hi - s_lo <= 10);
    }
}

static void test_v21_tail_and_smooth_thresholds(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;
    double r500, tt;
    int cens;

    /* P0 §4.1: wait_tail_ms edge cases */
    const int short4[4] = {800, 600, 450, 300};
    tt = sgauto_wait_tail_ms_ex(short4, 4, &r500, &cens);
    assert(tt < 0.0 && r500 < 0.0 && cens == 0);

    const int no_r500[5] = {800, 600, 450, 300, 100};
    tt = sgauto_wait_tail_ms_ex(no_r500, 5, &r500, &cens);
    assert(tt >= 0.0 && r500 < 0.0 && cens == 0);

    const int cens9[9] = {800, 600, 450, 300, 280, 260, 240, 200, 170};
    tt = sgauto_wait_tail_ms_ex(cens9, 9, &r500, &cens);
    assert(tt >= 499.9 && tt <= 500.1 && cens == 1);

    const int cross11[11] = {800, 600, 450, 300, 280, 260, 240, 200, 170, 130, 80};
    tt = sgauto_wait_tail_ms_ex(cross11, 11, &r500, &cens);
    assert(tt >= 549.9 && tt <= 550.1 && cens == 0);

    const int step1g[7] = {500, 100, 50, 30, 16, 15, 12};
    tt = sgauto_wait_tail_ms_ex(step1g, 7, &r500, &cens);
    assert(tt >= 199.9 && tt <= 200.1 && cens == 0);

    const int shifted[13] = {5, 20, 800, 600, 450, 300, 280, 260, 240, 200, 170, 130, 80};
    tt = sgauto_wait_tail_ms_ex(shifted, 13, &r500, &cens);
    assert(tt >= 549.9 && tt <= 550.1 && cens == 0);

    /* Censored tail must NOT update visc_n or visc_idx */
    sgauto_state_reset(&st);
    sgauto_update_viscosity(&st, 0, 10.0, 8.0, 4.0, 0, 800.0, 200.0, 2.0, cens9, 9);
    assert(st.visc_n == 0);

    /* P1 §4.1: smooth threshold transitions (no binary jumps) */
    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_BALANCED;
    sgauto_state_reset(&st);
    st.raft_done = 1;
    st.raft_end_layer = 20;
    st.visc_n = 4;
    st.visc_idx = 1.0;
    memset(&in, 0, sizeof in);
    in.bot_layers = 5; in.layer1 = 150; in.z_mm = 8.0; in.geom_valid = 1;
    in.cm2 = 15.0; in.gauge_hz = 40; in.peak_min = 100.0;

    in.max_isl_cm2 = 9.99; sgauto_compute_layer(&st, &cfg, &in); double dwm_a = st.dw_min;
    in.max_isl_cm2 = 10.00; sgauto_compute_layer(&st, &cfg, &in); double dwm_b = st.dw_min;
    assert(dwm_b - dwm_a <= 0.11 && dwm_a - dwm_b <= 0.11);

    in.max_isl_cm2 = 11.99; sgauto_compute_layer(&st, &cfg, &in); int t2_a = st.ret_s2_ds;
    in.max_isl_cm2 = 12.00; sgauto_compute_layer(&st, &cfg, &in); int t2_b = st.ret_s2_ds;
    assert(t2_b - t2_a <= 2 && t2_a - t2_b <= 2);

    in.max_isl_cm2 = 12.0;
    st.visc_idx = 1.450; sgauto_compute_layer(&st, &cfg, &in);
    double w_a = st.dw_win, m_a = st.dw_min, mx_a = st.dw_max;
    st.visc_idx = 1.451; sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win - w_a <= 0.01 && w_a - st.dw_win <= 0.01);
    assert(st.dw_min - m_a <= 0.01 && m_a - st.dw_min <= 0.01);
    assert(st.dw_max - mx_a <= 0.1 && mx_a - st.dw_max <= 0.1);
}

static void test_recovery_and_early_wait(void)
{
    struct sgauto_state s;
    struct sgauto_cfg cfg = {1, 1, 0};
    struct sgauto_in in = {.layer1=718, .geom_valid=1, .cm2=8.29,
        .max_isl_cm2=2.16, .ymax=0.95, .z_mm=28.72, .gauge_hz=40};
    sgauto_state_reset(&s);
    sgauto_compute_layer(&s, &cfg, &in);
    double win = s.win_deg;
    int min_deg = s.min_deg;
    assert(sgauto_snap_allowed(&s));
    sgauto_release_result(&s, 49.7, 1, 1);
    assert(!sgauto_snap_allowed(&s));
    sgauto_release_result(&s, 49.7, 0, 0);
    assert(s.recovery == 4);
    for (int i = 4; i > 0; i--) {
        in.preview = 1;
        sgauto_compute_layer(&s, &cfg, &in);
        assert(s.recovery == i);
        in.preview = 0;
        sgauto_compute_layer(&s, &cfg, &in);
        assert(sgauto_guard_start(&s, 60) == 49.7 && sgauto_guard_start(&s, 29) == 29);
        assert(s.rel_s2_ds < 136 && s.win_deg > win && s.min_deg > min_deg);
        if (i == 4) assert(s.rel_s2_ds == 50);
        sgauto_release_result(&s, 49.7, 0, 1);
        in.layer1++;
    }
    assert(sgauto_guard_start(&s, 53.7) == 53.7 && sgauto_snap_allowed(&s));
    sgauto_state_reset(&s);
    int bins[] = {6000,5500,4800,4300,4100,3900,3700,3500,3300,3000,2700,2400,2100};
    in.layer1 = 2;
    in.z_mm = 0.08;
    in.bot_layers = 4;
    sgauto_compute_layer(&s, &cfg, &in);
    double normal = s.dw_win;
    sgauto_update_viscosity(&s, 1, 0.08, 68, 26, 0, 6000, 3700, 17, bins, 13);
    in.layer1++;
    sgauto_compute_layer(&s, &cfg, &in);
    assert(s.dw_win > normal && s.dw_win <= 1.2 && !s.visc_n && !sgauto_snap_allowed(&s));
    sgauto_update_viscosity(&s, 1, 0.12, 68, 26, 0, 6000, 3700, 17, bins, 8);
    assert(s.slow_tail == 0);
    sgauto_update_viscosity(&s, 1, 0.12, 68, 26, 2, 6000, 3700, 17, bins, 13);
    assert(s.slow_tail == 0);
    in.layer1 = 30;
    in.z_mm = 1.2;
    sgauto_compute_layer(&s, &cfg, &in);
    assert(s.rel_s2_ds <= 90);
}

static void test_low_z_stefan_guard(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;
    int prev_t2 = 0;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_TOUGH;
    memset(&in, 0, sizeof in);
    in.bot_layers = 5;
    in.layer1 = 45;
    in.geom_valid = 1;
    in.cm2 = 2.5;
    in.peak_band_cm2 = 2.0;
    in.max_isl_cm2 = 0.1;
    in.isl_cnt = 15;
    in.gauge_hz = 40;
    in.peak_min = 320.0;

    /* 1. auto_mode_test: thin resin (visc=0.77), Z=1.6 mm, small supports, squish=3100 g */
    sgauto_state_reset(&st);
    st.raft_done = 1;
    st.raft_end_layer = 20;
    st.visc_n = 4;
    st.visc_idx = 0.77;
    st.last_squish_g = 3100.0;
    in.z_mm = 1.6;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.ret_s2_ds < 50);

    /* 2. DD_Pumpkin: viscous resin (visc=1.27), Z=1.8 mm, small supports, squish=3500 g */
    st.visc_idx = 1.27;
    st.last_squish_g = 3500.0;
    in.z_mm = 1.8;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.ret_s2_ds <= 36);

    /* 3. Smooth monotonic fade across Z = 4.0..5.0 mm (0.1 mm steps, no abrupt jump > 10 deg/s) */
    st.visc_idx = 0.77;
    st.last_squish_g = 3100.0;
    for (int i = 0; i <= 10; i++) {
        in.z_mm = 4.0 + 0.1 * (double)i;
        in.layer1 = 114 + i;
        sgauto_compute_layer(&st, &cfg, &in);
        if (i > 0) {
            assert(st.ret_s2_ds >= prev_t2);
            assert(st.ret_s2_ds - prev_t2 <= 10);
        }
        prev_t2 = st.ret_s2_ds;
    }

    /* 4. High Z (8.0 mm) with calm squish returns fast again (Fast: 128 deg/s) */
    st.visc_idx = 1.0;
    st.last_squish_g = 400.0;
    in.layer1 = 230;
    in.z_mm = 8.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.ret_s2_ds == 128);
}

static void test_geometry_aware_wait_and_clean_ret_ang(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_TOUGH;
    sgauto_state_reset(&st);
    st.raft_done = 1;
    st.visc_idx = 1.0;
    st.last_squish_g = 200.0;
    memset(&in, 0, sizeof in);
    in.bot_layers = 5;
    in.layer1 = 40;
    in.z_mm = 1.4;
    in.geom_valid = 1;
    in.cm2 = 2.0;
    in.peak_band_cm2 = 1.0;
    in.max_isl_cm2 = 0.1;
    in.isl_cnt = 20;
    in.peak_min = 350.0;
    in.gauge_hz = 40;

    /* 1. Pure supports post-raft: dw_grad relaxed on Fast (4.5 -> 11.95 g <= 30 g/s Band 3 ceiling) */
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_win == 0.4 && st.dw_min == 0.4);
    assert(st.dw_grad >= 11.9 && st.dw_grad <= 12.05);

    /* 2. Solid wall (>= 1.5 cm^2): full blooming-calibrated strictness (Fast 4.5..6.0 g) */
    in.cm2 = 20.0;
    in.max_isl_cm2 = 20.0;
    in.z_mm = 10.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.dw_grad == 6.0);
    assert(st.ret_ang_deg >= 30);

    /* 3. Clean body (Z >= 5 mm, squish < 400 g, small islands): ret_ang drops to 16 deg (18 deg Delicate) */
    in.cm2 = 1.5;
    in.max_isl_cm2 = 0.4;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.ret_ang_deg == 16);
    cfg.preset = SGAUTO_PRESET_DELICATE;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.ret_ang_deg == 18);
    assert(st.dw_grad >= 5.45 && st.dw_grad <= 5.55); /* Delicate 2.2x on pure supports = 5.50 g (<= 13.3 g/s) */

    /* 4. Raft remains untouched regardless of preset */
    sgauto_state_reset(&st);
    in.layer1 = 3;
    in.z_mm = 0.1;
    in.max_isl_cm2 = 0.1;
    cfg.preset = SGAUTO_PRESET_TOUGH;
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_RAFT) != 0);
    assert(st.dw_min == 2.0 && st.dw_max == 60.0);
}

static void test_reflow_min_deg_hinge_and_lcd(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;
    int m_small, m_front, m_rear, m_big;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_BALANCED;
    sgauto_state_reset(&st);
    st.raft_done = 1;
    st.raft_end_layer = 10;

    memset(&in, 0, sizeof in);
    in.layer1 = 60;
    in.bot_layers = 5;
    in.z_mm = 10.0;
    in.geom_valid = 1;
    in.gauge_hz = 40;

    /* Tiny support: stays near base 44 deg */
    in.cm2 = 1.0; in.max_isl_cm2 = 0.5; in.ymax = 0.5; in.max_isl_ymax = 0.5;
    sgauto_compute_layer(&st, &cfg, &in);
    m_small = st.min_deg;
    assert(m_small >= 44 && m_small <= 46);

    /* Medium island near front vs near rear hinge: rear needs more tilt */
    in.cm2 = 25.0; in.max_isl_cm2 = 25.0; in.ymax = 0.25; in.max_isl_ymax = 0.25;
    sgauto_compute_layer(&st, &cfg, &in);
    m_front = st.min_deg;
    in.ymax = 0.85; in.max_isl_ymax = 0.85;
    sgauto_compute_layer(&st, &cfg, &in);
    m_rear = st.min_deg;
    assert(m_front >= m_small);
    assert(m_rear >= m_front + 15);

    /* Large rear-hinge monolith rises smoothly above old 75 deg cap without a cliff */
    in.cm2 = 70.0;
    in.max_isl_cm2 = 70.0;
    sgauto_compute_layer(&st, &cfg, &in);
    m_big = st.min_deg;
    assert(m_big > 80 && m_big <= 130);
}

static void test_m5u_squish_scale(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;
    double sq_s = sgauto_sq_scale();

    if (SP_LCD_AREA_CM2 < 160.0)
        assert(sq_s > 0.62 && sq_s < 0.63);
    else
        assert(sq_s == 1.0);

    /* Snap-off guard scales with printer plate size (2300 g blocks M5U, allows S4U) */
    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.preset = SGAUTO_PRESET_TOUGH;
    sgauto_state_reset(&st);
    st.last_squish_g = 2300.0;
    if (SP_LCD_AREA_CM2 < 160.0)
        assert(sgauto_snap_allowed(&st) == 0);
    else
        assert(sgauto_snap_allowed(&st) == 1);

    /* Low-Z Return S2 guard throttles M5U already at 2000 g (above 1375 g) while S4U stays above 2200 g threshold */
    memset(&in, 0, sizeof in);
    in.layer1 = 35; in.bot_layers = 5; in.trans_layers = 6; in.z_mm = 2.0;
    in.geom_valid = 1; in.cm2 = 6.0; in.max_isl_cm2 = 0.2; in.isl_cnt = 10;
    in.ymax = 0.5; in.max_isl_ymax = 0.5; in.peak_min = 250.0;
    st.raft_done = 1;
    st.raft_end_layer = 15;
    st.last_squish_g = 2000.0;
    sgauto_compute_layer(&st, &cfg, &in);
    if (SP_LCD_AREA_CM2 < 160.0)
        assert(st.ret_s2_ds <= 55.0);
    else
        assert(st.ret_s2_ds >= 80.0);

    /* Viscosity squish gates (500 g Low-Z, 200 g Body) scale by sq_scale() on M5U */
    {
        const int body_wave[12] = {100, 150, 120, 80, 55, 38, 25, 16, 10, 6, 4, 2};
        sgauto_state_reset(&st);
        sgauto_update_viscosity(&st, 0, 15.0, 4.0, 2.0, 0, 150.0, 38.0, 1.0, body_wave, 12);
        if (SP_LCD_AREA_CM2 < 160.0)
            assert(st.visc_body_n == 1 && st.visc_n == 1);
        else
            assert(st.visc_body_n == 0 && st.visc_n == 0);
    }
}

static void test_v22_geometry_independent_viscosity(void)
{
    struct sgauto_state st_eco, st_hyp, st_shell;
    /* Real 12K calibration tower waveforms (50 um, Balanced):
     * Anycubic ECO (200-300 mPa.s) vs Phrozen Aqua Hyperfine (300-350 mPa.s) */
    const int eco_20[16] = {646, 992, 1382, 1171, 947, 808, 717, 647, 583, 540, 505, 472, 439, 410, 385, 360};
    const int eco_12[14] = {166, 419, 863, 579, 419, 320, 266, 227, 193, 167, 148, 132, 118, 105};
    const int eco_4x2[10] = {5, 25, 380, 98, 33, 12, 5, 3, 1, 0};
    const int hyp_20[16] = {705, 1008, 1412, 1170, 982, 863, 764, 697, 644, 593, 551, 519, 488, 460, 435, 410};
    const int hyp_12[14] = {237, 484, 931, 677, 485, 394, 334, 284, 252, 225, 200, 181, 164, 149};
    const int hyp_ledge[12] = {385, 198, 96, 57, 50, 43, 38, 34, 30, 27, 24, 21};
    /* Real hollow shell (DD_Pumpkin L500 median: max_isl=14.6 cm2, chord=7.3 mm) vs thick hollow Korok */
    const int pumpkin_hollow[12] = {161, 199, 467, 172, 85, 54, 34, 25, 18, 12, 8, 5};
    const int korok_thick[16] = {390, 815, 585, 386, 308, 255, 222, 185, 155, 134, 117, 102, 88, 76, 65, 55};
    double eco_v20, eco_v12, hyp_v20, hyp_v12;
    int i;

    /* 1. ECO 20 cm^2 -> 12 cm^2 -> 4x2 cm^2: stays Normal and within +-0.10 across step */
    sgauto_state_reset(&st_eco);
    for (i = 0; i < 12; i++)
        sgauto_update_viscosity_ex(&st_eco, 0, 7.0, 20.0, 20.0, 0, 1382.0, 650.0, 12.0, eco_20, 16, 44.7);
    eco_v20 = st_eco.visc_idx;
    assert(st_eco.visc_cls == SGAUTO_VISC_NORMAL && eco_v20 >= 0.85 && eco_v20 <= 1.15);

    for (i = 0; i < 12; i++)
        sgauto_update_viscosity_ex(&st_eco, 0, 11.0, 12.0, 12.0, 0, 863.0, 230.0, 4.9, eco_12, 14, 34.7);
    eco_v12 = st_eco.visc_idx;
    assert(eco_v12 - eco_v20 >= -0.10 && eco_v12 - eco_v20 <= 0.10);

    /* 4x2 cm^2 fast-drainage island must NOT falsely collapse learned viscosity to Thin (< 0.80) */
    for (i = 0; i < 12; i++)
        sgauto_update_viscosity_ex(&st_eco, 0, 15.0, 8.0, 2.0, 0, 380.0, 12.0, 1.0, eco_4x2, 10, 14.2);
    assert(st_eco.visc_idx == eco_v12 && st_eco.visc_cls == SGAUTO_VISC_NORMAL);

    /* 2. Hyperfine 20 cm^2 -> 12 cm^2 -> step-down ledge: consistently thicker than ECO, no ledge spike */
    sgauto_state_reset(&st_hyp);
    for (i = 0; i < 12; i++)
        sgauto_update_viscosity_ex(&st_hyp, 0, 7.0, 20.0, 20.0, 0, 1412.0, 700.0, 13.8, hyp_20, 16, 44.7);
    hyp_v20 = st_hyp.visc_idx;
    assert(hyp_v20 > eco_v20 + 0.05 && hyp_v20 <= 1.25);

    for (i = 0; i < 12; i++)
        sgauto_update_viscosity_ex(&st_hyp, 0, 11.0, 12.0, 12.0, 0, 931.0, 285.0, 6.1, hyp_12, 14, 34.7);
    hyp_v12 = st_hyp.visc_idx;
    assert(hyp_v12 - hyp_v20 >= -0.10 && hyp_v12 - hyp_v20 <= 0.10);
    assert(hyp_v12 > eco_v12 + 0.05);

    /* Immediate step-down ledge (L262) must be gated by d_eff envelope -> no false Viscous spike */
    sgauto_update_viscosity_ex(&st_hyp, 0, 13.1, 8.0, 2.0, 0, 384.0, 40.0, 2.8, hyp_ledge, 12, 14.2);
    assert(st_hyp.visc_idx == hyp_v12);

    /* 3. Hollow shell (large max_isl=14.6 cm^2, small chord=7.3 mm) stays Normal, while thick hollow detects Viscous */
    sgauto_state_reset(&st_shell);
    for (i = 0; i < 10; i++)
        sgauto_update_viscosity_ex(&st_shell, 0, 30.0, 17.6, 14.6, 1, 467.0, 34.0, 1.5, pumpkin_hollow, 12, 7.3);
    assert(st_shell.visc_cls == SGAUTO_VISC_NORMAL && st_shell.visc_idx >= 0.85 && st_shell.visc_idx <= 1.20);

    sgauto_state_reset(&st_shell);
    for (i = 0; i < 10; i++)
        sgauto_update_viscosity_ex(&st_shell, 0, 30.0, 25.6, 12.7, 1, 815.0, 222.0, 5.5, korok_thick, 16, 9.0);
    assert(st_shell.visc_cls >= SGAUTO_VISC_VISCOUS && st_shell.visc_idx >= 1.60);
}

static void test_lookahead_25d_prearm(void)
{
    struct sgauto_cfg cfg;
    struct sgauto_state st;
    struct sgauto_in in;
    int lim_base, lim_pre;

    sgauto_cfg_defaults(&cfg);
    cfg.on = 1;
    sgauto_state_reset(&st);
    memset(&in, 0, sizeof in);
    in.bot_layers = 5;
    in.trans_layers = 5;
    in.geom_valid = 1;
    in.peak_min = 350.0;
    in.gauge_hz = 40;

    /* 0. Bevel drop inside trans_layers (bot=5, trans=5, la_raft_exit=8 -> 9 <= 10) must NOT latch */
    in.layer1 = 7; in.z_mm = 0.35; in.cm2 = 25.0; in.max_isl_cm2 = 25.0; in.isl_cnt = 1;
    in.la_raft_exit = 8;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.la_raft_exit_1 == 0 && (st.flags & SGAUTO_F_RAFT) != 0);

    /* 1. Exact raft-exit via la_raft_exit: latched on layer 12, then window rotates to -1 on layer 14 */
    in.layer1 = 12; in.z_mm = 0.60; in.cm2 = 25.0; in.max_isl_cm2 = 25.0; in.isl_cnt = 1;
    in.la_raft_exit = 13;
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_RAFT) != 0 && !st.raft_done && st.la_raft_exit_1 == 14);

    in.layer1 = 14; in.z_mm = 0.70; in.cm2 = 1.2; in.max_isl_cm2 = 0.3; in.isl_cnt = 8;
    in.la_raft_exit = -1; /* simulates sglookahead.h forward-only window rotation */
    sgauto_compute_layer(&st, &cfg, &in);
    assert((st.flags & SGAUTO_F_RAFT) == 0 && st.raft_done == 1 && st.raft_end_layer == 13);

    /* 2. SGLA_F_NECK_AHEAD (bit 1) pre-arms SGAUTO_F_NECK_GUARD and derates lim_eff */
    in.layer1 = 40; in.z_mm = 2.0; in.cm2 = 8.0; in.max_isl_cm2 = 4.0; in.isl_cnt = 2;
    in.la_flags = 0u;
    sgauto_compute_layer(&st, &cfg, &in);
    lim_base = st.lim_eff;
    assert((st.flags & SGAUTO_F_NECK_GUARD) == 0);

    in.layer1 = 41; in.la_flags = 2u; /* SGLA_F_NECK_AHEAD */
    sgauto_compute_layer(&st, &cfg, &in);
    lim_pre = st.lim_eff;
    assert((st.flags & SGAUTO_F_NECK_GUARD) != 0 && st.f_neck <= 0.851 && lim_pre < lim_base);
}

int main(void)
{
    test_recovery_and_early_wait();
    test_wait_preview_and_profile();
    test_limit_geometry_scaling();
    test_auto_n_raft_detection();
    test_fep_lag_viscosity_hinge_and_overhang();
    test_idle_preview();
    test_viscous_low_z_and_raft_wait();
    test_squish_viscosity_index();
    test_physics_v2_support_neck_and_feedforward();
    test_gauge_rate_window_raft_ramp_and_fast_tail();
    test_v21_tail_and_smooth_thresholds();
    test_low_z_stefan_guard();
    test_geometry_aware_wait_and_clean_ret_ang();
    test_reflow_min_deg_hinge_and_lcd();
    test_m5u_squish_scale();
    test_v22_geometry_independent_viscosity();
    test_lookahead_25d_prearm();
    printf("sgautotest: all passed\n");
    return 0;
}
