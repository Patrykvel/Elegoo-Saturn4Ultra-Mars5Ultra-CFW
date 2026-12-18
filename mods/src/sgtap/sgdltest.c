/* host test of sgdl.c: gcc -Wall -Wextra -Werror -o /tmp/sgdltest sgdltest.c && /tmp/sgdltest */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "sgdl.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(void)
{
    struct dl_cfg cfg = {1, 2000, 0};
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

    /* 5: nopeel layers cap gentle ramp at DL_NOPEEL_CAP (35% of base_ds = 31.5 deg/s) instead of maxing out 90 deg/s */
    dl_ctl_reset(&c);
    for (int i = 0; i < 40; i++)
        dl_ctl_update(&c, &cfg, 90.0, 120.0, 1);
    CHECK(fabs(dl_start_ds(&c, 90.0) - 90.0 * DL_NOPEEL_CAP) < 0.05, "nopeel cap %.2f", dl_start_ds(&c, 90.0));
    CHECK(c.mode == 0, "nopeel at cap holds mode 0");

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

    printf(fails ? "%d FAILED\n" : "all sgdl tests passed\n", fails);
    return fails != 0;
}
