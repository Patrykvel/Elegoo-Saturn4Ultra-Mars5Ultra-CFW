/* Host unit tests for sgpeel.c (compile with: gcc -Wall -Wextra -Werror sgpeeltest.c -o /tmp/sgpeeltest && /tmp/sgpeeltest) */
#include <assert.h>
#include <stdio.h>
#include "sgpeel.c"

static void test_single_part_no_slowdown_and_rear_nopeel_guard(void)
{
    struct sp_cfg cfg;
    /* Single object stretching near rear hinge (zones == 1, ymax = 0.88):
     * with Geometry gate ON, real force peaks must NOT be delayed by geom_deg,
     * whereas below-floor small rear supports MUST wait past 20 deg / lever before nopeel! */
    struct sp_geom gm = {1, 14.0, 0.35, 0.88, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int vf = 0, st = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 10;
    cfg.vis_mode = 1; /* Geometry gate ON */
    sp_cfg_clamp(&cfg);

    /* Case A: Real peel peak (-600 g at 30 deg, rebounds at 36 deg) -> speeds up at 36 deg (NOT delayed to geom_deg ~86 deg!) */
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    assert(d.vfast_gate == 0.0);
    assert(d.gate_deg == 45.0);
    assert(d.nopeel_deg > 45.0);
    sp_det_feed(&d, &cfg, -600.0, 30.0);
    for (int i = 0; i < SP_DL_NRISE; i++)
        vf |= sp_det_feed(&d, &cfg, -300.0, 35.0 + i);
    assert((vf & 2) != 0 && d.peak_sep == 1);
    assert(d.vfast_deg <= 38.0);
    st = sp_det_angle(&d, &cfg, d.vfast_deg + 12.5);
    assert((st & 1) != 0 && d.trig_deg < 52.0);

    /* Case B: Tiny rear support below buoyancy floor (-60 g < 100 g): must NOT nopeel at 20 deg when gate is ON! */
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    assert((sp_det_feed(&d, &cfg, -60.0, 22.0) & 3) == 0);
    assert(!d.nopeel);
    assert((sp_det_feed(&d, &cfg, -60.0, d.nopeel_deg + 0.5) & 2) != 0);
    assert(d.nopeel == 1);

    /* Case C: Geometry gate switched OFF (vis_mode = 0) -> pure force mode, nopeel fires right at 20 deg */
    cfg.vis_mode = 0;
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    assert(d.nopeel_deg == 20.0);
    assert((sp_det_feed(&d, &cfg, -60.0, 20.5) & 2) != 0 && d.nopeel == 1);

    printf("PASS test_single_part_no_slowdown_and_rear_nopeel_guard: rear_np=%.1f vfast_deg=%.1f trig=%.1f\n",
           20.0 / sp_hinge_lever(&gm), 36.0, 48.5);
}

static void test_multipart_hinge_protection(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 6.0, 0.10, 0.90, 2, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int trig = 0, vfast_ok = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 10;
    cfg.vis_mode = 1; /* Geometry gate ON: engages full geom_deg because zones == 2 */
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    assert(d.geom_deg > 62.0 && d.geom_deg < 76.0);
    assert(d.gate_deg == d.geom_deg);
    assert(d.vfast_gate == d.geom_deg);

    /* Part 1 peels at 25 deg (-150 g), quiet plateau 35..70 deg, Part 2 peels at 88 deg (-220 g), flat after 96 deg */
    for (int deg = 0; deg <= 140; deg += 2) {
        double g = -40.0;
        int ev;
        if (deg < 25) g = -150.0 * (deg / 25.0);
        else if (deg < 33) g = -150.0 + 110.0 * ((deg - 25.0) / 8.0);
        else if (deg < 72) g = -40.0;
        else if (deg < 88) g = -40.0 - 180.0 * ((deg - 72.0) / 16.0);
        else if (deg < 96) g = -220.0 + 170.0 * ((deg - 88.0) / 8.0);
        else g = -50.0;
        ev = sp_det_feed(&d, &cfg, g, (double)deg);
        if (ev & 2) {
            assert(deg >= d.vfast_gate);
            vfast_ok = 1;
        }
        if (ev & 1) {
            trig = 1;
            break;
        }
    }
    assert(vfast_ok == 1);
    assert(trig == 1);
    assert(d.trig_deg >= d.gate_deg);
    printf("PASS test_multipart_hinge_protection: geom=%.1f gate=%.1f trig=%.1f\n",
           d.geom_deg, d.gate_deg, d.trig_deg);
}

static void test_invalid_image_fallback(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {0, 0.0, 0.0, 0.0, 0, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.base_layers = 10;
    cfg.vis_mode = 1;
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    assert(d.geom_deg >= 120.0);
    assert(d.gate_deg >= 120.0);
    assert(d.vfast_gate >= 120.0);
    printf("PASS test_invalid_image_fallback: geom=%.1f gate=%.1f\n", d.geom_deg, d.gate_deg);
}

static void test_suction_plateau_blocked(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 8.0, 0.20, 0.45, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int trig = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.base_layers = 10;
    cfg.vis_mode = 1;
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);

    for (int deg = 0; deg <= 140; deg += 2) {
        double g;
        if (deg < 40) g = -300.0 * (deg / 40.0);
        else if (deg < 90) g = -300.0;
        else if (deg < 96) g = -300.0 + 270.0 * ((deg - 90.0) / 6.0);
        else g = -30.0;
        if (sp_det_feed(&d, &cfg, g, (double)deg) & 1) {
            trig = 1;
            break;
        }
    }
    assert(trig == 1);
    assert(d.trig_deg >= 106.0 && d.trig_deg <= 114.0);
    printf("PASS test_suction_plateau_blocked: geom=%.1f gate=%.1f trig=%.1f\n",
           d.geom_deg, d.gate_deg, d.trig_deg);
}

static void test_full_stroke_base_layers(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 1.0, 0.05, 0.15, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int trig = 0, vf = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 0;
    cfg.base_layers = 30;
    sp_cfg_clamp(&cfg);
    assert(cfg.base_deg == 140);

    /* Base layer 3 <= 30: vfast STILL fires on separation, but Dynamic Tilt early-stop NEVER shortens (< 140 deg) */
    sp_det_start(&d, &cfg, &gm, 3, 0.0, 1.0);
    assert(d.full_stroke == 1 && d.gate_deg == 140.0);
    for (int deg = 0; deg <= 140; deg += 2) {
        int ev = sp_det_feed(&d, &cfg, -20.0, (double)deg);
        vf |= (ev & 2);
        trig |= (ev & 1);
    }
    assert(vf != 0 && trig == 0);

    /* Base layers = 0: shortens right from layer 1 */
    cfg.base_layers = 0;
    sp_det_start(&d, &cfg, &gm, 1, 0.0, 1.0);
    assert(d.full_stroke == 0 && d.gate_deg == 45.0);
    for (int deg = 0; deg <= 140; deg += 2) {
        if (sp_det_feed(&d, &cfg, -20.0, (double)deg) & 1) {
            trig = 1;
            break;
        }
    }
    assert(trig == 1 && d.trig_deg >= 45.0 && d.trig_deg <= 48.0);
    printf("PASS test_full_stroke_base_layers: L3 full 140, bl=0 L1 trig=%.1f\n", d.trig_deg);
}

static void test_16k_5hz_sparse_samples(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 2.0, 0.05, 0.25, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int trig = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.base_layers = 10;
    cfg.vis_mode = 1;
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);

    for (int deg = 0; deg <= 140; deg += 14) {
        double g = (deg == 14) ? -140.0 : (deg == 28 ? -55.0 : -50.0);
        if (sp_det_feed(&d, &cfg, g, (double)deg) & 1) {
            trig = 1;
            break;
        }
    }
    assert(trig == 1 && d.trig_deg >= d.gate_deg && d.trig_deg <= 90.0);
    printf("PASS test_16k_5hz_sparse_samples: gate=%.1f trig=%.1f\n", d.gate_deg, d.trig_deg);
}

static void test_large_flat_rebound_guard(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 16.4, 0.25, 0.72, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 1;
    cfg.min_deg = 40;   /* default gate is 45 since v1.20; this test checks the vfast_deg + win_deg stop rule */
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 35, 0.0, 1.0);
    assert(d.vfast_gate == 0.0);

    assert((sp_det_feed(&d, &cfg, -10000.0, 20.0) & 3) == 0);
    assert((sp_det_feed(&d, &cfg, -9950.0, 21.0) & 3) == 0);
    assert((sp_det_feed(&d, &cfg, -9900.0, 22.0) & 3) == 0);
    assert((sp_det_feed(&d, &cfg, -9850.0, 23.0) & 3) == 0);
    assert((sp_det_feed(&d, &cfg, -9800.0, 24.0) & 3) == 0);
    assert((sp_det_feed(&d, &cfg, -7000.0, 30.0) & 3) == 0);
    int vf = 0;
    for (int i = 0; i < SP_DL_NRISE; i++)
        vf |= sp_det_feed(&d, &cfg, -6400.0, 32.0 + 0.2 * i);
    assert((vf & 2) != 0);
    assert(sp_rebound_pct(&d) >= 35.9 && sp_rebound_pct(&d) <= 36.1);
    assert((sp_det_angle(&d, &cfg, d.vfast_deg + 11.0) & 1) == 0);
    assert((sp_det_angle(&d, &cfg, d.vfast_deg + 12.1) & 1) != 0);
    printf("PASS test_large_flat_rebound_guard: vfast_deg=%.1f trig_deg=%.1f\n", d.vfast_deg, d.trig_deg);
}

static void test_calibrated_plate_weight_peakmin(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 2.0, 0.20, 0.40, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    double pm_def, pm_m5u, pm_12k;

    pm_def = sp_peakmin_from_plate(0.0);
    pm_m5u = sp_peakmin_from_plate(650.0);
    pm_12k = sp_peakmin_from_plate(1300.0);
    assert(pm_def == SP_DL_PEAKMIN);
    assert(pm_m5u > 170.0 && pm_m5u < 180.0);
    assert(pm_12k > 348.0 && pm_12k < 355.0);
    assert(sp_peakmin_from_plate(100.0) == 80.0);
    assert(sp_peakmin_from_plate(4500.0) == 800.0);

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 0;
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 40, 0.0, 1.0);
    d.peak_min = pm_12k;
    sp_det_feed(&d, &cfg, -310.0, 12.0);
    sp_det_feed(&d, &cfg, -200.0, 16.0);
    assert(!d.peak_sep);
    assert((sp_det_feed(&d, &cfg, -190.0, 21.0) & 2) != 0);
    assert(d.nopeel && !d.peak_sep);

    sp_det_start(&d, &cfg, &gm, 40, 0.0, 1.0);
    d.peak_min = pm_m5u;
    sp_det_feed(&d, &cfg, -220.0, 12.0);
    for (int i = 0; i < SP_DL_NRISE; i++)
        sp_det_feed(&d, &cfg, -130.0, 15.0 + i);
    assert(d.peak_sep && !d.nopeel);
    printf("PASS test_calibrated_plate_weight_peakmin: m5u=%.1fg 12k=%.1fg\n", pm_m5u, pm_12k);
}

static void test_buoyancy_drain_release(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 0.25, 0.50, 0.62, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int trig = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 0;
    cfg.base_layers = 15;
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 94, 0.0, 1.0);
    d.peak_min = 321.3;

    /* Submerged build plate: -470 g at 12 deg (above peak_min 321.3 g), then slow drain
     * recovering ~20% (not 35%) over 15..50 deg -> should confirm peak_sep around 32 deg & stop at ~45 deg */
    for (int deg = 2; deg <= 140; deg += 2) {
        double g = (deg <= 12) ? -470.0 * (deg / 12.0)
                               : -470.0 + 95.0 * ((deg - 12.0) / 20.0);
        if (g > -360.0) g = -360.0; /* stays below 35% rebound (-305 g) */
        if (sp_det_feed(&d, &cfg, g, (double)deg) & 1) {
            trig = 1;
            break;
        }
    }
    assert(trig == 1 && d.peak_sep && !d.nopeel);
    assert(d.vfast_deg >= 32.0 && d.vfast_deg <= 42.0);
    assert(d.trig_deg >= 45.0 && d.trig_deg <= 55.0);
    assert(sp_peakmin_with_buoy(321.3, 0.0) == 321.3);
    assert(sp_peakmin_with_buoy(321.3, -50.0) == 321.3);
    assert(sp_peakmin_with_buoy(321.3, 195.0) > 516.0 && sp_peakmin_with_buoy(321.3, 195.0) < 516.5);
    assert(sp_peakmin_with_buoy(321.3, 500.0) < 562.5);
    printf("PASS test_buoyancy_drain_release: vfast_deg=%.1f trig_deg=%.1f\n", d.vfast_deg, d.trig_deg);
}

static void test_multipart_island_nopeel_relaxed(void)
{
    struct sp_cfg cfg;
    /* Multi-part thin-support layer (zones=2, mono=0.03 < 0.15, auto_slow=0), matching L208 of calibration log */
    struct sp_geom gm = {1, 1.39, 0.20, 0.65, 2, 2.5, 0.03, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int trig = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 1;
    cfg.base_layers = 15;
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 208, 0.0, 1.0);
    d.peak_min = 321.3;

    /* Both vfast_gate and nopeel_deg relax to 0.75 * geom_deg (~34 deg), while gate_deg keeps full geom_deg (~45 deg) */
    assert(d.vfast_gate < d.geom_deg * 0.80);
    assert(d.nopeel_deg == d.vfast_gate);
    assert(d.gate_deg >= d.geom_deg);

    /* Below-floor nopeel force (-225 g < 321.3 g) should trigger nopeel around ~34 deg and stop ~46-48 deg, NOT 60 deg */
    for (int deg = 2; deg <= 140; deg += 2) {
        double g = (deg <= 12) ? -225.0 * (deg / 12.0) : -120.0;
        if (sp_det_feed(&d, &cfg, g, (double)deg) & 1) {
            trig = 1;
            break;
        }
    }
    assert(trig == 1 && d.nopeel && !d.peak_sep);
    assert(d.vfast_deg >= 32.0 && d.vfast_deg <= 38.0);
    assert(d.trig_deg >= d.gate_deg && d.trig_deg <= 50.0);

    /* With auto_slow=1 (solid jump), full geom_deg protection stays enforced on both vfast_gate and nopeel_deg */
    gm.auto_slow = 1;
    sp_det_start(&d, &cfg, &gm, 208, 0.0, 1.0);
    assert(d.vfast_gate == d.geom_deg);
    assert(d.nopeel_deg >= d.geom_deg);
    printf("PASS test_multipart_island_nopeel_relaxed: geom=%.1f np=%.1f trig=%.1f\n",
           d.geom_deg, d.vfast_gate, d.trig_deg);
}

static void test_sec_pull_debounce_and_followthrough(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 8.0, 0.10, 0.70, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 10;
    cfg.vis_mode = 0; /* pure force mode so vfast fires on first peel */
    sp_cfg_clamp(&cfg);

    /* Case A: First peel at 22 deg (-300 g), rebounds at 26..30 deg -> vfast_fired=1 at ~29 deg.
     * Then second peel at 36 deg pulls deeper (-600 g < -300 - 150 = -450 g).
     * A single noisy rebounded sample at 50 deg must NOT release sec_pull; only nrise consecutive
     * samples release it AND shift vfast_deg so follow-through (win_deg=12) still applies! */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.nrise = 4;
    sp_det_feed(&d, &cfg, -300.0, 22.0);
    for (int i = 0; i < 4; i++)
        sp_det_feed(&d, &cfg, -150.0, 26.0 + i);
    assert(d.vfast_fired == 1 && !d.triggered && d.vfast_deg <= 30.0);

    /* Deeper secondary pull at 36 deg */
    assert((sp_det_feed(&d, &cfg, -600.0, 36.0) & 1) == 0);
    /* Single noisy rebound at 50 deg (past original stop_target 45 deg) must NOT brake */
    assert((sp_det_feed(&d, &cfg, -300.0, 50.0) & 1) == 0);
    assert(!d.triggered);
    /* Pulls back down -> reb_hold resets */
    assert((sp_det_feed(&d, &cfg, -550.0, 52.0) & 1) == 0);
    /* Genuine secondary separation: 4 consecutive rebounded samples at 55..58 deg */
    for (int i = 0; i < 4; i++)
        assert((sp_det_feed(&d, &cfg, -300.0, 55.0 + i) & 1) == 0);
    assert(!d.triggered && d.vfast_deg >= 57.5);
    /* Must wait full win_deg (12 deg) past 58 deg before braking */
    assert((sp_det_angle(&d, &cfg, 68.0) & 1) == 0);
    assert((sp_det_angle(&d, &cfg, 70.5) & 1) != 0 && d.triggered == 1);

    /* Case B: Sub-pmin ripple after nopeel (-50 g -> -220 g when pmin=350 g) must NOT deadlock sec_pull */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.peak_min = 350.0;
    d.nrise = 4;
    assert((sp_det_feed(&d, &cfg, -50.0, 22.0) & 2) != 0 && d.nopeel == 1);
    assert((sp_det_feed(&d, &cfg, -220.0, 35.0) & 1) == 0);
    assert((sp_det_angle(&d, &cfg, 46.0) & 1) != 0 && d.triggered == 1);

    /* Case C: Stop margin consistency (134..136 deg must NOT set triggered=1) */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.nrise = 2;
    sp_det_feed(&d, &cfg, -500.0, 120.0);
    sp_det_feed(&d, &cfg, -200.0, 122.0);
    sp_det_feed(&d, &cfg, -200.0, 123.0); /* vfast_deg=123 -> stop_target=135 >= 134 */
    assert(d.vfast_fired == 1);
    assert((sp_det_angle(&d, &cfg, 135.5) & 1) == 0 && !d.triggered);

    printf("PASS test_sec_pull_debounce_and_followthrough: trig=%.1f\n", d.trig_deg);
}

static void test_vfast_drag_spike_isolated_from_dl_peak(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 7.2, 0.25, 0.65, 1, 33.0, 1.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 15;
    cfg.grad_g = 30.0;
    sp_cfg_clamp(&cfg);

    /* Case A: Real peel (-1900 g at 10 deg), rebounds at 18..19 deg -> vfast accelerates (vfast_boosted=1).
     * Subsequent hydrodynamic drag spike (-3186 g at 30 deg) must NOT inflate sp_det_dl_peak_g(). */
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    d.peak_min = 321.3;
    d.nrise = 4;
    sp_det_feed(&d, &cfg, -1900.0, 10.0);
    int ev = 0;
    for (int i = 0; i < 4; i++)
        ev |= sp_det_feed(&d, &cfg, -1200.0, 17.5 + 0.4 * i);
    assert((ev & 2) != 0 && d.vfast_fired == 1);
    d.vfast_boosted = 1;
    sp_det_feed(&d, &cfg, -3186.0, 30.2);
    assert(sp_det_dl_peak_g(&d) > 1899.0 && sp_det_dl_peak_g(&d) < 1901.0);

    /* Case B: Without vfast_boosted (already at full speed), deeper secondary peel DOES update DL peak */
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    d.peak_min = 321.3;
    d.nrise = 4;
    sp_det_feed(&d, &cfg, -1200.0, 10.0);
    for (int i = 0; i < 4; i++)
        sp_det_feed(&d, &cfg, -700.0, 18.0 + 0.4 * i);
    sp_det_feed(&d, &cfg, -2400.0, 28.0);
    assert(sp_det_dl_peak_g(&d) > 2399.0 && sp_det_dl_peak_g(&d) < 2401.0);
    printf("PASS test_vfast_drag_spike_isolated_from_dl_peak\n");
}

static void test_snap_respects_sec_pull_and_freezes_rebound(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 7.2, 0.25, 0.65, 1, 33.0, 1.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 15;
    cfg.grad_g = 30.0;
    cfg.snap = 1;
    sp_cfg_clamp(&cfg);

    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    d.peak_min = 321.3;
    d.nrise = 4;
    sp_det_feed(&d, &cfg, -1760.0, 9.7);
    for (int i = 0; i < 4; i++)
        sp_det_feed(&d, &cfg, -1100.0, 17.5 + 0.4 * i);
    assert(d.vfast_fired == 1 && !sp_det_sec_pull(&d));

    /* Active secondary pull sets sp_det_sec_pull() = 1 (sgtilt.c suppresses snap while true) */
    sp_det_feed(&d, &cfg, -2200.0, 31.0);
    assert(sp_det_sec_pull(&d) == 1);

    /* Secondary peel rebounds cleanly -> sec_pull clears, then snap marks & freezes pre-snap rebound */
    for (int i = 0; i < 4; i++)
        sp_det_feed(&d, &cfg, -1200.0, 34.0 + 0.4 * i);
    assert(sp_det_sec_pull(&d) == 0);
    double pre_reb = sp_rebound_pct(&d);
    assert(pre_reb > 45.0 && pre_reb < 46.0);
    sp_det_mark_snap(&d);
    /* Huge snap viscous drag spike (-3500 g) must NOT turn rebound negative or inflate DL peak */
    sp_det_feed(&d, &cfg, -3500.0, 40.0);
    assert(sp_rebound_pct(&d) == pre_reb);
    assert(sp_det_dl_peak_g(&d) < 2205.0);
    printf("PASS test_snap_respects_sec_pull_and_freezes_rebound: reb=%.1f%%\n", sp_rebound_pct(&d));
}

static void test_multipart_no_double_follow_padding(void)
{
    struct sp_cfg cfg;
    /* 2-zone layer matching efc_cal_10mm (geom_deg ~ 57.7 deg) */
    struct sp_geom gm = {1, 6.0, 0.15, 0.72, 2, 10.0, 0.44, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int trig = 0;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 15;
    cfg.win_deg = 12.0;
    cfg.vis_mode = 1;
    sp_cfg_clamp(&cfg);

    /* Case A: Early peel at 14 deg, confirmed at ~22 deg -> vfast waits for geom_deg,
     * and stop fires right at geom_deg (NOT geom_deg + 12 deg!) */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.nrise = 4;
    assert(d.geom_deg > 50.0 && d.geom_deg < 66.0);
    sp_det_feed(&d, &cfg, -1800.0, 14.0);
    for (int i = 0; i < 4; i++)
        sp_det_feed(&d, &cfg, -800.0, 19.0 + i);
    assert(d.peak_sep == 1 && d.sep_deg <= 23.0 && !d.vfast_fired);
    assert(sp_det_stop_target(&d, &cfg) == d.gate_deg);
    int ev = sp_det_angle(&d, &cfg, d.geom_deg + 0.2);
    assert((ev & 3) == 3 && d.trig_deg <= d.geom_deg + 0.5);

    /* Case B: Late rear peel at 55 deg, confirmed at 62 deg -> still waits full win_deg (74 deg) */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.nrise = 4;
    sp_det_feed(&d, &cfg, -1800.0, 55.0);
    for (int i = 0; i < 4; i++)
        sp_det_feed(&d, &cfg, -800.0, 59.0 + i);
    assert(d.peak_sep == 1 && d.sep_deg >= 61.5);
    assert((sp_det_angle(&d, &cfg, 72.0) & 1) == 0);
    trig = (sp_det_angle(&d, &cfg, 74.5) & 1) != 0;
    assert(trig == 1 && d.trig_deg >= 74.0);
    printf("PASS test_multipart_no_double_follow_padding: geom=%.1f late_trig=%.1f\n",
           d.geom_deg, d.trig_deg);
}

static void test_rebound_loss_holds_braking(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 4.47, 0.40, 0.60, 1, 20.2, 1.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 15;
    cfg.win_deg = 12.0;
    cfg.grad_g = 30.0;
    sp_cfg_clamp(&cfg);

    /* Case A (real L16 log): Early peel dip at 20..28 deg (-6300 g -> brief 30% rebound at 28.7 deg),
     * then force pulls back to -6371 g (only 71 g deeper, <150 g sec_pull margin, 0% rebound!)
     * while passing gate_deg (45..52 deg). Must NOT brake until real rebound holds for nrise + win_deg! */
    sp_det_start(&d, &cfg, &gm, 16, 0.0, 1.0);
    d.peak_min = 562.3;
    d.nrise = 4;
    sp_det_feed(&d, &cfg, -6300.0, 22.0);
    for (int i = 0; i < 4; i++)
        sp_det_feed(&d, &cfg, -4200.0, 27.5 + 0.4 * i);
    assert(d.peak_sep == 1 && d.vfast_fired == 1 && !d.triggered);

    /* Force pulls back down (only 71 g deeper than sep_min_g, rebound = 0%) */
    assert((sp_det_feed(&d, &cfg, -6371.0, 39.0) & 1) == 0);
    assert(d.reb_lost == 1 && sp_det_sec_pull(&d) == 1);
    /* Passing gate_deg (45..55 deg) while still pulling (reb = 24% < 30%) must NOT brake */
    assert((sp_det_feed(&d, &cfg, -4840.0, 48.0) & 1) == 0 && !d.triggered);
    assert((sp_det_angle(&d, &cfg, 54.6) & 1) == 0 && !d.triggered);

    /* Genuine detachment at 56..58 deg (4 consecutive samples >= 30% rebound) clears reb_lost
     * and shifts sep_deg so braking still waits full win_deg (12 deg -> ~70 deg). */
    for (int i = 0; i < 4; i++)
        assert((sp_det_feed(&d, &cfg, -2500.0, 56.0 + 0.5 * i) & 1) == 0);
    assert(d.reb_lost == 0 && sp_det_sec_pull(&d) == 0 && d.sep_deg >= 57.4);
    assert((sp_det_angle(&d, &cfg, 67.0) & 1) == 0 && !d.triggered);
    assert((sp_det_angle(&d, &cfg, 70.0) & 1) != 0 && d.triggered == 1);
    printf("PASS test_rebound_loss_holds_braking: sep=%.1f trig=%.1f\n", d.sep_deg, d.trig_deg);
}

static void test_island_metrics_suction_and_lever(void)
{
    struct sp_cfg cfg;
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 1;
    cfg.base_layers = 15;
    sp_cfg_clamp(&cfg);

    /* 1. 30 supports totaling 10 cm^2 vs 1 solid 10 cm^2 monolith at same ymax=0.70 */
    struct sp_geom sup30 = {1, 10.0, 0.20, 0.70, 2, 4.0, 0.11, 0, 0.33, 30, 0.70, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_geom mono1 = {1, 10.0, 0.20, 0.70, 1, 30.0, 1.0, 0, 10.0, 1, 0.70, 0.0, 0.0, 0.0, 0, 0, 0};
    double g_sup = sp_geom_angle(&sup30);
    double g_mono = sp_geom_angle(&mono1);
    assert(g_sup + 6.0 < g_mono);

    /* 2. Front 40 cm^2 monolith (max_isl_ymax=0.40) + tiny 0.2 cm^2 rear support (ymax=0.90)
     *    saves substantial angle vs 40 cm^2 at rear, while 20+18 cm^2 dual monolith stays protected! */
    struct sp_geom front_tiny = {1, 40.2, 0.10, 0.90, 2, 50.0, 1.0, 0, 40.0, 2, 0.40, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_geom rear_big   = {1, 40.2, 0.10, 0.90, 2, 50.0, 1.0, 0, 40.0, 2, 0.90, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_geom dual_big   = {1, 38.0, 0.10, 0.90, 2, 40.0, 1.0, 0, 20.0, 2, 0.40, 0.0, 0.0, 0.0, 0, 0, 0};
    double g_ft = sp_geom_angle(&front_tiny);
    double g_rb = sp_geom_angle(&rear_big);
    double g_db = sp_geom_angle(&dual_big);
    assert(g_ft + 25.0 < g_rb);
    assert(g_db > g_ft + 15.0);

    /* 2b. Identical front/rear copies + supports: smooth transition (< 1.8 deg) when max_isl_ymax flips */
    struct sp_geom eq_front = {1, 6.50, 0.02, 0.99, 2, 8.0, 0.35, 0, 2.55, 18, 0.16, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_geom eq_rear  = {1, 6.50, 0.02, 0.99, 2, 8.0, 0.35, 0, 2.55, 18, 0.99, 0.0, 0.0, 0.0, 0, 0, 0};
    double d_eq = sp_geom_angle(&eq_rear) - sp_geom_angle(&eq_front);
    assert(d_eq >= 0.0 && d_eq < 1.8);

    /* 3. Staggered multi-part in a single occupied Y-band (zones==1, isl==2, span>=0.25):
     *    must engage full multi-part vfast_gate & gate_deg! */
    struct sp_geom stag = {1, 10.0, 0.15, 0.85, 1, 15.0, 0.70, 0, 5.5, 2, 0.45, 0.0, 0.0, 0.0, 0, 0, 0};
    sp_det_start(&d, &cfg, &stag, 30, 0.0, 1.0);
    assert(d.vfast_gate == d.geom_deg && d.gate_deg >= d.geom_deg);

    /* 4. Solid 3 cm^2 island hidden inside support forest (mono=0.10 < 0.15):
     *    must NOT relax vfast_gate to 0.75 * geom_deg! */
    struct sp_geom mixed = {1, 6.0, 0.15, 0.80, 2, 3.8, 0.10, 0, 3.0, 35, 0.75, 0.0, 0.0, 0.0, 0, 0, 0};
    sp_det_start(&d, &cfg, &mixed, 30, 0.0, 1.0);
    assert(d.vfast_gate == d.geom_deg);

    printf("PASS test_island_metrics_suction_and_lever: sup30=%.1f mono1=%.1f ft=%.1f dual=%.1f rb=%.1f\n",
           g_sup, g_mono, g_ft, g_db, g_rb);
}

static void test_hybrid_suction_cup_classifier_and_gate(void)
{
    struct sp_suc s;
    int st;
    sp_suc_reset(&s);

    /* Zone 1: solid base layers L35..L45 (7.0 cm^2, peak 1400 g -> ~200 g/cm^2 baseline) */
    for (int l = 35; l <= 45; l++) {
        st = sp_suc_update(&s, l, 30, 7.0, 7.0, 0.0, 0.0, 1400.0, 350.0, 600.0, 1.5, 1.5, 0);
        assert(st == 0);
    }
    assert(s.ema_n >= 10 && s.ema_stress > 195.0 && s.ema_stress < 205.0);

    /* Zone 2: vented hollow cup (solid 2.2 cm^2, cav 4.9 cm^2, fast 70 deg/s peel -> 633 g/cm^2
     * ABOVE 1.65*ema_stress=330, BUT tiny squish 48 g = 22 g/cm^2 and fast wait 0.97 s -> vented veto!) */
    for (int l = 46; l <= 55; l++) {
        st = sp_suc_update(&s, l, 30, 2.2, 2.2, 4.9, 4.9, 1400.0, 350.0, 48.0, 0.97, 1.5, 0);
        assert(st == 1); /* vented veto prevents false alarm even when peel_stress = 636 g/cm^2! */
    }

    /* Zone 3: true unvented suction cup (solid 2.2 cm^2, cav 4.9 cm^2, peak 1400 g -> 636 g/cm^2!) */
    st = sp_suc_update(&s, 56, 30, 2.2, 2.2, 4.9, 4.9, 1400.0, 350.0, 900.0, 4.5, 1.5, 0);
    assert(st == 1); /* 1st hit: hysteresis waits for 2nd layer */
    st = sp_suc_update(&s, 57, 30, 2.2, 2.2, 4.9, 4.9, 1450.0, 350.0, 950.0, 5.0, 1.5, 0);
    assert(st == 2); /* 2nd consecutive hit: confirmed suction cup! */
    /* Even if Auto-Slow lowers peak_g to 500 g (normal peel stress), hydraulic squish (900 g / 2.2 = 409 g/cm^2, 5.0 s) keeps suction == 2! */
    for (int l = 58; l <= 61; l++) {
        st = sp_suc_update(&s, l, 30, 2.2, 2.2, 4.9, 4.9, 500.0, 350.0, 900.0, 5.0, 5.0, 0);
        assert(st == 2);
    }

    /* Zone 4: C-slot opens cavity -> immediate clear to 0 */
    st = sp_suc_update(&s, 62, 30, 2.1, 2.1, 0.0, 0.0, 420.0, 350.0, 180.0, 1.4, 1.5, 0);
    assert(st == 0);

    /* Geometry Gate extends stop angle ONLY when suction_state == 2 && suction_protect == 1 */
    struct sp_geom g_vent = {1, 2.2, 0.35, 0.65, 1, 5.0, 0.20, 0, 2.2, 1, 0.65, 4.9, 4.9, 0.60, 1, 1, 1};
    struct sp_geom g_suc  = {1, 2.2, 0.35, 0.65, 1, 5.0, 0.20, 0, 2.2, 1, 0.65, 4.9, 4.9, 0.60, 1, 2, 1};
    struct sp_geom g_off  = {1, 2.2, 0.35, 0.65, 1, 5.0, 0.20, 0, 2.2, 1, 0.65, 4.9, 4.9, 0.60, 1, 2, 0};
    double av = sp_geom_angle(&g_vent);
    double as = sp_geom_angle(&g_suc);
    double ao = sp_geom_angle(&g_off);
    assert(as > av + 3.0);
    assert(ao == av);

    printf("PASS test_hybrid_suction_cup_classifier_and_gate: vented=%.1f deg suction=%.1f deg\n", av, as);
}

static void test_dead_sensor_no_early_stop(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 6.0, 0.20, 0.50, 1, 20.0, 0.80, 0, 6.0, 1, 0.50, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 15;
    cfg.vis_mode = 0; /* worst case: geometry gate OFF */
    sp_cfg_clamp(&cfg);

    /* Case A: Zero samples received during the entire release (completely dead gauge) */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    for (double deg = 5.0; deg <= 135.0; deg += 5.0) {
        int ev = sp_det_angle(&d, &cfg, deg);
        assert(ev == 0 && !d.nopeel && !d.vfast_fired && !d.triggered);
    }

    /* Case B: One stray sample at 4 deg, then sensor dies before npdeg (20 deg) */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    assert(sp_det_feed(&d, &cfg, -10.0, 4.0) == 0);
    for (double deg = 10.0; deg <= 135.0; deg += 5.0) {
        int ev = sp_det_angle(&d, &cfg, deg);
        assert(ev == 0 && !d.nopeel && !d.vfast_fired && !d.triggered);
    }

    printf("PASS test_dead_sensor_no_early_stop: zero-sample & mid-drop fail safe to 140 deg\n");
}

int main(void)
{
    test_single_part_no_slowdown_and_rear_nopeel_guard();
    test_multipart_hinge_protection();
    test_invalid_image_fallback();
    test_suction_plateau_blocked();
    test_full_stroke_base_layers();
    test_16k_5hz_sparse_samples();
    test_large_flat_rebound_guard();
    test_calibrated_plate_weight_peakmin();
    test_buoyancy_drain_release();
    test_multipart_island_nopeel_relaxed();
    test_sec_pull_debounce_and_followthrough();
    test_vfast_drag_spike_isolated_from_dl_peak();
    test_snap_respects_sec_pull_and_freezes_rebound();
    test_multipart_no_double_follow_padding();
    test_rebound_loss_holds_braking();
    test_island_metrics_suction_and_lever();
    test_hybrid_suction_cup_classifier_and_gate();
    test_dead_sensor_no_early_stop();
    printf("ALL SMART PEEL UNIT TESTS PASSED!\n");
    return 0;
}
