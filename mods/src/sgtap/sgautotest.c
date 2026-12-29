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
    cfg.preset = SGAUTO_PRESET_BALANCED; /* 340 g/cm^2 */
    sgauto_cfg_clamp(&cfg);

    /* 1. Support forest (200 tiny tips, max_isl = 0.08 cm^2) clears natural ~1 kg peel without pinning to 10 deg/s */
    lim_sup = sgauto_limit_g(&cfg, 1, 2.3, 1.1, 0.08, 465.0, &eff);
    assert(eff >= 1.5 && eff <= 1.7);
    assert(lim_sup >= 1450 && lim_sup <= 1550);

    /* 2. Small body (4.6 cm^2, peak_band 2.7, pmin 470) gets ~1570 g on Balanced, ~2050 g on Tough */
    lim_mini = sgauto_limit_g(&cfg, 1, 4.6, 2.7, 1.9, 470.0, &eff);
    assert(lim_mini >= 1500 && lim_mini <= 1650);

    /* 3. Full plate arranged in 3 front-to-back rows (cm2 = 60, peak_band = 14) peels sequentially */
    cfg.preset = SGAUTO_PRESET_DELICATE; /* 220 g/cm^2 to test below 6000 g clamp */
    lim_3row = sgauto_limit_g(&cfg, 1, 60.0, 14.0, 3.0, 250.0, &eff);
    assert(eff >= 13.5 && eff <= 14.5);
    assert(lim_3row >= 3200 && lim_3row <= 3500);

    /* 4. Same 60 cm^2 arranged side-by-side in 1 wide Y row (peak_band = 30) gets higher limit */
    lim_1row = sgauto_limit_g(&cfg, 1, 60.0, 30.0, 3.0, 250.0, &eff);
    assert(lim_1row > lim_3row + 1500);
    assert(lim_1row <= 6000);

    /* 5. Huge solid monolith (35 cm^2 single island) scales sublinearly (A^0.75) to protect FEP */
    lim_mono = sgauto_limit_g(&cfg, 1, 50.0, 35.0, 35.0, 250.0, &eff);
    assert(lim_mono < lim_1row - 1000);
    assert(lim_mono >= 4500 && lim_mono <= 5000);

    /* 6. Missing RLE image falls back cleanly inside safe clamps */
    cfg.preset = SGAUTO_PRESET_BALANCED;
    lim_blind = sgauto_limit_g(&cfg, 0, 0.0, 0.0, 0.0, 250.0, &eff);
    assert(lim_blind >= 3000 && lim_blind <= 3300);

    /* 7. Delicate < Balanced < Tough monotonicity on medium layer (10 cm^2) */
    cfg.preset = SGAUTO_PRESET_DELICATE;
    int lim_del = sgauto_limit_g(&cfg, 1, 10.0, 8.0, 3.0, 250.0, &eff);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    int lim_bal = sgauto_limit_g(&cfg, 1, 10.0, 8.0, 3.0, 250.0, &eff);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    int lim_tgh = sgauto_limit_g(&cfg, 1, 10.0, 8.0, 3.0, 250.0, &eff);
    assert(lim_del < lim_bal && lim_bal < lim_tgh);

    /* 8. Custom stress override (280 g/cm^2) */
    cfg.stress_g = 280;
    sgauto_cfg_clamp(&cfg);
    assert(sgauto_stress_g(&cfg) == 280);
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
    assert(st.ret_ang_deg == 50);
    assert(st.dw_grad >= 2.4 * 2.2 - 0.1 && st.dw_grad <= 6.0);

    /* Thin support forest on Tough -> fast Return S2 (120 deg/s, 20 deg), 100 deg/s Release S1 & dw_grad capped <= 8.0 g */
    cfg.preset = SGAUTO_PRESET_TOUGH;
    in.cm2 = 2.3;
    in.peak_band_cm2 = 1.5;
    in.max_isl_cm2 = 0.1;
    in.new_area_cm2 = 0.0;
    in.suction_state = 0;
    in.nfloor_g = 8.0;
    sgauto_compute_layer(&st, &cfg, &in);
    assert(st.rel_s1_ds == 100);
    assert(st.ret_s2_ds == 120 && st.ret_ang_deg == 20);
    assert(st.dw_grad <= 8.0);

    /* Quality-safe area-scaled dw_grad: stays tight on <= 3 cm^2, gently rises on 9 cm^2, caps at 4.5 / 6.0 / 8.0 g */
    in.nfloor_g = 0.5;
    cfg.preset = SGAUTO_PRESET_DELICATE;
    in.cm2 = 2.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 2.8 && st.rel_s1_ds == 50);
    in.cm2 = 9.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad >= 3.9 && st.dw_grad <= 4.1);
    in.cm2 = 35.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 4.5);
    cfg.preset = SGAUTO_PRESET_BALANCED;
    in.cm2 = 2.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 3.5 && st.rel_s1_ds == 70);
    in.cm2 = 35.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 6.0);
    cfg.preset = SGAUTO_PRESET_TOUGH;
    in.cm2 = 2.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 4.5 && st.rel_s1_ds == 100);
    in.cm2 = 9.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad >= 5.6 && st.dw_grad <= 5.8);
    in.cm2 = 35.0; sgauto_compute_layer(&st, &cfg, &in); assert(st.dw_grad == 8.0);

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
    assert(st_tgh.dw_min == 0.5 && st_tgh.dw_win == 0.5 && st_tgh.dw_max == 30.0);
    assert(st_bal.ret_ang_deg == 50);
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

int main(void)
{
    test_wait_preview_and_profile();
    test_limit_geometry_scaling();
    test_auto_n_raft_detection();
    test_fep_lag_viscosity_hinge_and_overhang();
    test_idle_preview();
    printf("sgautotest: all passed\n");
    return 0;
}
