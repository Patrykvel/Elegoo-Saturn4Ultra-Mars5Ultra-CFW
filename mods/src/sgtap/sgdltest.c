/* host test of sgdl.c: gcc -Wall -Wextra -Werror -o /tmp/sgdltest sgdltest.c && /tmp/sgdltest */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "sgdl.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(void)
{
    struct dl_cfg cfg = {1, 2000, 0, 0};
    struct dl_ctl c;
    double s, s_hold;

    /* 1: automatic 75% deadband lower edge */
    CHECK(dl_lower_g(2000) == 1500, "lower(2000) = %d", dl_lower_g(2000));
    CHECK(dl_lower_g(100) == 75, "lower(100) = %d", dl_lower_g(100));

    /* 2: starts at safe DL_MIN_DS (10 deg/s) and ramps +6%/layer below deadband (1500 g) */
    dl_ctl_reset(&c);
    CHECK(fabs(dl_start_ds(&c, 90.0) - 10.0) < 1e-6, "initial 10 deg/s");
    dl_ctl_update(&c, &cfg, 90.0, 900.0, 0);
    CHECK(c.mode == 2 && fabs(dl_start_ds(&c, 90.0) - 10.6) < 0.02, "ramp 1: %.2f", dl_start_ds(&c, 90.0));
    for (int i = 0; i < 20; i++)
        dl_ctl_update(&c, &cfg, 90.0, 1200.0, 0);
    s = dl_start_ds(&c, 90.0);
    CHECK(s > 30.0 && s < 40.0, "ramped speed %.2f", s);

    /* 3: inside deadband [1500..2000 g], speed holds strictly steady (zero sawtooth oscillation!) */
    s_hold = dl_start_ds(&c, 90.0);
    dl_ctl_update(&c, &cfg, 90.0, 1500.0, 0);
    CHECK(c.mode == 0 && fabs(dl_start_ds(&c, 90.0) - s_hold) < 1e-6, "steady at 1500 g");
    dl_ctl_update(&c, &cfg, 90.0, 1820.0, 0);
    CHECK(c.mode == 0 && fabs(dl_start_ds(&c, 90.0) - s_hold) < 1e-6, "steady at 1820 g");
    dl_ctl_update(&c, &cfg, 90.0, 2000.0, 0);
    CHECK(c.mode == 0 && fabs(dl_start_ds(&c, 90.0) - s_hold) < 1e-6, "steady at 2000 g");

    /* 4: proportional 1-layer step-down on large force spike (4000 g vs 2000 g limit -> 0.44x in 1 layer),
     * followed immediately by steady hold when next layer lands in [1500..2000 g]! */
    c.f = 1.0; /* 90 deg/s */
    dl_ctl_update(&c, &cfg, 90.0, 4000.0, 0);
    s = dl_start_ds(&c, 90.0);
    CHECK(c.mode == 1 && fabs(s - 39.6) < 0.2, "proportional cut 90 -> %.2f (want 39.6)", s);
    dl_ctl_update(&c, &cfg, 90.0, 1750.0, 0);
    CHECK(c.mode == 0 && fabs(dl_start_ds(&c, 90.0) - s) < 1e-6, "no further ratcheting down in range: %.2f", dl_start_ds(&c, 90.0));

    /* 5: nopeel layers cap gentle ramp at DL_NOPEEL_CAP (35% of base_ds = 31.5 deg/s) when Auto-Slow is OFF,
     * and ramp up to full base_ds when Auto-Slow is ON (geometry feed-forward catches first solid layer) */
    dl_ctl_reset(&c);
    for (int i = 0; i < 40; i++)
        dl_ctl_update(&c, &cfg, 90.0, 120.0, 1);
    CHECK(fabs(dl_start_ds(&c, 90.0) - 90.0 * DL_NOPEEL_CAP) < 0.05, "nopeel cap %.2f", dl_start_ds(&c, 90.0));
    CHECK(c.mode == 0, "nopeel at cap holds mode 0");
    {
        struct dl_cfg acfg = {1, 2000, 1, 0};
        dl_ctl_reset(&c);
        for (int i = 0; i < 50; i++)
            dl_ctl_update(&c, &acfg, 120.0, 120.0, 1);
        CHECK(fabs(dl_start_ds(&c, 120.0) - 120.0) < 0.05, "nopeel with auto_slow reaches full base: %.2f", dl_start_ds(&c, 120.0));
    }

    /* 6: cross-section jump feed-forward (supports 2.5 cm^2 -> solid floor 40.0 cm^2 pre-cuts speed by sqrt(2.5/40) = 0.25 -> clamped 0.35) */
    c.f = 0.80; /* 72 deg/s */
    c.prev_cm2 = 0.0;
    dl_ctl_area(&c, 90.0, 2.5);
    CHECK(fabs(dl_start_ds(&c, 90.0) - 72.0) < 0.05, "first area latches without cut");
    dl_ctl_area(&c, 90.0, 40.0);
    CHECK(c.mode == 1 && fabs(dl_start_ds(&c, 90.0) - 72.0 * DL_DROP_MIN) < 0.1, "area jump pre-cut: %.2f", dl_start_ds(&c, 90.0));

    /* 7: lower clamp & base <= 10 deg/s */
    dl_ctl_reset(&c);
    for (int i = 0; i < 20; i++)
        dl_ctl_update(&c, &cfg, 36.0, 5000.0, 0);
    CHECK(fabs(dl_start_ds(&c, 36.0) - 10.0) < 1e-9, "floor 10 deg/s");
    dl_ctl_update(&c, &cfg, 36.0, 600.0, 0);
    CHECK(fabs(dl_start_ds(&c, 36.0) - 10.6) < 0.02, "recover from clamp: %.2f", dl_start_ds(&c, 36.0));
    dl_ctl_reset(&c);
    CHECK(fabs(dl_start_ds(&c, 8.0) - 8.0) < 1e-9, "base 8");
    dl_ctl_update(&c, &cfg, 8.0, 3000.0, 0);
    CHECK(fabs(dl_start_ds(&c, 8.0) - 8.0) < 1e-9, "base 8 stays");

    /* 8: Auto-Slow on dense supports -> solid body (raw cm2 15 -> 24 < 1.8x, but eff 3.75 -> 20.4 = 5.4x)
     * AND when peel force exceeds limit, tail recovery must NOT overwrite the closed-loop step-down! */
    {
        struct dl_cfg acfg = {1, 2000, 1, 0};
        double after_cut;
        dl_ctl_reset(&c);
        c.f = 1.0; /* 50 deg/s */
        dl_ctl_geom(&c, &acfg, 50.0, 40, 30, 15.0, 1.5, 0.0, 0.0, 0); /* supports: eff = 3.75 */
        CHECK(c.as_rem == 0 && fabs(dl_start_ds(&c, 50.0) - 50.0) < 0.05, "supports latch no slow");
        dl_ctl_geom(&c, &acfg, 50.0, 41, 30, 24.0, 16.0, 0.8, 0.0, 0); /* solid: eff = 20.4 -> Auto-Slow! */
        CHECK(c.as_rem == 3 && c.mode == 3 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.1,
              "dense supports->solid Auto-Slow: rem=%d ds=%.2f", c.as_rem, dl_start_ds(&c, 50.0));
        /* Heavy peel (3000 g > 2000 g limit) steps down further and cancels tail recovery */
        dl_ctl_update(&c, &acfg, 50.0, 3000.0, 0);
        after_cut = dl_start_ds(&c, 50.0);
        CHECK(c.as_rem == 0 && c.mode == 1 && after_cut < 14.0,
              "heavy peel cancels Auto-Slow tail: rem=%d ds=%.2f", c.as_rem, after_cut);
        /* Next layer must stay at after_cut, NOT jump back up to 0.70 * 50 = 35 deg/s! */
        dl_ctl_geom(&c, &acfg, 50.0, 42, 30, 24.0, 16.0, 0.8, 0.0, 0);
        CHECK(fabs(dl_start_ds(&c, 50.0) - after_cut) < 0.05,
              "no tail jump after over-limit: got %.2f want %.2f", dl_start_ds(&c, 50.0), after_cut);

        /* Light peel (< 55% limit) still triggers early-exit and restores saved speed */
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom(&c, &acfg, 50.0, 50, 30, 4.0, 1.5, 0.0, 0.0, 0);
        dl_ctl_geom(&c, &acfg, 50.0, 51, 30, 20.0, 16.0, 0.9, 0.0, 0);
        CHECK(c.as_rem == 3 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.1, "Auto-Slow armed");
        dl_ctl_update(&c, &acfg, 50.0, 800.0, 0);
        CHECK(c.as_rem == 0 && fabs(dl_start_ds(&c, 50.0) - 50.0) < 0.1,
              "early-exit restores 50 deg/s: %.2f", dl_start_ds(&c, 50.0));
    }

    /* 9: 1-layer soft-handoff when base_ds jumps up at Layer N+1 (20 -> 50 deg/s):
     *   A) light / nopeel layer (< 55% limit) -> unlocks 50 deg/s on Layer N+2 (no slowdown)
     *   B) heavy layer (>= 55% limit) -> stays safely at 20 deg/s under closed-loop control */
    {
        struct dl_cfg acfg = {1, 2000, 1, 0};
        /* Case A: light / supports */
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom(&c, &acfg, 20.0, 30, 30, 5.0, 4.0, 0.2, 0.0, 0);
        CHECK(fabs(dl_start_ds(&c, 20.0) - 20.0) < 0.05, "L30 at 20 deg/s");
        dl_ctl_geom(&c, &acfg, 50.0, 31, 30, 5.0, 4.0, 0.2, 0.0, 0);
        CHECK(c.as_rem == 1 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.05,
              "L31 soft-handoff holds 20 deg/s: rem=%d ds=%.2f", c.as_rem, dl_start_ds(&c, 50.0));
        dl_ctl_update(&c, &acfg, 50.0, 200.0, 1); /* nopeel / light */
        CHECK(c.as_rem == 0 && fabs(dl_start_ds(&c, 50.0) - 50.0) < 0.05,
              "L32 unlocks 50 deg/s after light probe: %.2f", dl_start_ds(&c, 50.0));

        /* Case B: heavy layer */
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom(&c, &acfg, 20.0, 30, 30, 25.0, 18.0, 0.9, 0.0, 0);
        dl_ctl_geom(&c, &acfg, 50.0, 31, 30, 25.0, 18.0, 0.9, 0.0, 0);
        CHECK(c.as_rem == 1 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.05, "L31 heavy probe at 20 deg/s");
        dl_ctl_update(&c, &acfg, 50.0, 1650.0, 0); /* inside deadband [1500..2000] */
        CHECK(c.as_rem == 0 && c.mode == 0 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.05,
              "L32 stays at safe 20 deg/s on heavy peel: %.2f", dl_start_ds(&c, 50.0));
    }

    /* 10: Island-aware Auto-Slow:
     *   A) 30 supports growing 4 -> 10 cm^2 (max_isl 0.2 -> 0.33 cm^2) must NOT trigger Auto-Slow
     *   B) Supports (4 cm^2) -> narrow vertical solid rib (10 cm^2, chord=3 mm, max_isl=9 cm^2) MUST trigger! */
    {
        struct dl_cfg acfg = {1, 2000, 1, 0};
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom(&c, &acfg, 50.0, 40, 30, 4.0, 2.0, 0.0, 0.20, 20);
        dl_ctl_geom(&c, &acfg, 50.0, 41, 30, 10.0, 6.0, 0.22, 0.33, 30);
        CHECK(c.as_rem == 0 && fabs(dl_start_ds(&c, 50.0) - 50.0) < 0.05,
              "30 supports growth no Auto-Slow: rem=%d ds=%.2f", c.as_rem, dl_start_ds(&c, 50.0));

        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom(&c, &acfg, 50.0, 40, 30, 4.0, 2.0, 0.0, 0.20, 20);
        dl_ctl_geom(&c, &acfg, 50.0, 41, 30, 10.0, 3.0, 0.05, 9.0, 6);
        CHECK(c.as_rem == 3 && c.mode == 3 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.1,
              "vertical rib triggers Auto-Slow despite chord=3mm: rem=%d ds=%.2f",
              c.as_rem, dl_start_ds(&c, 50.0));
    }

    /* 11: Suction Cup Protection:
     *   A) Newly closed >=1.5 cm^2 cavity triggers 1-layer gentle probe; vented light peel restores full speed!
     *   B) Confirmed suction_state == 2 holds safe <=20 deg/s while suction persists; disabling suction turns it off. */
    {
        struct dl_cfg scfg = {1, 2000, 1, 1};
        struct dl_cfg offcfg = {1, 2000, 1, 0};
        /* Case A: vented hollow cup onset probe + early-exit restore */
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom_cav(&c, &scfg, 50.0, 40, 30, 7.0, 20.0, 1.0, 7.0, 1, 0.0, 0);
        dl_ctl_geom_cav(&c, &scfg, 50.0, 41, 30, 2.2, 5.0, 0.2, 2.2, 1, 4.9, 1);
        CHECK(c.as_rem == 1 && c.mode == 3 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.1,
              "cavity onset 1-layer probe: rem=%d ds=%.2f", c.as_rem, dl_start_ds(&c, 50.0));
        dl_ctl_update(&c, &scfg, 50.0, 500.0, 0); /* vented -> light peel < 55% limit */
        CHECK(c.as_rem == 0 && fabs(dl_start_ds(&c, 50.0) - 50.0) < 0.1,
              "vented cup restores 50 deg/s: %.2f", dl_start_ds(&c, 50.0));

        /* Case B: confirmed suction cup slows start_ds when enabled, ignored when disabled */
        dl_ctl_geom_cav(&c, &scfg, 50.0, 42, 30, 2.2, 5.0, 0.2, 2.2, 1, 4.9, 2);
        CHECK(c.mode == 3 && fabs(dl_start_ds(&c, 50.0) - 20.0) < 0.1,
              "confirmed suction caps start_ds: %.2f", dl_start_ds(&c, 50.0));

        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom_cav(&c, &offcfg, 50.0, 42, 30, 2.2, 5.0, 0.2, 2.2, 1, 4.9, 2);
        CHECK(fabs(dl_start_ds(&c, 50.0) - 50.0) < 0.1,
              "suction=0 keeps full speed: %.2f", dl_start_ds(&c, 50.0));
    }

    /* 12: Full Auto Physics v2 anti-windup (dl_ctl_update_auto):
     *   A) Clean layer where speed drops >=25% with <12% stress drop holds static_floor_ds (28 deg/s)
     *   B) Unsafe layer (clean_aw=0: suction/overhang/chatter) still drops to DL_MIN_DS (10 deg/s)
     *   C) Deadband: 0.95*lim when f < 0.70, 0.82*lim when f >= 0.70 */
    {
        struct dl_cfg v2cfg = {1, 3000, 1, 1};
        /* Case A: static adhesion holds 28 deg/s floor */
        dl_ctl_reset(&c);
        c.f = 1.0; /* 70 deg/s */
        dl_ctl_update_auto(&c, &v2cfg, 70.0, 4500.0, 0, 300.0, 6.0, 28.0, 1); /* anchors 70 deg/s, 700 g/cm^2 */
        CHECK(c.aw_ref_v1 > 69.0 && c.aw_ref_stress > 695.0, "AW anchored ref");
        for (int i = 0; i < 6; i++) {
            double vnow = dl_start_ds(&c, 70.0);
            double pk = 4500.0 * pow(vnow / 70.0, 0.10);
            dl_ctl_update_auto(&c, &v2cfg, 70.0, pk, 0, 300.0, 6.0, 28.0, 1);
        }
        CHECK(c.aw_active == 1 && fabs(dl_start_ds(&c, 70.0) - 28.0) < 0.1,
              "AW holds 28 deg/s floor: aw=%d ds=%.2f", c.aw_active, dl_start_ds(&c, 70.0));

        /* Case B: clean_aw=0 drops straight to 10 deg/s */
        for (int i = 0; i < 8; i++)
            dl_ctl_update_auto(&c, &v2cfg, 70.0, 4500.0, 0, 300.0, 6.0, 28.0, 0);
        CHECK(c.aw_active == 0 && fabs(dl_start_ds(&c, 70.0) - 10.0) < 0.1,
              "unsafe layer drops to 10 deg/s: aw=%d ds=%.2f", c.aw_active, dl_start_ds(&c, 70.0));

        /* Case C: deadband 0.95 (f<0.70) vs 0.82 (f>=0.70) */
        c.f = 0.50;
        dl_ctl_update_auto(&c, &v2cfg, 70.0, 2700.0, 0, 300.0, 6.0, 28.0, 1); /* 0.90*lim < 0.95*lim -> raise */
        CHECK(c.mode == 2 && c.f > 0.53 && c.f < 0.55, "f<0.70 raises at 0.90*lim: mode=%d f=%.3f", c.mode, c.f);
        c.f = 0.80;
        dl_ctl_update_auto(&c, &v2cfg, 70.0, 2700.0, 0, 300.0, 6.0, 28.0, 1); /* 0.90*lim >= 0.82*lim -> steady */
        CHECK(c.mode == 0 && fabs(c.f - 0.80) < 1e-6, "f>=0.70 holds at 0.90*lim: mode=%d f=%.3f", c.mode, c.f);
    }

    /* 13: Full Auto v2 geometry feed-forward (dl_ctl_geom_auto) & probe recovery:
     *   A) Moderate solid growth (eff 5->10 cm^2 with max_isl=1.6 < 2.0) does NOT trigger legacy precut
     *   B) Unconfirmed/vented cavity (suction_state < 2, max_cav=4.0) does NOT drop speed
     *   C) Confirmed suction (suction_state == 2) caps start_ds <= 20 deg/s
     *   D) Solid jump (eff 2->10 cm^2, max_isl=10 >= 2.0) still triggers Auto-Slow (as_rem=3)
     *   E) Probe recovery: <0.75*lim restores saved_f immediately; final probe in 0.75..0.94*lim steps halfway back */
    {
        struct dl_cfg acfg = {1, 3000, 1, 1};
        /* A: no legacy sqrt precut */
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom_auto(&c, &acfg, 70.0, 40, 10, 5.0, 10.0, 0.5, 1.6, 4, 0.0, 0);
        dl_ctl_geom_auto(&c, &acfg, 70.0, 41, 10, 10.0, 10.0, 0.5, 1.6, 8, 0.0, 0);
        CHECK(fabs(c.f - 1.0) < 1e-6 && c.as_rem == 0,
              "auto omits legacy precut: f=%.3f rem=%d", c.f, c.as_rem);

        /* B: unconfirmed/vented cavity stays at full speed */
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom_auto(&c, &acfg, 70.0, 50, 10, 4.0, 10.0, 0.5, 4.0, 1, 4.0, 1);
        CHECK(fabs(c.f - 1.0) < 1e-6 && c.as_rem == 0,
              "auto skips blind cavity probe: f=%.3f rem=%d", c.f, c.as_rem);

        /* C: confirmed suction caps start_ds <= 20 deg/s */
        dl_ctl_geom_auto(&c, &acfg, 70.0, 51, 10, 4.0, 10.0, 0.5, 4.0, 1, 4.0, 2);
        CHECK(c.mode == 3 && fabs(dl_start_ds(&c, 70.0) - 20.0) < 0.1,
              "auto confirmed suction caps 20 deg/s: ds=%.2f", dl_start_ds(&c, 70.0));

        /* D: solid jump still triggers Auto-Slow (as_rem=3) */
        dl_ctl_reset(&c);
        c.f = 1.0;
        dl_ctl_geom_auto(&c, &acfg, 70.0, 60, 10, 2.0, 6.0, 0.2, 2.0, 1, 0.0, 0);
        dl_ctl_geom_auto(&c, &acfg, 70.0, 61, 10, 10.0, 18.0, 0.9, 10.0, 1, 0.0, 0);
        CHECK(c.as_rem == 3 && c.mode == 3 && fabs(dl_start_ds(&c, 70.0) - 20.0) < 0.1,
              "auto solid jump triggers Auto-Slow: rem=%d ds=%.2f", c.as_rem, dl_start_ds(&c, 70.0));

        /* E1: light peel (<0.75*lim) restores saved_f immediately */
        dl_ctl_update_auto(&c, &acfg, 70.0, 2100.0, 0, 300.0, 8.0, 28.0, 1); /* 0.70*lim */
        CHECK(c.as_rem == 0 && fabs(c.f - 1.0) < 1e-6 && c.mode == 0,
              "probe <0.75*lim restores full f: rem=%d f=%.3f mode=%d", c.as_rem, c.f, c.mode);

        /* E2: final probe in [0.75..0.94]*lim steps halfway back instead of crawling */
        dl_ctl_reset(&c);
        c.f = 0.40;
        c.as_rem = 1;
        c.as_saved_f = 1.0;
        dl_ctl_update_auto(&c, &acfg, 70.0, 2550.0, 0, 300.0, 8.0, 28.0, 1); /* 0.85*lim */
        CHECK(c.as_rem == 0 && fabs(c.f - 0.70) < 1e-6 && c.mode == 2,
              "final probe steps halfway back: rem=%d f=%.3f mode=%d", c.as_rem, c.f, c.mode);
    }

    /* 14: Manual v2 custom min_ds, ramp_pct, and anti-windup via _ex helpers */
    {
        struct dl_cfg mcfg = {1, 3000, 1, 1};
        struct dl_ctl c;
        dl_ctl_reset(&c);
        CHECK(fabs(dl_start_ds_min(&c, 80.0, 20.0) - 20.0) < 1e-6,
              "dl_start_ds_min enforces 20 deg/s floor: %.2f", dl_start_ds_min(&c, 80.0, 20.0));
        c.f = 0.50;
        dl_ctl_update_ex(&c, &mcfg, 80.0, 1500.0, 0, 20.0, 1.12);
        CHECK(fabs(c.f - 0.56) < 1e-6 && c.mode == 2,
              "dl_ctl_update_ex applies 12%% ramp: f=%.3f mode=%d", c.f, c.mode);
        dl_ctl_update_ex(&c, &mcfg, 80.0, 9000.0, 0, 20.0, 1.12);
        CHECK(fabs(dl_start_ds_min(&c, 80.0, 20.0) - 20.0) < 1e-6 && c.mode == 1,
              "dl_ctl_update_ex clamps step-down to min_ds=20: ds=%.2f", dl_start_ds_min(&c, 80.0, 20.0));

        /* Manual anti-windup holds static floor even with custom min_ds=16 and ramp=1.10 */
        dl_ctl_reset(&c);
        c.f = 1.0;
        c.aw_ref_v1 = 80.0;
        c.aw_ref_stress = 300.0;
        c.f = 0.50; /* 40 deg/s (-50% speed drop) */
        dl_ctl_update_auto_ex(&c, &mcfg, 80.0, 3400.0, 0, 300.0, 10.0, 32.0, 1, 16.0, 1.10);
        CHECK(c.aw_active == 1 && dl_start_ds_min(&c, 80.0, 16.0) >= 31.9,
              "dl_ctl_update_auto_ex triggers anti-windup floor: aw=%d ds=%.2f", c.aw_active, dl_start_ds_min(&c, 80.0, 16.0));
    }

    /* 15: dl_ctl_hold_ramp rollback, hold window, probe cancellation, safety step-down, and _ex path */
    {
        struct dl_cfg hcfg = {1, 3000, 1, 1};
        struct dl_ctl h;
        dl_ctl_reset(&h);
        h.f = 0.50;
        dl_ctl_update_auto(&h, &hcfg, 80.0, 1000.0, 0, 300.0, 8.0, 32.0, 1);
        CHECK(h.mode == 2 && h.f > 0.50 && fabs(h.prev_f - 0.50) < 1e-6,
              "pre-hold ramp occurred: mode=%d f=%.3f prev=%.3f", h.mode, h.f, h.prev_f);
        dl_ctl_hold_ramp(&h, 4);
        CHECK(fabs(h.f - 0.50) < 1e-6 && h.mode == 0 && h.ramp_hold == 4,
              "hold_ramp rolled back to prev_f: f=%.3f mode=%d hold=%d", h.f, h.mode, h.ramp_hold);
        for (int i = 0; i < 4; i++) {
            dl_ctl_update_auto(&h, &hcfg, 80.0, 1000.0, 0, 300.0, 8.0, 32.0, 1);
            CHECK(fabs(h.f - 0.50) < 1e-6 && h.mode == 0,
                  "auto hold layer %d blocked ramp: f=%.3f mode=%d", i + 1, h.f, h.mode);
        }
        dl_ctl_update_auto(&h, &hcfg, 80.0, 1000.0, 0, 300.0, 8.0, 32.0, 1);
        CHECK(h.f > 0.50 && h.mode == 2,
              "auto resumed ramp after hold expired: f=%.3f mode=%d", h.f, h.mode);

        /* Cancels as_rem probe restore while held */
        dl_ctl_reset(&h);
        h.f = 0.40;
        h.as_rem = 2;
        h.as_saved_f = 1.0;
        dl_ctl_hold_ramp(&h, 2);
        CHECK(h.as_rem == 0 && h.as_saved_f == 0.0, "hold_ramp cleared probe restore");
        dl_ctl_update_auto(&h, &hcfg, 80.0, 1000.0, 0, 300.0, 8.0, 32.0, 1);
        CHECK(fabs(h.f - 0.40) < 1e-6 && h.mode == 0, "probe restore stayed blocked: f=%.3f", h.f);

        /* Never blocks downward safety step (peak_g > lim) */
        dl_ctl_hold_ramp(&h, 3);
        dl_ctl_update_auto(&h, &hcfg, 80.0, 6000.0, 0, 300.0, 8.0, 32.0, 0);
        CHECK(h.f < 0.40 && h.mode == 1, "safety step-down still active while held: f=%.3f mode=%d", h.f, h.mode);

        /* dl_ctl_update_ex also honors ramp_hold */
        dl_ctl_reset(&h);
        h.f = 0.50;
        dl_ctl_hold_ramp(&h, 2);
        for (int i = 0; i < 2; i++) {
            dl_ctl_update_ex(&h, &hcfg, 80.0, 1000.0, 0, 10.0, 1.08);
            CHECK(fabs(h.f - 0.50) < 1e-6 && h.mode == 0,
                  "manual hold layer %d blocked ramp: f=%.3f mode=%d", i + 1, h.f, h.mode);
        }
        dl_ctl_update_ex(&h, &hcfg, 80.0, 1000.0, 0, 10.0, 1.08);
        CHECK(h.f > 0.50 && h.mode == 2,
              "manual resumed ramp after hold expired: f=%.3f mode=%d", h.f, h.mode);
    }

    /* 14: v2.1 post-raft climb recovery to static_floor_ds & per-preset band_lo_hi / step_up */
    {
        struct dl_ctl p;
        struct dl_cfg pcfg = {1, 8000, 1, 1};
        /* A) Trapped at 25 deg/s (f=0.25 of 100) after raft with mild peak 1.05*lim -> climbs to static_floor 40 deg/s */
        dl_ctl_reset(&p);
        p.f = 0.25;
        dl_ctl_update_auto_ex2(&p, &pcfg, 100.0, 8400.0, 0, 300.0, 10.0, 40.0, 1, 10.0, 1.12, 0.90);
        CHECK(p.f > 0.25 && p.f <= 0.40 && p.mode == 2 && p.aw_active == 1,
              "post-raft climb recovery ramps toward static_floor: f=%.3f mode=%d aw=%d", p.f, p.mode, p.aw_active);
        /* B) Real overload (> 1.08*lim = 8640 g) STILL brakes even below static_floor */
        dl_ctl_update_auto_ex2(&p, &pcfg, 100.0, 9500.0, 0, 300.0, 10.0, 40.0, 1, 10.0, 1.12, 0.90);
        CHECK(p.mode == 1, "real overload >1.08*lim still brakes: f=%.3f mode=%d", p.f, p.mode);
        /* C) Fast band_lo_hi = 0.90 ramps at 86% lim (6880 g) when f >= 0.70, while Delicate 0.82 holds */
        dl_ctl_reset(&p);
        p.f = 0.78;
        dl_ctl_update_auto_ex2(&p, &pcfg, 128.0, 6880.0, 0, 300.0, 12.0, 51.2, 1, 10.0, 1.12, 0.90);
        CHECK(p.f > 0.78 && p.mode == 2, "Fast band_lo=0.90 ramps at 86%% lim: f=%.3f mode=%d", p.f, p.mode);
        dl_ctl_reset(&p);
        p.f = 0.78;
        dl_ctl_update_auto_ex2(&p, &pcfg, 72.0, 6880.0, 0, 300.0, 12.0, 28.8, 1, 10.0, 1.06, 0.82);
        CHECK(fabs(p.f - 0.78) < 1e-6 && p.mode == 0, "Delicate band_lo=0.82 holds at 86%% lim: f=%.3f mode=%d", p.f, p.mode);
    }

    printf(fails ? "%d FAILED\n" : "all sgdl tests passed\n", fails);
    return fails != 0;
}
