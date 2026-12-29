/*
 * sgvat_ctl.h - Pure-C contact classifier & viscous step-down logic for Manual Vat Debris Test.
 * #included by sgvat.c and host-tested by sgvattest.c (no chitu/Linux dependencies).
 *
 * Physics:
 *   During VAT_PROBE (0.6 mm/s), cold/viscous resin produces hydrodynamic squeeze-film force
 *   (Stefan's law: F ~ mu * A * R^2 * v / h^3) that can cross VAT_STOP_G (900 g) several mm
 *   above the vat bottom. When Z stops motionless for VAT_HOLD:
 *     - Solid debris / FEP bottom holds static elastic load (flat within <0.3 s, >= ~60-95% of peak).
 *     - Viscous squeeze film decays as v -> 0; at smaller gaps (1-2 mm) drainage takes 1-2.5 s,
 *       so VAT_HOLD extends dynamically (0.8 -> up to 2.5 s) while force is still actively falling.
 *   On confirmed fluid relaxation above expected bottom, the probe steps down in speed
 *   (0.6 -> 0.2 -> 0.1 mm/s, cutting drag 3x-6x) up to VAT_VISC_PAUSE_MAX times. If all retries
 *   still relax without rigid contact, it reports "viscous" instead of a false "debris" alarm.
 */

#ifndef SGVAT_CTL_H
#define SGVAT_CTL_H

#ifndef VAT_PROBE_SPD
#define VAT_PROBE_SPD         0.6f     /* mm/s initial gentle probe */
#endif
#ifndef VAT_PROBE_SLOW_SPD
#define VAT_PROBE_SLOW_SPD    0.2f     /* mm/s viscous step-down #1 (3x lower drag) */
#endif
#ifndef VAT_PROBE_MIN_SPD
#define VAT_PROBE_MIN_SPD     0.1f     /* mm/s viscous step-down #2+ (6x lower drag) */
#endif
#ifndef VAT_HOLD_MIN_TICKS
#define VAT_HOLD_MIN_TICKS    16       /* 0.8 s minimum motionless hold (solid contact exits here) */
#endif
#ifndef VAT_HOLD_MAX_TICKS
#define VAT_HOLD_MAX_TICKS    50       /* 2.5 s max hold when viscous squeeze film is still draining */
#endif
#ifndef VAT_TEST_WARN_DZ
#define VAT_TEST_WARN_DZ      0.55     /* mm above z_base -> elevated */
#endif
#ifndef VAT_TEST_BAD_DZ
#define VAT_TEST_BAD_DZ       0.75     /* mm above z_base -> debris detected */
#endif
#ifndef VAT_VISC_PAUSE_MAX
#define VAT_VISC_PAUSE_MAX    6        /* max viscous pause-and-step-down retries */
#endif
#ifndef VAT_VISC_DROP_G
#define VAT_VISC_DROP_G       280.0    /* min force drop (g) during motionless hold for fluid relax */
#endif
#ifndef VAT_VISC_RATIO
#define VAT_VISC_RATIO        0.50     /* g_set <= hold_peak * 0.50 -> fluid relax */
#endif
#ifndef VAT_VISC_SET_MAX
#define VAT_VISC_SET_MAX      350.0    /* g_set < 350 g (with >= 280 g drop) -> fluid relax */
#endif
#ifndef VAT_FAST_VISC_SET_MAX
#define VAT_FAST_VISC_SET_MAX 200.0    /* stricter ceiling for fast-approach splash (kind == 1) */
#endif
#ifndef VAT_TEST_MAX_MS
#define VAT_TEST_MAX_MS       120000   /* total test budget for viscous retries (ms) */
#endif

/* Print-start Leveling Guard (ph == 9):
 * Stock auto-leveling compresses the 4 plate springs (~0.75-0.95 mm) to ~8000 g (I205 E),
 * so in cold/viscous resin 1500-2200 g naturally occurs around dz = +0.85..1.25 mm.
 * Split into 2 zones so viscous leveling passes cleanly while debris is still caught early:
 *   - High zone (dz > 1.50 mm): >= 1800 g sustained 1.20 s (no fluid relax) or >= 3200 g (0.10 s)
 *   - Near-bottom transition (0.85 < dz <= 1.50 mm): >= 3200 g fast hard-impact backstop (0.10 s)
 *   - End-of-level (first wait/expo): final zero_machine > z_base + 0.35 mm catches flat debris. */
#ifndef VAT_G_LVL_DZ
#define VAT_G_LVL_DZ          0.85     /* mm above z_base for hard-impact level stop */
#endif
#ifndef VAT_G_LVL_HIGH_DZ
#define VAT_G_LVL_HIGH_DZ     1.50     /* mm above z_base for sustained 1800 g early level stop */
#endif
#ifndef VAT_G_LVL_G
#define VAT_G_LVL_G           1800.0   /* g sustained (1.20 s) in high zone */
#endif
#ifndef VAT_G_LVL_PK
#define VAT_G_LVL_PK          3200.0   /* g hard-impact fast stop (0.10 s) anywhere > 0.85 mm */
#endif
#ifndef VAT_G_LVL_TICKS
#define VAT_G_LVL_TICKS       24       /* 1.20 s at 20 Hz: spans >1 stock 16K leveling step */
#endif

static int vat_lvl_guard_step(double dz, double g_rel,
                              int *hit_ticks, int *pk_ticks, double *hit_peak)
{
    if (dz <= VAT_G_LVL_DZ) {
        *hit_ticks = 0;
        *pk_ticks = 0;
        *hit_peak = 0.0;
        return 0;
    }
    if (g_rel >= VAT_G_LVL_PK) {
        if (++(*pk_ticks) >= 2)
            return 2;
    } else {
        *pk_ticks = 0;
    }
    if (dz > VAT_G_LVL_HIGH_DZ && g_rel >= VAT_G_LVL_G) {
        if (*hit_ticks == 0 || g_rel > *hit_peak)
            *hit_peak = g_rel;
        if (*hit_ticks > 0 && (*hit_peak - g_rel) >= 250.0 && g_rel <= (*hit_peak) * 0.85) {
            *hit_ticks = 0;
            *hit_peak = g_rel;
        } else if (++(*hit_ticks) >= VAT_G_LVL_TICKS) {
            return 1;
        }
    } else {
        *hit_ticks = 0;
        *hit_peak = 0.0;
    }
    return 0;
}

enum vat_hold_act {
    VAT_ACT_DONE  = 0,
    VAT_ACT_RETRY = 1
};

static int vat_is_viscous_relax(int hit_kind, double dz, double hold_peak, double g_set,
                                double recent_drop, int visc_pauses, int at_max_hold)
{
    double drop = hold_peak - g_set;
    if (dz <= VAT_TEST_WARN_DZ)
        return 0;
    if (drop < VAT_VISC_DROP_G)
        return 0;
    if (hit_kind == 2) {
        if (g_set <= hold_peak * VAT_VISC_RATIO || g_set < VAT_VISC_SET_MAX)
            return 1;
        /* After full 2.5 s hold, still actively draining (>= 75 g/s) or confirmed-viscous resin >35% drop */
        if (at_max_hold && (recent_drop >= 15.0 || (visc_pauses > 0 && g_set <= hold_peak * 0.65)))
            return 1;
        return 0;
    }
    if (hit_kind == 1)
        return (g_set < VAT_FAST_VISC_SET_MAX) ? 1 : 0;
    return 0;
}

static int vat_hold_should_extend(int hit_kind, double dz, double hold_peak, double g_set,
                                  double recent_drop, int visc_pauses, int ticks)
{
    if (ticks < VAT_HOLD_MIN_TICKS || ticks >= VAT_HOLD_MAX_TICKS)
        return 0;
    if (dz <= VAT_TEST_WARN_DZ || (hit_kind != 2 && hit_kind != 1))
        return 0;
    if (vat_is_viscous_relax(hit_kind, dz, hold_peak, g_set, recent_drop, visc_pauses, 0))
        return 0; /* already confirmed viscous: step down immediately */
    double min_slope = visc_pauses > 0 ? 15.0 : 25.0; /* g drop over last 0.20 s (75 / 125 g/s) */
    if (recent_drop >= min_slope)
        return 1;
    if (visc_pauses > 0 && (hold_peak - g_set) >= 150.0 && recent_drop >= 10.0)
        return 1;
    return 0;
}

static enum vat_hold_act vat_eval_hold(int hit_kind, double dz, double hold_peak, double g_set,
                                       double recent_drop, int visc_pauses,
                                       int at_max_hold, int elapsed_ms, int max_ms,
                                       float *next_spd, const char **verdict_out)
{
    int visc = vat_is_viscous_relax(hit_kind, dz, hold_peak, g_set, recent_drop, visc_pauses, at_max_hold);
    if (visc && visc_pauses < VAT_VISC_PAUSE_MAX && elapsed_ms < max_ms) {
        if (next_spd) {
            if (hit_kind == 1)
                *next_spd = VAT_PROBE_SPD;
            else
                *next_spd = (visc_pauses == 0) ? VAT_PROBE_SLOW_SPD : VAT_PROBE_MIN_SPD;
        }
        if (verdict_out)
            *verdict_out = "";
        return VAT_ACT_RETRY;
    }
    if (verdict_out) {
        if (visc)
            *verdict_out = "viscous";
        else if (hit_kind == 1 || hit_kind == 4 || dz > VAT_TEST_BAD_DZ)
            *verdict_out = "debris";
        else if (dz > VAT_TEST_WARN_DZ)
            *verdict_out = "warn";
        else
            *verdict_out = "clean";
    }
    return VAT_ACT_DONE;
}

#endif /* SGVAT_CTL_H */
