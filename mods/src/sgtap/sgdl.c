/*
 * sgdl.c - Dynamic lift start-speed controller: starts each release at a safe adaptive speed
 * and lets the unified peel detector (sgpeel.c) switch to vfast once separation is confirmed.
 *
 * Pure functions, no app memory: #included by sgtap.c before sgpeel.c / sgtilt.c and
 * unit-tested standalone on host (sgdltest.c).
 *
 * Controller (per layer, reset to DL_MIN_DS at every job start):
 *   - Deadband [0.75 * limit .. limit]: holds start speed steady (mode 0, zero sawtooth oscillation).
 *   - Above limit (peak_g > limit): proportional 1-layer step-down f *= clamp(0.88 * limit / peak_g, 0.35, 0.90) (mode 1).
 *   - Below deadband (peak_g < 0.75 * limit):
 *       * real peel (!nopeel): gentle ramp up +6% per layer up to base_ds (mode 2).
 *       * no peel (nopeel, e.g. thin supports below buoyancy floor): caps gentle ramp at 35% of base_ds
 *         (or holds steady once above) so thin support sections do not blindly max out peel speed.
 *   - Feed-forward cross-section area guard (dl_ctl_area, driven by sglayer.c cm^2 before release):
 *       * when lit layer area jumps > 1.8x (and >= 10 cm^2), pre-scales f by sqrt(prev_cm2 / cm2)
 *         before the heavy overhang/body floor peels.
 */
#ifndef SGDL_C
#define SGDL_C

#define DL_MIN_DS      10.0    /* deg/s: lowest safe start speed */
#define DL_BAND_LO     0.75    /* lower edge of steady deadband as fraction of limit */
#define DL_STEP_UP     1.06    /* +6% per layer when peak is below deadband */
#define DL_NOPEEL_CAP  0.35    /* max speed factor f reached on nopeel-only layers */
#define DL_PROP_AIM    0.88    /* proportional step-down target inside deadband (88% of limit) */
#define DL_DROP_MIN    0.35    /* steepest single-layer proportional factor (max -65% cut) */
#define DL_DROP_MAX    0.90    /* gentlest single-layer step-down when peak > limit (at least -10% cut) */

struct dl_cfg {
    int on;        /* 0 = off, 1 = active */
    int limit;     /* max target peel force peak (g, 100..20000, default 2000) */
};

struct dl_ctl {
    double f;          /* start speed factor, 0 < f <= 1 */
    int mode;          /* 0 = steady (in range), 1 = reducing, 2 = raising */
    double prev_cm2;   /* previous decoded layer area (cm^2) for jump feed-forward */
};

static double dl_ctl_sqrt(double x)
{
    double r;
    if (x <= 0.0)
        return 0.0;
    r = x > 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 14; i++)
        r = 0.5 * (r + x / r);
    return r;
}

static int dl_lower_g(int limit)
{
    int low = (int)((double)limit * DL_BAND_LO + 0.5);
    if (low < 50)
        low = 50;
    if (low >= limit)
        low = limit > 1 ? limit - 1 : 1;
    return low;
}

static void dl_ctl_reset(struct dl_ctl *c)
{
    c->f = 0.001;      /* start at DL_MIN_DS (safest speed) and ramp up while peel force stays below limit */
    c->mode = 0;
    c->prev_cm2 = 0.0;
}

/* Start speed (deg/s) for a layer whose release stage-1 speed is base_ds */
static double dl_start_ds(const struct dl_ctl *c, double base_ds)
{
    double v = base_ds * c->f;
    if (base_ds <= DL_MIN_DS)
        return base_ds;
    if (v < DL_MIN_DS)
        v = DL_MIN_DS;
    if (v > base_ds)
        v = base_ds;
    return v;
}

/* Pre-release feed-forward guard from sglayer.c lit area (cm^2):
 * pre-reduces speed before a sudden cross-section expansion (e.g. solid body floor above supports). */
static void dl_ctl_area(struct dl_ctl *c, double base_ds, double cm2)
{
    if (cm2 <= 0.05)
        return;
    if (c->prev_cm2 >= 0.5 && cm2 >= 10.0 && cm2 > c->prev_cm2 * 1.8 && base_ds > DL_MIN_DS) {
        double cur = dl_start_ds(c, base_ds);
        double ratio = dl_ctl_sqrt(c->prev_cm2 / cm2);
        if (ratio < DL_DROP_MIN)
            ratio = DL_DROP_MIN;
        if (ratio < 0.95) {
            c->f = (cur * ratio) / base_ds;
            if (c->f < 0.001)
                c->f = 0.001;
            c->mode = 1;
        }
    }
    c->prev_cm2 = cm2;
}

/* Post-release update: peak_g = positive magnitude of negative peel peak (g); nopeel = 1 if force stayed below floor */
static void dl_ctl_update(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds, double peak_g, int nopeel)
{
    double cur = dl_start_ds(c, base_ds);
    double lim = cfg->limit > 100 ? (double)cfg->limit : 100.0;
    double low = (double)dl_lower_g(cfg->limit);

    c->f = base_ds > 0.0 ? cur / base_ds : 1.0;
    if (peak_g > lim) {
        double ratio = (DL_PROP_AIM * lim) / peak_g;
        if (ratio < DL_DROP_MIN)
            ratio = DL_DROP_MIN;
        if (ratio > DL_DROP_MAX)
            ratio = DL_DROP_MAX;
        c->f *= ratio;
        c->mode = 1;
    } else if (nopeel) {
        if (c->f < DL_NOPEEL_CAP) {
            c->f *= DL_STEP_UP;
            if (c->f > DL_NOPEEL_CAP)
                c->f = DL_NOPEEL_CAP;
            c->mode = 2;
        } else {
            c->mode = 0;
        }
    } else if (peak_g < low) {
        if (c->f < 1.0) {
            c->f *= DL_STEP_UP;
            c->mode = 2;
        } else {
            c->mode = 0;
        }
    } else {
        /* Inside [low .. lim] target band: hold steady without oscillating */
        c->mode = 0;
    }
    if (c->f > 1.0) {
        c->f = 1.0;
        if (c->mode == 2)
            c->mode = 0;
    }
    if (c->f < 0.001)
        c->f = 0.001;
}

#endif
