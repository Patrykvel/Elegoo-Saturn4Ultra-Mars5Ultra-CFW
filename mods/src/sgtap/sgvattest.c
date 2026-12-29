/*
 * sgvattest.c - Host unit tests for sgvat_ctl.h (Vat Debris Test viscous relaxation & verdict logic).
 * Build & run:
 *   gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgvattest mods/src/sgtap/sgvattest.c -lm && /tmp/sgvattest
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sgvat_ctl.h"

static int fail_n = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        fail_n++; \
    } \
} while (0)

static void test_viscous_relax_and_stepdown(void)
{
    float spd = 0.0f;
    const char *v = NULL;
    /* OriginalTy report #1: 24C viscous resin, ~960 g peak at Z=3.50 mm (dz=+3.10 mm), relaxes to 140 g on stop */
    CHECK(vat_eval_hold(2, 3.10, 960.0, 140.0, 40.0, 0, 0, 12000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_RETRY,
          "first viscous stop retries");
    CHECK(spd == VAT_PROBE_SLOW_SPD, "first viscous retry slows to 0.2 mm/s");

    /* OriginalTy report #2: at Z=1.66 mm (dz=+1.26 mm), gap is 2.5x smaller -> slower drainage.
     * At 0.8 s (tick 16), force has only dropped 960 -> 580 g, still falling 45 g / 0.2 s -> extend hold! */
    CHECK(vat_hold_should_extend(2, 1.26, 960.0, 580.0, 45.0, 1, VAT_HOLD_MIN_TICKS) == 1,
          "narrow-gap viscous drainage extends hold past 0.8 s");
    /* At 1.4 s (tick 28), force crosses 460 g (<= 50%) -> stop extending and step down to 0.1 mm/s */
    CHECK(vat_hold_should_extend(2, 1.26, 960.0, 460.0, 35.0, 1, 28) == 0,
          "hold stops extending once viscous relax confirmed");
    CHECK(vat_eval_hold(2, 1.26, 960.0, 460.0, 35.0, 1, 0, 28000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_RETRY,
          "second viscous stop retries");
    CHECK(spd == VAT_PROBE_MIN_SPD, "second viscous retry slows to 0.1 mm/s");

    /* Ultra-thick resin at 2.5 s max hold: dropped 960 -> 560 g (>35% drop) while still draining -> viscous */
    CHECK(vat_eval_hold(2, 1.10, 960.0, 560.0, 18.0, VAT_VISC_PAUSE_MAX, 1, 80000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "exhausted viscous retries finishes");
    CHECK(strcmp(v, "viscous") == 0, "exhausted viscous retries reports viscous");

    /* Timeout budget exceeded during viscous relax -> "viscous" */
    CHECK(vat_eval_hold(2, 1.20, 950.0, 190.0, 20.0, 1, 0, VAT_TEST_MAX_MS, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "viscous timeout finishes");
    CHECK(strcmp(v, "viscous") == 0, "viscous timeout reports viscous");
}

static void test_solid_debris_immediate_stop(void)
{
    float spd = 0.0f;
    const char *v = NULL;
    /* Solid debris at +3.10 mm: peak 960 g, flat at 820 g (recent_drop 4 g) -> does NOT extend, immediate debris */
    CHECK(vat_hold_should_extend(2, 3.10, 960.0, 820.0, 4.0, 0, VAT_HOLD_MIN_TICKS) == 0,
          "rigid debris does not extend hold");
    CHECK(vat_eval_hold(2, 3.10, 960.0, 820.0, 4.0, 0, 0, 12000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "rigid debris stops immediately");
    CHECK(strcmp(v, "debris") == 0, "rigid debris verdict");

    /* Rigid debris even AFTER an earlier viscous pause: flat at 780 g -> does NOT extend, immediate debris */
    CHECK(vat_hold_should_extend(2, 1.26, 960.0, 780.0, 5.0, 1, VAT_HOLD_MIN_TICKS) == 0,
          "rigid debris after viscous pause does not extend");
    CHECK(vat_eval_hold(2, 1.26, 960.0, 780.0, 5.0, 1, 0, 25000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "rigid debris after viscous pause stops immediately");
    CHECK(strcmp(v, "debris") == 0, "rigid debris after viscous pause verdict");

    /* Slight elevation (0.60 mm) with rigid contact -> warn */
    CHECK(vat_eval_hold(2, 0.60, 950.0, 800.0, 3.0, 0, 0, 16000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "elevated rigid contact finishes");
    CHECK(strcmp(v, "warn") == 0, "elevated rigid contact reports warn");
}

static void test_clean_bottom_and_fast_or_hw_triggers(void)
{
    float spd = 0.0f;
    const char *v = NULL;
    /* Clean bottom after viscous retries */
    CHECK(vat_eval_hold(2, 0.12, 950.0, 840.0, 5.0, 2, 0, 32000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "clean bottom finishes");
    CHECK(strcmp(v, "clean") == 0, "clean bottom verdict");

    /* Fast-approach real stuck print (kind == 1): stays loaded -> immediate debris */
    CHECK(vat_eval_hold(1, 18.0, 1100.0, 650.0, 5.0, 0, 0, 5000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "fast approach solid hit stops immediately");
    CHECK(strcmp(v, "debris") == 0, "fast approach solid hit verdict");

    /* Fast-approach open-resin splash (kind == 1): drops < 200 g -> steps down to gentle probe */
    CHECK(vat_eval_hold(1, 13.0, 700.0, 80.0, 60.0, 0, 0, 5000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_RETRY,
          "fast approach splash retries gently");
    CHECK(spd == VAT_PROBE_SPD, "fast approach splash uses normal probe speed");

    /* Hardware Z trigger (kind == 4): never retried */
    CHECK(vat_eval_hold(4, 2.50, 950.0, 100.0, 80.0, 0, 0, 10000, VAT_TEST_MAX_MS, &spd, &v) == VAT_ACT_DONE,
          "hardware trigger stops immediately");
    CHECK(strcmp(v, "debris") == 0, "hardware trigger verdict");
}

static void test_level_guard_two_zone(void)
{
    int ht = 0, pt = 0;
    double pk = 0.0;
    /* OriginalTy report: KorokDiorama-figures at Z=1.30 mm (dz=+0.90 mm), 1875 g viscous+spring load -> must NOT trip */
    for (int i = 0; i < 40; i++) {
        CHECK(vat_lvl_guard_step(0.90, 1875.0, &ht, &pt, &pk) == 0,
              "1875 g at +0.90 mm viscous spring onset does not false-trip");
    }

    /* Real 1.2 mm solid chunk at +0.90 mm hitting 3300 g -> trips on 2nd tick (0.10 s hard impact) */
    CHECK(vat_lvl_guard_step(0.90, 3300.0, &ht, &pt, &pk) == 0, "hard impact tick 1");
    CHECK(vat_lvl_guard_step(0.90, 3350.0, &ht, &pt, &pk) == 2, "hard impact tick 2 trips");

    /* Tall 2.5 mm fallen support in high zone (dz=+2.10 mm) at 1900 g sustained 1.20 s -> trips */
    ht = pt = 0;
    pk = 0.0;
    int tripped = 0;
    for (int i = 0; i < VAT_G_LVL_TICKS; i++)
        tripped = vat_lvl_guard_step(2.10, 1900.0, &ht, &pt, &pk);
    CHECK(tripped == 1, "tall solid debris at +2.10 mm sustained 1.20 s trips");

    /* Sawtooth viscous spike in high zone (drops >15% & >=250 g every 0.8 s) -> resets, no false trip */
    ht = pt = 0;
    pk = 0.0;
    for (int cycle = 0; cycle < 3; cycle++) {
        for (int i = 0; i < 14; i++)
            CHECK(vat_lvl_guard_step(1.80, 2100.0, &ht, &pt, &pk) == 0, "high-zone spike rise");
        CHECK(vat_lvl_guard_step(1.80, 1750.0, &ht, &pt, &pk) == 0, "high-zone spike relax resets");
    }
}

int main(void)
{
    test_viscous_relax_and_stepdown();
    test_solid_debris_immediate_stop();
    test_clean_bottom_and_fast_or_hw_triggers();
    test_level_guard_two_zone();
    if (fail_n) {
        fprintf(stderr, "sgvattest: %d failure(s)\n", fail_n);
        return 1;
    }
    printf("sgvattest: all passed\n");
    return 0;
}
