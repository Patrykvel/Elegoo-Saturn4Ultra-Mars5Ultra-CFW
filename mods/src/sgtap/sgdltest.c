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

    printf(fails ? "%d FAILED\n" : "all sgdl tests passed\n", fails);
    return fails != 0;
}
