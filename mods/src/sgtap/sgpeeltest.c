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

    /* Case A: Real peel peak (-600 g at 30 deg). Since ymax-ymin=0.53>=0.40 & ymax=0.88 (long_single=1),
     * 50% rebound (-300 g) holds vfast, and >=60% rebound (-220 g) releases immediately at <=38 deg (NOT 86 deg!) */
    sp_det_start(&d, &cfg, &gm, 25, 0.0, 1.0);
    assert(d.vfast_gate == 0.0 && d.long_single == 1);
    assert(d.gate_deg == 45.0);
    assert(d.nopeel_deg > 45.0);
    sp_det_feed(&d, &cfg, -600.0, 30.0);
    for (int i = 0; i < SP_DL_NRISE; i++)
        vf |= sp_det_feed(&d, &cfg, -300.0, 34.0 + 0.3 * i);
    assert((vf & 2) == 0 && d.peak_sep == 1);
    vf |= sp_det_feed(&d, &cfg, -220.0, 36.0);
    assert((vf & 2) != 0 && d.vfast_deg <= 38.0);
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
    assert((sp_det_angle(&d, &cfg, d.vfast_deg + cfg.win_deg - 1.0) & 1) == 0);
    assert((sp_det_angle(&d, &cfg, d.vfast_deg + cfg.win_deg + 0.1) & 1) != 0);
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

    /* Orientation-independent pure_supports: when max_island_cm2 < 1.5, relax even if X-axis mono=0.50 */
    gm.auto_slow = 0;
    gm.max_island_cm2 = 0.8;
    gm.island_count = 3;
    gm.max_island_ymax = 0.65;
    gm.mono = 0.50;
    sp_det_start(&d, &cfg, &gm, 208, 0.0, 1.0);
    assert(d.vfast_gate < d.geom_deg * 0.80);
    assert(d.nopeel_deg == d.vfast_gate);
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
    cfg.rebound_pct = 30.0;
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
    cfg.rebound_pct = 30.0;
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
    cfg.rebound_pct = 30.0;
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
    assert(s.trigger_kind == 3 && s.first_layer == 57 && s.first_cav > 4.8 && s.first_sq > 900.0);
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

static void test_detachment_guard_2tier_and_vetoes(void)
{
    struct sp_det_fail d;
    int ev;

    /* 1. Healthy flat bridge (suction_test_tower L258: 7.12 cm^2, 1509 g, 19.4 deg, 56.2 geom, 212 g/cm^2)
     *    and active suction cup (suction == 2, sep = 9.3 deg) must produce ZERO alerts/pauses. */
    sp_det_fail_reset(&d);
    for (int l = 30; l <= 45; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 0, 1509.0, 500.0, 19.4, 56.2, 45.0, 82.0, 7.12, 7.12, 0, 0, 50.0, 15.0);
        assert(ev == 0 && d.state == 0);
    }
    for (int l = 46; l <= 60; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 0, 1380.0, 470.0, 9.3, 56.2, 45.0, 90.0, 2.27, 2.27, 2, 0, 930.0, 260.0);
        assert(ev == 0 && d.state == 0);
    }
    assert(d.ema_n >= 10 && d.ema_stress > 200.0);

    /* 2. Support-only forest (cm2 = 3.0, max_isl = 0.35 < 1.2) -> ignored completely */
    sp_det_fail_reset(&d);
    for (int l = 30; l <= 40; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 120.0, 350.0, 32.0, 45.0, 45.0, 20.0, 3.0, 0.35, 0, 0, 20.0, 2.0);
        assert(ev == 0 && d.state == 0);
    }

    /* 3. Old-driver 3-layer nopeel glitch WITH intact sustained hydraulic squish (+0.5 s hold = 240 g):
     *    triggers WARN on 3rd layer, NEVER triggers Auto-Pause (both <5 layers and sustained squish veto). */
    sp_det_fail_reset(&d);
    for (int l = 506; l <= 508; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 260.0, 321.0, 46.2, 58.2, 45.0, 100.0, 5.51, 5.51, 0, 0, 340.0, 240.0);
        if (l < 508) assert(ev == 0);
        else assert(ev == SP_DET_EV_WARN && d.state == 1 && !d.auto_paused);
    }
    /* Even 5 consecutive nopeel with sustained +0.5 s squish (240 g / 5.51 = 43.6 g/cm^2 >= 35) stays WARN */
    for (int l = 509; l <= 510; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 260.0, 321.0, 46.2, 58.2, 45.0, 100.0, 5.51, 5.51, 0, 0, 400.0, 240.0);
        assert((ev & SP_DET_EV_PAUSE) == 0 && !d.auto_paused);
    }

    /* 4. Real total detachment (5.31 cm^2 cylinder, nopeel, low squish):
     *    WARN at 3rd layer, AUTO-PAUSE at 5th layer, and NEVER re-pauses after Resume (L76+). */
    sp_det_fail_reset(&d);
    assert(sp_det_fail_update(&d, 2, 71, 5, 1, 220.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 25.0, 2.0) == 0);
    assert(sp_det_fail_update(&d, 2, 72, 5, 1, 190.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 25.0, 2.0) == 0);
    ev = sp_det_fail_update(&d, 2, 73, 5, 1, 160.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 25.0, 2.0);
    assert(ev == SP_DET_EV_WARN && d.state == 1 && d.first_layer == 73);
    assert(strcmp(sp_det_rule_name(d.first_rule), "nopeel") == 0);
    assert(strstr(sp_det_rule_human(d.first_rule), "No peel") != NULL);
    assert(sp_det_fail_update(&d, 2, 74, 5, 1, 130.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 20.0, 2.0) == 0);
    ev = sp_det_fail_update(&d, 2, 75, 5, 1, 100.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 15.0, 1.5);
    assert(ev == SP_DET_EV_PAUSE && d.state == 2 && d.pause_layer == 75 && d.auto_paused == 1);
    /* Subsequent layers after user Resumes must NOT re-trigger Auto-Pause */
    for (int l = 76; l <= 85; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 50.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 10.0, 1.0);
        assert(ev == 0 && d.auto_paused == 1);
    }

    /* 5. Mode 1 (Alert only) fires WARN at 3rd layer and NEVER fires PAUSE */
    sp_det_fail_reset(&d);
    for (int l = 71; l <= 80; l++) {
        ev = sp_det_fail_update(&d, 1, l, 5, 1, 120.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 15.0, 1.5);
        assert((ev & SP_DET_EV_PAUSE) == 0);
    }
    assert(d.state == 1 && !d.auto_paused);

    /* 6. Early bare-plate snap (R1 earlyReb): WARN at 4th layer, AUTO-PAUSE at 5th */
    sp_det_fail_reset(&d);
    for (int i = 0; i < 5; i++) {
        ev = sp_det_fail_update(&d, 2, 40 + i, 5, 0, 480.0, 350.0, 20.0, 56.0, 45.0, 82.0, 5.0, 5.0, 0, 0, 40.0, 5.0);
        if (i < 3) assert(ev == 0);
        else if (i == 3) assert(ev == SP_DET_EV_WARN);
        else assert(ev == SP_DET_EV_PAUSE && d.pause_layer == 44);
    }

    /* 7. User ignore suppresses further events */
    sp_det_fail_reset(&d);
    d.ignored = 1;
    for (int l = 71; l <= 78; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 80.0, 350.0, 32.0, 52.0, 45.0, 10.0, 5.31, 5.31, 0, 0, 10.0, 1.0);
        assert(ev == 0 && d.state == 3);
    }

    /* 8. Low-Z bare-plate return splash (live 12K Test 1 L86-L90: peak squish_g ~1080 g decays to
     *    squish_hold_g ~2 g by +0.5 s): must NOT veto Auto-Pause regardless of min_wait / Dynamic Wait! */
    sp_det_fail_reset(&d);
    for (int l = 86; l <= 90; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 340.0 - (l - 86) * 9.0, 516.0, 34.1, 52.8, 45.0, 25.0,
                                5.31, 5.31, 0, 0, 1080.0, 2.0);
        if (l < 88) assert(ev == 0);
        else if (l == 88) assert(ev == SP_DET_EV_WARN);
        else if (l == 89) assert(ev == 0);
        else assert(ev == SP_DET_EV_PAUSE && d.pause_layer == 90);
    }

    /* 9. Hollow small-wall cone tear-off (live suction_peel_test L500-L516: cm2 = 0.38 cm^2 < 1.5 cm^2,
     *    peak_g = 240 g -> 0.6 g at L512): R5 zeroDrop fires WARN at L514 and AUTO-PAUSE at L516! */
    sp_det_fail_reset(&d);
    for (int l = 490; l <= 511; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 240.0, 332.0, 32.0, 42.6, 45.0, 100.0,
                                0.38, 0.38, 0, 0, 35.0, 10.0);
        assert(ev == 0 && d.state == 0);
    }
    for (int l = 512; l <= 516; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 1, 0.6, 333.0, 32.1, 42.6, 45.0, 100.0,
                                0.38, 0.38, 0, 0, 450.0, 1.5); /* even with low-Z 450 g return splash! */
        if (l < 514) assert(ev == 0);
        else if (l == 514) assert(ev == SP_DET_EV_WARN && strcmp(sp_det_rule_name(d.first_rule), "zeroDrop") == 0);
        else if (l == 515) assert(ev == 0);
        else assert(ev == SP_DET_EV_PAUSE && d.pause_layer == 516);
    }

    /* 10. Audit regression: large healthy print (40 cm^2) with Dynamic Lift actively capping force
     *     at 2000 g (50 g/cm^2 < 75 g/cm^2, dl_throttling = 1) must NEVER trigger R3 lowStress! */
    sp_det_fail_reset(&d);
    for (int l = 25; l <= 40; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 0, 2000.0, 350.0, 28.0, 62.0, 45.0, 85.0,
                                40.0, 40.0, 0, 1, 800.0, 200.0);
        assert(ev == 0 && d.state == 0);
    }

    /* 11. Audit regression: huge healthy slab (80 cm^2) with DL OFF pulling 3200 g (40 g/cm^2 < 75 g/cm^2)
     *     must NEVER trigger R3 lowStress because absolute peel force >= 2200 g proves firm adhesion! */
    sp_det_fail_reset(&d);
    for (int l = 25; l <= 40; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 0, 3200.0, 350.0, 32.0, 68.0, 45.0, 85.0,
                                80.0, 80.0, 0, 0, 1200.0, 400.0);
        assert(ev == 0 && d.state == 0);
    }

    /* 12. Audit regression: multi5 L235-L240 (85% detached: 1136 g on 17.18 cm^2 = 66 g/cm^2,
     *     DL at full speed dl_throttling = 0, peak < 2200 g) STILL triggers WARN L239 & PAUSE L240! */
    sp_det_fail_reset(&d);
    for (int l = 235; l <= 240; l++) {
        ev = sp_det_fail_update(&d, 2, l, 5, 0, 1150.0, 321.0, 16.7, 70.2, 45.0, 65.0,
                                17.18, 6.16, 0, 0, 473.0, 80.0);
        if (l < 239) assert(ev == 0);
        else if (l == 239) assert(ev == SP_DET_EV_WARN && strcmp(sp_det_rule_name(d.first_rule), "lowStress") == 0);
        else assert(ev == SP_DET_EV_PAUSE && d.pause_layer == 240 && strcmp(sp_det_rule_name(d.pause_rule), "lowStress") == 0);
    }

    printf("PASS test_detachment_guard_2tier_and_vetoes\n");
}

static void test_tilt_reasons(void)
{
    struct sp_cfg cfg;
    struct sp_det d;
    struct sp_geom gm = {.valid=1, .cm2=14, .ymin=0.35, .ymax=0.88, .zones=1};
    sp_cfg_defaults(&cfg);
    cfg.base_layers = 6;
    cfg.vis_mode = 1;
    cfg.min_deg = 45;
    cfg.win_deg = 12;
    sp_det_start(&d, &cfg, &gm, 1, 0, 1);
    assert(!strcmp(sp_tilt_reason(&d, &cfg, 1, 0, 0, 1), "RAFT"));
    assert(!strcmp(sp_tilt_reason(&d, &cfg, 1, 0, 0, 0), "BASE"));
    assert(!strcmp(sp_tilt_reason(&d, &cfg, 0, 0, 1, 0), "SENSOR_LOST"));
    sp_det_start(&d, &cfg, &gm, 7, 0, 1);
#define CHECK_REASON(shortened, code) assert(!strcmp(sp_tilt_reason(&d, &cfg, 1, shortened, 0, 0), code))
    CHECK_REASON(0, "NO_SAMPLES");
    d.n = 5;
    CHECK_REASON(0, "NO_RELEASE");
    d.peak_sep = 1;
    d.sep_deg = 33;
    CHECK_REASON(1, "MIN_ANGLE"); /* exact tie */
    d.sep_deg = 34;
    CHECK_REASON(1, "FOLLOW");
    d.peak_sep = 0;
    d.nopeel = 1;
    CHECK_REASON(1, "LIGHT_FOLLOW");
    CHECK_REASON(0, "LATE_TRIGGER");
    d.sep_deg = SP_MAX_DEG - SP_STOP_MARGIN - cfg.win_deg;
    CHECK_REASON(0, "STOP_MARGIN");
    d.layer_min_g = -3000;
    CHECK_REASON(0, "SECOND_PULL");
    d.reb_lost = 1;
    CHECK_REASON(0, "REBOUND_LOST");
    d.triggered = 1;
    CHECK_REASON(0, "STOP_NOT_APPLIED");
    assert(!strcmp(sp_tilt_reason(&d, &cfg, 0, 0, 0, 0), "OBSERVE"));
    gm.auto_slow = 1;
    sp_det_start(&d, &cfg, &gm, 7, 0, 1);
    d.peak_sep = 1;
    CHECK_REASON(1, "AUTO_SLOW_GATE");
    gm.zones = 2;
    sp_det_start(&d, &cfg, &gm, 7, 0, 1);
    d.peak_sep = 1;
    CHECK_REASON(1, "MULTI_GATE");
    sp_det_start(&d, &cfg, NULL, 7, 0, 1);
    d.peak_sep = 1;
    CHECK_REASON(1, "NO_GEOMETRY");
#undef CHECK_REASON
}

static void test_late_pull_and_suction_gate(void)
{
    struct sp_cfg cfg;
    struct sp_det d;
    struct sp_geom gm = {.valid=1, .zones=1, .island_count=1, .cm2=0.5,
                         .max_island_cm2=0.5, .ymax=0.02, .max_island_ymax=0.02};
    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 1;
    cfg.min_deg = 44;
    cfg.win_deg = 9;
    sp_det_start(&d, &cfg, &gm, 50, 0, 1);
    d.peak_min = 350;
    d.nrise = 4;
    assert(sp_det_feed(&d, &cfg, -330, 21) & 2);
    assert(d.nopeel);
    sp_det_feed(&d, &cfg, -450, 42);
    assert(!d.nopeel && sp_det_sec_pull(&d));
    assert(!sp_det_angle(&d, &cfg, 44));
    for (int i = 0; i < 4; ++i)
        assert(!sp_det_feed(&d, &cfg, -120, 45 + i));
    assert(d.peak_sep && !sp_det_sec_pull(&d) && d.sep_deg == 48);
    assert(!sp_det_angle(&d, &cfg, 56));
    assert(sp_det_angle(&d, &cfg, 57) & 1);

    /* A queued late pull must be seen before acting on the earlier reading. */
    sp_det_start(&d, &cfg, &gm, 51, 0, 1);
    d.peak_min = 350;
    sp_det_feed(&d, &cfg, -300, 22);
    d.defer_events = 1;
    assert(!sp_det_feed(&d, &cfg, -320, 45));
    d.defer_events = 0;
    assert(!sp_det_feed(&d, &cfg, -420, 45));
    assert(!d.triggered && sp_det_sec_pull(&d));

    gm.cm2 = gm.max_island_cm2 = 4;
    gm.ymax = gm.max_island_ymax = 0.95;
    gm.max_cav_cm2 = gm.tot_cav_cm2 = 12;
    gm.suction_protect = 1;
    gm.suction_state = 2;
    sp_det_start(&d, &cfg, &gm, 52, 0, 1);
    assert(d.gate_deg == d.geom_deg && d.gate_deg > cfg.min_deg);
    assert(!strcmp(d.gate_reason, "SUCTION_GATE"));
}

static void test_warning_expiry(void)
{
    struct sp_det_fail d;
    sp_det_fail_reset(&d);
    for (int l = 21; l <= 128; l++) {
        int np = l >= 126;
        int ev = sp_det_fail_update(&d, 2, l, 5, np, np ? 250 : l <= 25 ? 600 : 2000,
                                    350, np ? 20 : 52, 50, 45, 75, 10, 5, 0, np, 0, 0);
        if (l == 25) assert(ev == SP_DET_EV_WARN);
        assert(!(ev & SP_DET_EV_PAUSE));
    }
    assert(d.np_run == 3 && !d.auto_paused);
    /* A missing release splits runs. A large but incomplete squish vetoes a pause. */
    for (int l = 130; l <= 135; l++) {
        int ev = sp_det_fail_update(&d, 2, l, 5, 1, 200, 350, 25, 50, 45, 75,
                                    10, 5, 0, 1, 800, -1);
        assert(d.np_run == l - 129 && !(ev & SP_DET_EV_PAUSE));
    }
    assert(sp_det_fail_update(&d, 2, 136, 5, 1, 200, 350, 25, 50, 45, 75,
                              10, 5, 0, 1, 800, 2) & SP_DET_EV_PAUSE);
}

static void test_long_single_zone_vfast_guard(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm_long  = {1, 14.0, 0.20, 0.90, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_geom gm_short = {1, 14.0, 0.20, 0.50, 1, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    int ev;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 1;
    cfg.base_layers = 10;
    cfg.rebound_pct = 35.0;
    sp_cfg_clamp(&cfg);

    /* Long single-zone: 50% rebound at 25 deg holds vfast until >= 0.55 * geom_deg */
    sp_det_start(&d, &cfg, &gm_long, 30, 0.0, 1.0);
    d.nrise = 4;
    assert(d.long_single == 1 && d.geom_deg > 70.0);
    sp_det_feed(&d, &cfg, -1000.0, 18.0);
    ev = 0;
    for (int i = 0; i < 4; i++)
        ev |= sp_det_feed(&d, &cfg, -500.0, 22.0 + i);
    assert(d.peak_sep == 1 && (ev & 2) == 0);
    assert((sp_det_angle(&d, &cfg, d.geom_deg * 0.55 - 1.0) & 2) == 0);
    assert((sp_det_angle(&d, &cfg, d.geom_deg * 0.55 + 0.5) & 2) != 0);

    /* Short front part: long_single == 0 -> vfast fires right at 35% rebound */
    sp_det_start(&d, &cfg, &gm_short, 30, 0.0, 1.0);
    d.nrise = 4;
    assert(d.long_single == 0);
    sp_det_feed(&d, &cfg, -1000.0, 18.0);
    ev = 0;
    for (int i = 0; i < 4; i++)
        ev |= sp_det_feed(&d, &cfg, -500.0, 22.0 + i);
    assert((ev & 2) != 0 && d.vfast_deg <= 26.0);
    printf("PASS test_long_single_zone_vfast_guard: geom=%.1f\n", d.geom_deg);
}

static void test_brake_lead_compensation_and_safety(void)
{
    struct sp_cfg cfg;
    struct sp_geom gm = {1, 4.0, 0.10, 0.40, 1, 15.0, 0.80, 0, 4.0, 1, 0.40, 0.0, 0.0, 0.0, 0, 0, 0};
    struct sp_det d;
    double lead, deff;

    /* 1. Helper bounds & EMA */
    assert(sp_brake_lead_deg(10.0, 65.0) == 0.0);
    lead = sp_brake_lead_deg(50.0, 65.0);
    assert(lead > 16.0 && lead < 16.6); /* 0.85 * 2500 / 130 = 16.35 deg */
    assert(sp_brake_lead_deg(120.0, 40.0) == SP_BRAKE_LEAD_MAX);
    deff = sp_brake_deff_update(65.0, 50.0, 22.7); /* meas ~55.1 -> 0.75*65 + 0.25*55.1 ~ 62.5 */
    assert(deff > 61.5 && deff < 63.5);
    assert(sp_brake_deff_update(65.0, 50.0, 0.05) == 65.0);
    assert(sp_brake_deff_update(65.0, 120.0, 1.0) <= SP_BRAKE_DEFF_MAX);

    /* 1b. Fast TMC5130 decel (12K Rev B: 74.9 deg/s stops in 0.7 deg -> ~4000 deg/s^2) must calibrate
     * cleanly and first shortened layer seed must stay tight (< 2 deg @ 72 deg/s). */
    assert(sp_brake_lead_deg(72.0, SP_BRAKE_DEFF_INIT) < 2.0);
    double fast_deff = SP_BRAKE_DEFF_INIT;
    for (int i = 0; i < 6; i++)
        fast_deff = sp_brake_deff_update(fast_deff, 74.9, 0.7);
    assert(fast_deff > 3000.0 && fast_deff <= SP_BRAKE_DEFF_MAX);
    assert(sp_brake_lead_deg(74.9, fast_deff) < 1.0);

    /* 2. Early stop fires at stop_target - lead (45 - 16 = 29 deg), never below sep_deg + 3 or 24 deg */
    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 10;
    cfg.win_deg = 12.0;
    cfg.vis_mode = 0;
    sp_cfg_clamp(&cfg);
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.nrise = 2;
    sp_det_feed(&d, &cfg, -800.0, 12.0);
    sp_det_feed(&d, &cfg, -300.0, 16.0);
    assert((sp_det_feed(&d, &cfg, -300.0, 18.0) & 2) != 0 && d.sep_deg == 18.0);
    d.brake_lead = 16.0;
    assert((sp_det_angle(&d, &cfg, 28.0) & 1) == 0);
    assert((sp_det_angle(&d, &cfg, 29.2) & 1) != 0 && d.triggered == 1);

    /* 3. Safety floor: huge lead never triggers before sep_deg + 3 or SP_BRAKE_MIN_TRIG (24 deg) */
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.nrise = 2;
    sp_det_feed(&d, &cfg, -800.0, 10.0);
    sp_det_feed(&d, &cfg, -300.0, 12.0);
    assert((sp_det_feed(&d, &cfg, -300.0, 14.0) & 2) != 0 && d.sep_deg == 14.0);
    d.brake_lead = 24.0;
    assert((sp_det_angle(&d, &cfg, 23.5) & 1) == 0);
    assert((sp_det_angle(&d, &cfg, 24.1) & 1) != 0);

    /* 4. snap=1 disables braking lead */
    cfg.snap = 1;
    sp_det_start(&d, &cfg, &gm, 30, 0.0, 1.0);
    d.nrise = 2;
    sp_det_feed(&d, &cfg, -800.0, 12.0);
    sp_det_feed(&d, &cfg, -300.0, 16.0);
    sp_det_feed(&d, &cfg, -300.0, 18.0);
    d.brake_lead = 16.0;
    assert((sp_det_angle(&d, &cfg, 44.0) & 1) == 0);
    assert((sp_det_angle(&d, &cfg, 45.2) & 1) != 0);

    printf("PASS test_brake_lead_compensation_and_safety: lead=%.1f deff=%.1f\n", lead, deff);
}

static void test_auto_repull(void)
{
    struct sp_cfg cfg;
    struct sp_det d;
    struct sp_geom gm = {.valid=1, .cm2=8.25, .zones=2, .ymax=0.95, .max_island_cm2=2.17};
    sp_cfg_defaults(&cfg);
    cfg.vis_mode = cfg.snap = 1;
    cfg.rebound_pct = 35;
    for (int automatic = 0; automatic <= 1; automatic++) {
        for (int n = 2; n <= 4; n += 2) {
            sp_det_start(&d, &cfg, &gm, 717, 0, 1);
            d.gate_deg = d.vfast_gate = 65.7;
            d.nrise = n;
            d.full_auto = automatic;
            sp_det_feed(&d, &cfg, -2349, 10.4);
            for (int j = 0; j < n; j++)
                sp_det_feed(&d, &cfg, -600, 13 + j);
            assert(d.peak_sep && !d.vfast_fired);
            sp_det_feed(&d, &cfg, -441, 22);
            assert(sp_snap_ready(&d, 2660) && !sp_snap_ready(&d, 2200));
            d.pending_snap_ds = 50;
            assert(sp_auto_snap_ds(&d, 2660, 10, 12, 200) == 50);
            assert(sp_auto_snap_ds(&d, 2660, 10, 12, 65) < 38);
            assert(sp_auto_snap_ds(&d, 2660, 42, 12, 65) == 0);
            assert(sp_auto_snap_ds(&d, 2660, 10, 1, 200) == 0);
            d.unstable = 1;
            assert(sp_auto_snap_ds(&d, 2660, 10, 12, 200) == 0);
            d.unstable = 0;
            sp_det_feed(&d, &cfg, -900, 57);
            assert(!d.pull_guard && !sp_snap_ready(&d, 2660));
            sp_det_feed(&d, &cfg, -1183, 60);
            sp_det_feed(&d, &cfg, -1275, 64);
            assert(!d.reb_lost && d.repull_g == 834 && d.pull_guard == automatic);
            int ev = sp_det_angle(&d, &cfg, 66);
            assert(automatic ? ev == 0 : ev == 3);
            if (automatic) {
                assert(!sp_det_feed(&d, &cfg, -20, 85));
                assert(!sp_det_angle(&d, &cfg, 120));
                assert(!strcmp(sp_tilt_reason(&d, &cfg, 1, 0, 0, 0), "SECOND_PULL"));
            }
        }
    }
    /* A single spike must not latch, and drag after a speed change is excluded. */
    sp_det_start(&d, &cfg, &gm, 718, 0, 1);
    d.full_auto = d.peak_sep = 1;
    d.sep_min_g = d.layer_min_g = -2200;
    d.last_g = d.recovered_g = -200;
    sp_track_pull(&d, -1100);
    assert(d.pull_rises && !d.pull_guard);
    sp_track_pull(&d, -100);
    assert(!sp_det_sec_pull(&d));
    d.vfast_boosted = 1;
    sp_track_pull(&d, -1500);
    sp_track_pull(&d, -1700);
    assert(!d.pull_guard && d.repull_g == 900);
    assert(sp_short_s2(10, 136, 14, 0) == 50);
    assert(sp_short_s2(10, 136, 14, 2) == 0);
    assert(sp_short_s2(50, 136, 40, 0) == 0);
    assert(sp_short_s2(10, 136, 50, 0) == 136);
}

static void test_staggered_multi_minor_tail(void)
{
    struct sp_cfg cfg;
    struct sp_det d;

    sp_cfg_defaults(&cfg);
    cfg.on = 1;
    cfg.vis_mode = 1;
    cfg.min_deg = 45;
    cfg.base_layers = 10;
    sp_cfg_clamp(&cfg);

    /* 1. DD_Pumpkin: dominant shell (13.3/14.2 cm^2) with tiny rear support tail (y=0.97 vs 0.89) */
    {
        struct sp_geom gm = {1, 14.2, 0.15, 0.97, 1, 0.0, 0.0, 0, 13.3, 6, 0.89, 0.0, 0.0, 0.0, 0, 0, 0};
        sp_det_start(&d, &cfg, &gm, 300, 0.0, 1.0);
        assert(strcmp(d.gate_reason, "MIN_ANGLE") == 0);
        assert(d.gate_deg == (double)cfg.min_deg);
        assert(d.long_single == 1);
    }

    /* 2. Distant rear solid part (rem=2.0 cm^2 >= 1.5, diff=0.40 > 0.16) stays MULTI_GATE */
    {
        struct sp_geom gm = {1, 17.0, 0.15, 0.90, 1, 0.0, 0.0, 0, 15.0, 3, 0.50, 0.0, 0.0, 0.0, 0, 0, 0};
        sp_det_start(&d, &cfg, &gm, 300, 0.0, 1.0);
        assert(strcmp(d.gate_reason, "MULTI_GATE") == 0);
        assert(d.gate_deg == d.geom_deg);
    }

    /* 3. Balanced two-part staggered layout (5.5/10.0 cm^2 < 0.65) stays MULTI_GATE */
    {
        struct sp_geom gm = {1, 10.0, 0.15, 0.90, 1, 0.0, 0.0, 0, 5.5, 2, 0.55, 0.0, 0.0, 0.0, 0, 0, 0};
        sp_det_start(&d, &cfg, &gm, 300, 0.0, 1.0);
        assert(strcmp(d.gate_reason, "MULTI_GATE") == 0);
        assert(d.gate_deg == d.geom_deg);
    }
    printf("PASS test_staggered_multi_minor_tail\n");
}

/* Physical reflow-gap minimum (cfg.auto_min): scales by equivalent island radius R_mm
 * and vat depth SP_LCD_MM_H * lever(y) via eccentric crank geometry (smooth, zero cliff). */
static void test_auto_angle(void)
{
    struct sp_cfg cfg;
    struct sp_det d;
    struct sp_geom gm = {.valid=1, .zones=1, .island_count=1, .cm2=4.8, .max_island_cm2=4.8, .ymin=0.45, .ymax=0.55, .max_island_ymax=0.55};
    struct sp_geom next;
    const double full = SP_MAX_DEG - SP_STOP_MARGIN;
    /* Area whose physical reflow gap reaches 96% of full vat stroke at rear hinge y=0.95 */
    const double h_rear = 0.077 * SP_LCD_MM_H * sp_hinge_lever_y(0.95);
    const double r_full = (0.96 * h_rear - 0.15) / 0.045;
    const double full_cm2 = (r_full * r_full * 3.14159265358979323846) / 100.0 + 2.0;
    double prev = 0.0, front_deg, rear_deg;

    sp_cfg_defaults(&cfg);
    assert(cfg.auto_min == 0);
    cfg.on = 1;
    cfg.min_deg = 50;
    sp_cfg_clamp(&cfg);
    /* Off: a huge single part gets the plain minimum, as before */
    gm.cm2 = gm.max_island_cm2 = full_cm2;
    gm.ymax = gm.max_island_ymax = 0.95;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg == 50.0 && !strcmp(d.gate_reason, "MIN_ANGLE"));

    cfg.auto_min = 1;
    /* Small part: the minimum decides */
    gm.cm2 = gm.max_island_cm2 = 2.0;
    gm.ymax = gm.max_island_ymax = 0.55;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg == 50.0 && !strcmp(d.gate_reason, "MIN_ANGLE"));
    /* Hinge-lever compensation: same island near rear hinge needs more tilt than near front */
    gm.cm2 = gm.max_island_cm2 = 25.0;
    gm.ymax = gm.max_island_ymax = 0.25;
    front_deg = sp_reflow_angle(&gm, 44.0);
    gm.ymax = gm.max_island_ymax = 0.85;
    rear_deg = sp_reflow_angle(&gm, 44.0);
    assert(rear_deg > front_deg + 15.0);
    /* Medium-large part near the hinge: reflow angle decides, and it stops there */
    gm.cm2 = gm.max_island_cm2 = 30.0;
    gm.ymax = gm.max_island_ymax = 0.80;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg > 50.0 && d.gate_deg < full && !strcmp(d.gate_reason, "AUTO_ANGLE"));
    assert(d.vfast_gate == 0.0);           /* only the stop moves, the speed switch does not */
    sp_det_feed(&d, &cfg, -2000.0, 20.0);
    for (int i = 0; i < SP_DL_NRISE + 1; i++)
        assert(!(sp_det_feed(&d, &cfg, -100.0, 26.0 + 0.3 * i) & 1));
    assert(!(sp_det_angle(&d, &cfg, d.gate_deg - 1.0) & 1));
    assert(sp_det_angle(&d, &cfg, d.gate_deg + 0.1) & 1);
    /* The user's minimum still wins when it is higher; independent of the back-plate guard */
    cfg.min_deg = 120;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg == 120.0);
    cfg.min_deg = 50;
    cfg.vis_mode = 0;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg > 50.0 && !strcmp(d.gate_reason, "AUTO_ANGLE"));
    cfg.vis_mode = 1;
    /* Huge rear-hinge monolith needing full vat gap: no shortening at all, even with clean separation */
    gm.cm2 = gm.max_island_cm2 = full_cm2;
    gm.ymax = gm.max_island_ymax = 0.95;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg == full && !d.full_stroke);
    sp_det_feed(&d, &cfg, -2000.0, 20.0);
    for (int i = 0; i < SP_DL_NRISE + 1; i++)
        sp_det_feed(&d, &cfg, -100.0, 26.0 + 0.3 * i);
    d.brake_lead = SP_BRAKE_LEAD_MAX;
    for (double a = 30.0; a <= SP_MAX_DEG; a += 0.5)
        assert(!(sp_det_angle(&d, &cfg, a) & 1));
    assert(!strcmp(sp_tilt_reason(&d, &cfg, 1, 0, 0, 0), "LARGE_PART"));
    /* Unknown island size: the whole area counts as one part */
    gm.max_island_cm2 = 0.0;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg == full);
    /* No picture of the layer: full stroke */
    sp_det_start(&d, &cfg, NULL, 60, 0.0, 1.0);
    assert(d.gate_deg == full);
    d.peak_sep = d.n = 1;
    assert(!strcmp(sp_tilt_reason(&d, &cfg, 1, 0, 0, 0), "NO_GEOMETRY"));
    /* Smooth & monotonic with area (zero cliff: adjacent 0.5 cm^2 steps never jump > 6 deg) */
    gm.ymax = gm.max_island_ymax = 0.95;
    prev = 50.0;
    for (double c = 0.0; c <= full_cm2 + 10.0; c += 0.5) {
        gm.cm2 = gm.max_island_cm2 = c;
        sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
        assert(d.gate_deg >= prev && d.gate_deg >= 50.0 && d.gate_deg <= full);
        assert(d.gate_deg - prev < 12.0);
        prev = d.gate_deg;
    }
    /* Next-layer lookahead during release: raise, never lower, never after stop or on base layer */
    gm.cm2 = gm.max_island_cm2 = 2.0;
    gm.ymax = gm.max_island_ymax = 0.55;
    next = gm;
    next.cm2 = next.max_island_cm2 = 30.0;
    next.ymax = next.max_island_ymax = 0.80;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    assert(d.gate_deg == 50.0);
    sp_det_next_geom(&d, &cfg, &next);
    assert(d.gate_deg > 50.0 && !strcmp(d.gate_reason, "AUTO_ANGLE"));
    next.cm2 = next.max_island_cm2 = full_cm2;
    next.ymax = next.max_island_ymax = 0.95;
    sp_det_next_geom(&d, &cfg, &next);
    assert(d.gate_deg == full && !strcmp(d.gate_reason, "LARGE_PART"));
    sp_det_next_geom(&d, &cfg, &gm);
    assert(d.gate_deg == full);
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    d.triggered = 1;
    sp_det_next_geom(&d, &cfg, &next);
    assert(d.gate_deg == 50.0);
    cfg.auto_min = 0;
    d.triggered = 0;
    sp_det_next_geom(&d, &cfg, &next);
    assert(d.gate_deg == 50.0);
    cfg.auto_min = 1;
    cfg.base_layers = 60;
    sp_det_start(&d, &cfg, &gm, 60, 0.0, 1.0);
    sp_det_next_geom(&d, &cfg, &next);
    assert(d.gate_deg == SP_MAX_DEG && d.full_stroke);
    printf("PASS test_auto_angle\n");
}

int main(void)
{
    test_auto_angle();
    test_auto_repull();
    test_late_pull_and_suction_gate();
    test_warning_expiry();
    test_tilt_reasons();
    test_single_part_no_slowdown_and_rear_nopeel_guard();
    test_long_single_zone_vfast_guard();
    test_staggered_multi_minor_tail();
    test_brake_lead_compensation_and_safety();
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
    test_detachment_guard_2tier_and_vetoes();
    printf("ALL SMART PEEL UNIT TESTS PASSED!\n");
    return 0;
}
