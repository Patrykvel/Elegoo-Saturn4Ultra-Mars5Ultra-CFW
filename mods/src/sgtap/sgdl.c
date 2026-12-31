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
    int auto_slow; /* 0 = off, 1 = Auto-Slow on geometry jump (default 1) */
    int suction;   /* 0 = off, 1 = Suction Cup Protection (default 1) */
};

struct dl_ctl {
    double f;          /* start speed factor, 0 < f <= 1 */
    int mode;          /* 0 = steady (in range), 1 = reducing, 2 = raising, 3 = auto-slow */
    double prev_cm2;   /* previous decoded layer area (cm^2) for jump feed-forward */
    double prev_eff;   /* previous monolith-weighted effective area (cm^2) */
    double prev_chord; /* previous area-weighted chord width (mm) */
    double prev_cav;   /* previous decoded max closed cavity area (cm^2) */
    int prev_layer;    /* 1-based layer number last latched (guards against N+1 pre-upload) */
    int as_rem;        /* remaining Auto-Slow layers (3 on jump layer, 2/1 tail, 0 off) */
    double as_saved_f; /* saved speed factor f before Auto-Slow / base_ds handoff (restored on early-exit) */
    double prev_base_ds; /* previous layer's stage-1 release speed (deg/s) for N+1 soft-handoff */
    double aw_ref_v1;    /* Full Auto Physics v2 anti-windup reference speed (deg/s) */
    double aw_ref_stress;/* Full Auto Physics v2 anti-windup reference stress (g/cm^2) */
    int aw_active;       /* 1 if static-adhesion anti-windup floor held speed on last update */
    int ramp_hold;       /* >0: block upward ramp / probe restore after WORK_DROP/SHAPE_SHIFT/CHATTER */
    double prev_f;       /* f before last update (allows rollback if sp_finish flags damage) */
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
    c->prev_eff = 0.0;
    c->prev_chord = 0.0;
    c->prev_cav = 0.0;
    c->prev_layer = 0;
    c->as_rem = 0;
    c->as_saved_f = 0.0;
    c->prev_base_ds = 0.0;
    c->aw_ref_v1 = 0.0;
    c->aw_ref_stress = 0.0;
    c->aw_active = 0;
    c->ramp_hold = 0;
    c->prev_f = 0.0;
}

static void __attribute__((unused)) dl_ctl_hold_ramp(struct dl_ctl *c, int layers)
{
    if (!c)
        return;
    if (c->mode == 2 && c->prev_f > 0.0 && c->prev_f < c->f) {
        c->f = c->prev_f;
        c->mode = 0;
    }
    c->as_rem = 0;
    c->as_saved_f = 0.0;
    if (layers > c->ramp_hold)
        c->ramp_hold = layers;
}

/* Start speed (deg/s) with custom minimum floor [DL_MIN_DS..40.0] */
static double dl_start_ds_min(const struct dl_ctl *c, double base_ds, double min_ds)
{
    double lo = min_ds < DL_MIN_DS ? DL_MIN_DS : (min_ds > 40.0 ? 40.0 : min_ds);
    double v = base_ds * c->f;
    if (base_ds <= lo)
        return base_ds;
    if (v < lo)
        v = lo;
    if (v > base_ds)
        v = base_ds;
    return v;
}

/* Start speed (deg/s) for a layer whose release stage-1 speed is base_ds */
static double dl_start_ds(const struct dl_ctl *c, double base_ds)
{
    return dl_start_ds_min(c, base_ds, DL_MIN_DS);
}

/* Pre-release geometry feed-forward & Auto-Slow on supports -> solid transitions:
 *   - Uses exact connected-island effective area eff = max_isl + 0.25 * (cm2 - max_isl) when
 *     max_island_cm2 is available (falling back to monolith-weighted cm2 * (0.25 + 0.75 * mono))
 *     so pure support-forest growth never triggers false slowdowns while narrow vertical solid
 *     ribs and body floors trigger regardless of X/Y orientation.
 *   - Auto-Slow (cfg->auto_slow == 1, layer1 > base_layers): on a real jump (eff delta >= 5 cm^2,
 *     ratio > 1.8x, solid island >= 2.0 cm^2 or chord >= 5 mm), surgically lowers ONLY start_ds
 *     (~20 deg/s) for up to 3 layers while keeping vfast, Dynamic Tilt stop, and full return speed.
 *   - Early-exit in dl_ctl_update() immediately cancels the remaining tail if peak_g < 55% of limit. */
static void dl_ctl_geom_cav(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds,
                            int layer1, int base_layers, double cm2, double chord_mm, double mono,
                            double max_island_cm2, int island_count,
                            double max_cav_cm2, int suction_state)
{
    double eff, ref_prev;
    int handoff = 0, solid_ok, precut_ok;
    (void)island_count;
    if (layer1 > 0 && layer1 == c->prev_layer)
        return;
    /* 1-layer soft-handoff when stage-1 speed jumps up >22% (e.g. L <= N -> L > N or GUI speed increase;
     * threshold 1.22 avoids false mode=3 blips when a 0.85x waveform correction clears):
     * preserve continuous start_ds for 1 probe layer; dl_ctl_update() unlocks saved f immediately
     * if peak_g < 55% of limit (supports/light peel), or keeps closed-loop control if heavy. */
    if (c->prev_base_ds > 0.0 && base_ds > c->prev_base_ds * 1.22 && base_ds > DL_MIN_DS) {
        double cur_ds = dl_start_ds(c, c->prev_base_ds);
        double old_f = c->f;
        double new_f = cur_ds / base_ds;
        if (new_f < 0.001)
            new_f = 0.001;
        if (new_f < c->f) {
            if (c->as_rem == 0)
                c->as_saved_f = old_f;
            if (c->as_rem < 1)
                c->as_rem = 1;
            c->f = new_f;
            c->mode = 3;
            handoff = 1;
        }
    }
    if (base_ds > 0.0)
        c->prev_base_ds = base_ds;
    if (cm2 <= 0.05) {
        c->prev_cav = 0.0;
        if (layer1 > 0)
            c->prev_layer = layer1;
        return;
    }
    if (mono < 0.0) mono = 0.0;
    if (mono > 1.0) mono = 1.0;
    if (max_island_cm2 > 0.0) {
        double max_i = max_island_cm2 > cm2 ? cm2 : max_island_cm2;
        eff = max_i + 0.25 * (cm2 - max_i);
        solid_ok = max_i >= 2.0;
        precut_ok = max_i >= 1.5;
    } else {
        eff = cm2 * (0.25 + 0.75 * mono);
        solid_ok = chord_mm >= 5.0;
        precut_ok = chord_mm >= 4.0;
    }
    ref_prev = c->prev_eff > 1.0 ? c->prev_eff : 1.0;

    if (cfg && cfg->suction && suction_state == 2 && max_cav_cm2 >= 0.5 &&
        (layer1 <= 0 || layer1 > base_layers) && base_ds > DL_MIN_DS) {
        /* Confirmed active suction cup: cap start_ds <= 20 deg/s while vacuum persists without
         * ratcheting below 20 deg/s each layer (normal DL still steps lower if peak_g > limit). */
        double tgt_ds = 20.0;
        double tgt_f;
        if (tgt_ds < DL_MIN_DS)
            tgt_ds = DL_MIN_DS;
        tgt_f = tgt_ds / base_ds;
        if (tgt_f < c->f)
            c->f = tgt_f;
        if (c->f < 0.001)
            c->f = 0.001;
        c->as_rem = 0;
        c->as_saved_f = 0.0;
        c->mode = 3;
    } else if (cfg && cfg->auto_slow && (layer1 <= 0 || layer1 > base_layers) &&
               c->prev_cm2 >= 0.05 && base_ds > DL_MIN_DS &&
               (eff - c->prev_eff >= 5.0) && (eff > ref_prev * 1.8) && solid_ok) {
        double cur = dl_start_ds(c, base_ds);
        double cur_f = cur / base_ds;
        double tgt_ds = 20.0;
        double tgt_f;
        if (cur * 0.50 < tgt_ds)
            tgt_ds = cur * 0.50;
        if (tgt_ds < DL_MIN_DS)
            tgt_ds = DL_MIN_DS;
        tgt_f = tgt_ds / base_ds;
        if (c->as_rem == 0)
            c->as_saved_f = cur_f;
        c->as_rem = 3;
        if (tgt_f < c->f)
            c->f = tgt_f;
        if (c->f < 0.001)
            c->f = 0.001;
        c->mode = 3;
    } else if (!handoff && cfg && cfg->suction && cfg->auto_slow &&
               (layer1 <= 0 || layer1 > base_layers) && base_ds > DL_MIN_DS &&
               max_cav_cm2 >= 1.5 && c->prev_cav < 0.5 && c->as_rem == 0) {
        /* First layer of a newly closed >= 1.5 cm^2 cavity: gentle 1-layer probe slowdown.
         * If the hollow part is properly vented (light peel < 55% limit), dl_ctl_update()
         * immediately restores as_saved_f on the next layer with zero ongoing slowdown. */
        double cur = dl_start_ds(c, base_ds);
        double cur_f = cur / base_ds;
        double tgt_ds = 20.0;
        double tgt_f;
        if (cur * 0.50 < tgt_ds)
            tgt_ds = cur * 0.50;
        if (tgt_ds < DL_MIN_DS)
            tgt_ds = DL_MIN_DS;
        tgt_f = tgt_ds / base_ds;
        if (tgt_f < c->f) {
            c->as_saved_f = cur_f;
            c->as_rem = 1;
            c->f = tgt_f;
            if (c->f < 0.001)
                c->f = 0.001;
            c->mode = 3;
        }
    } else if (!handoff && c->as_rem > 0 && c->as_saved_f > 0.0 && base_ds > DL_MIN_DS) {
        /* Gentle recovery on tail layers N+1 (70%) and N+2 (85%) if early-exit did not cancel */
        double cap = c->as_saved_f * (c->as_rem == 2 ? 0.70 : 0.85);
        if (cap > c->f)
            c->f = cap;
        if (c->f > 1.0)
            c->f = 1.0;
        c->mode = 3;
    } else if (c->prev_eff >= 0.5 && eff >= 8.0 && eff > c->prev_eff * 1.8 &&
               precut_ok && base_ds > DL_MIN_DS) {
        double cur = dl_start_ds(c, base_ds);
        double ratio = dl_ctl_sqrt(c->prev_eff / eff);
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
    c->prev_eff = eff;
    c->prev_chord = chord_mm;
    c->prev_cav = max_cav_cm2;
    if (layer1 > 0)
        c->prev_layer = layer1;
}

/* Full Auto Physics v2 geometry feed-forward:
 *   - Keeps stage-1 soft-handoff (>22% jump), confirmed suction cap (<= 20 deg/s),
 *     Auto-Slow 3-layer solid-jump guard, and tail recovery.
 *   - Omits legacy fixed-gram sqrt(prev_eff/eff) precut (lim_eff already scales with area)
 *     and omits blind 1-layer slowdown on unconfirmed/vented cavities (suction_state < 2). */
static void dl_ctl_geom_auto(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds,
                             int layer1, int base_layers, double cm2, double chord_mm, double mono,
                             double max_island_cm2, int island_count,
                             double max_cav_cm2, int suction_state)
{
    double eff, ref_prev;
    int handoff = 0, solid_ok;
    (void)island_count;
    if (layer1 > 0 && layer1 == c->prev_layer)
        return;
    if (c->prev_base_ds > 0.0 && base_ds > c->prev_base_ds * 1.22 && base_ds > DL_MIN_DS) {
        double cur_ds = dl_start_ds(c, c->prev_base_ds);
        double old_f = c->f;
        double new_f = cur_ds / base_ds;
        if (new_f < 0.001)
            new_f = 0.001;
        if (new_f < c->f) {
            if (c->as_rem == 0)
                c->as_saved_f = old_f;
            if (c->as_rem < 1)
                c->as_rem = 1;
            c->f = new_f;
            c->mode = 3;
            handoff = 1;
        }
    }
    if (base_ds > 0.0)
        c->prev_base_ds = base_ds;
    if (cm2 <= 0.05) {
        c->prev_cav = 0.0;
        if (layer1 > 0)
            c->prev_layer = layer1;
        return;
    }
    if (mono < 0.0) mono = 0.0;
    if (mono > 1.0) mono = 1.0;
    if (max_island_cm2 > 0.0) {
        double max_i = max_island_cm2 > cm2 ? cm2 : max_island_cm2;
        eff = max_i + 0.25 * (cm2 - max_i);
        solid_ok = max_i >= 2.0;
    } else {
        eff = cm2 * (0.25 + 0.75 * mono);
        solid_ok = chord_mm >= 5.0;
    }
    ref_prev = c->prev_eff > 1.0 ? c->prev_eff : 1.0;

    if (cfg && cfg->suction && suction_state == 2 && max_cav_cm2 >= 0.5 &&
        (layer1 <= 0 || layer1 > base_layers) && base_ds > DL_MIN_DS) {
        double tgt_ds = 20.0;
        double tgt_f;
        if (tgt_ds < DL_MIN_DS)
            tgt_ds = DL_MIN_DS;
        tgt_f = tgt_ds / base_ds;
        if (tgt_f < c->f)
            c->f = tgt_f;
        if (c->f < 0.001)
            c->f = 0.001;
        c->as_rem = 0;
        c->as_saved_f = 0.0;
        c->mode = 3;
    } else if (cfg && cfg->auto_slow && (layer1 <= 0 || layer1 > base_layers) &&
               c->prev_cm2 >= 0.05 && base_ds > DL_MIN_DS &&
               (eff - c->prev_eff >= 5.0) && (eff > ref_prev * 1.8) && solid_ok) {
        double cur = dl_start_ds(c, base_ds);
        double cur_f = cur / base_ds;
        double tgt_ds = 20.0;
        double tgt_f;
        if (cur * 0.50 < tgt_ds)
            tgt_ds = cur * 0.50;
        if (tgt_ds < DL_MIN_DS)
            tgt_ds = DL_MIN_DS;
        tgt_f = tgt_ds / base_ds;
        if (c->as_rem == 0)
            c->as_saved_f = cur_f;
        c->as_rem = 3;
        if (tgt_f < c->f)
            c->f = tgt_f;
        if (c->f < 0.001)
            c->f = 0.001;
        c->mode = 3;
    } else if (!handoff && c->as_rem > 0 && c->as_saved_f > 0.0 && base_ds > DL_MIN_DS) {
        double cap = c->as_saved_f * (c->as_rem == 2 ? 0.70 : 0.85);
        if (cap > c->f)
            c->f = cap;
        if (c->f > 1.0)
            c->f = 1.0;
        c->mode = 3;
    }
    c->prev_cm2 = cm2;
    c->prev_eff = eff;
    c->prev_chord = chord_mm;
    c->prev_cav = max_cav_cm2;
    if (layer1 > 0)
        c->prev_layer = layer1;
}

static void __attribute__((unused)) dl_ctl_geom(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds,
                                                int layer1, int base_layers, double cm2, double chord_mm, double mono,
                                                double max_island_cm2, int island_count)
{
    dl_ctl_geom_cav(c, cfg, base_ds, layer1, base_layers, cm2, chord_mm, mono,
                    max_island_cm2, island_count, 0.0, 0);
}

/* Legacy wrapper for host tests / callers without chord or island metrics */
static void __attribute__((unused)) dl_ctl_area(struct dl_ctl *c, double base_ds, double cm2)
{
    dl_ctl_geom_cav(c, NULL, base_ds, 0, 0, cm2, 20.0, 1.0, 0.0, 0, 0.0, 0);
}

/* Post-release update with custom min start speed (deg/s) and light-layer ramp factor [1.04..1.15] */
static void dl_ctl_update_ex(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds,
                             double peak_g, int nopeel, double min_ds, double step_up)
{
    double lo_ds = min_ds < DL_MIN_DS ? DL_MIN_DS : (min_ds > 40.0 ? 40.0 : min_ds);
    double ramp = step_up < 1.04 ? 1.04 : (step_up > 1.15 ? 1.15 : step_up);
    double min_f = (base_ds > 0.0) ? (lo_ds / base_ds) : 0.001;
    double cur = dl_start_ds_min(c, base_ds, lo_ds);
    double lim = cfg->limit > 100 ? (double)cfg->limit : 100.0;
    double low = (double)dl_lower_g(cfg->limit);

    if (min_f > 1.0)
        min_f = 1.0;
    int hold = c->ramp_hold > 0;
    if (c->ramp_hold > 0)
        c->ramp_hold--;
    c->f = base_ds > 0.0 ? cur / base_ds : 1.0;
    c->prev_f = c->f;
    if (c->as_rem > 0) {
        if (hold) {
            c->as_rem = 0;
            c->as_saved_f = 0.0;
        } else if (peak_g < 0.55 * lim) {
            /* Closed-loop early-exit: peel was light despite area jump -> cancel remaining slow layers */
            c->as_rem = 0;
            if (c->as_saved_f > c->f)
                c->f = c->as_saved_f;
            if (c->f > 1.0)
                c->f = 1.0;
            c->as_saved_f = 0.0;
            c->mode = 0;
            return;
        } else if (peak_g >= low) {
            /* Force is already inside or above target band: hand back to closed-loop controller
             * so next layer's Auto-Slow tail recovery never overwrites a proportional step-down. */
            c->as_rem = 0;
            c->as_saved_f = 0.0;
        } else {
            c->as_rem--;
            if (c->as_rem == 0)
                c->as_saved_f = 0.0;
        }
    }
    if (peak_g > lim) {
        double ratio = (DL_PROP_AIM * lim) / peak_g;
        if (ratio < DL_DROP_MIN)
            ratio = DL_DROP_MIN;
        if (ratio > DL_DROP_MAX)
            ratio = DL_DROP_MAX;
        c->f *= ratio;
        if (c->f < min_f)
            c->f = min_f;
        c->mode = 1;
    } else if (nopeel) {
        /* When Auto-Slow is enabled, geometry feed-forward + overhang guard already drop speed
         * before any solid floor/body starts, so thin support layers can ramp up to full base_ds. */
        double np_cap = (cfg && cfg->auto_slow) ? 1.0 : DL_NOPEEL_CAP;
        if (!hold && c->f < np_cap) {
            c->f *= ramp;
            if (c->f > np_cap)
                c->f = np_cap;
            c->mode = 2;
        } else {
            c->mode = 0;
        }
    } else if (peak_g < low) {
        if (!hold && c->f < 1.0) {
            c->f *= ramp;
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
    if (c->f < min_f)
        c->f = min_f;
    if (c->f < 0.001)
        c->f = 0.001;
}

/* Post-release update: peak_g = positive magnitude of negative peel peak (g); nopeel = 1 if force stayed below floor */
static void __attribute__((unused)) dl_ctl_update(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds, double peak_g, int nopeel)
{
    dl_ctl_update_ex(c, cfg, base_ds, peak_g, nopeel, DL_MIN_DS, DL_STEP_UP);
}

/* Full Auto / Manual v2.1 closed-loop update with stress-normalized static-adhesion anti-windup,
 * post-raft climb recovery to static_floor_ds, custom min speed floor, ramp factor, and upper band_lo. */
static void dl_ctl_update_auto_ex2(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds,
                                   double peak_g, int nopeel, double pmin, double eff_cm2,
                                   double static_floor_ds, int clean_aw, double min_ds,
                                   double step_up, double band_lo_hi)
{
    double lo_ds = min_ds < DL_MIN_DS ? DL_MIN_DS : (min_ds > 40.0 ? 40.0 : min_ds);
    double ramp = step_up < 1.04 ? 1.04 : (step_up > 1.15 ? 1.15 : step_up);
    double bhi = band_lo_hi < 0.70 ? 0.70 : (band_lo_hi > 0.94 ? 0.94 : band_lo_hi);
    double cur = dl_start_ds_min(c, base_ds, lo_ds);
    double lim = cfg->limit > 100 ? (double)cfg->limit : 100.0;
    double band_lo = (c->f < 0.70 ? 0.95 : bhi) * lim;
    double cur_stress = (peak_g > pmin && eff_cm2 > 0.0) ? ((peak_g - pmin) / (eff_cm2 > 1.0 ? eff_cm2 : 1.0)) : 0.0;
    double floor_ds = lo_ds;
    double lo_f = (base_ds > 0.0) ? (lo_ds / base_ds) : 0.001;

    if (lo_f > 1.0)
        lo_f = 1.0;
    int hold = c->ramp_hold > 0;
    if (c->ramp_hold > 0)
        c->ramp_hold--;
    c->f = base_ds > 0.0 ? cur / base_ds : 1.0;
    c->prev_f = c->f;
    c->aw_active = 0;
    if (c->as_rem > 0) {
        if (hold) {
            c->as_rem = 0;
            c->as_saved_f = 0.0;
        } else if (peak_g < 0.75 * lim) {
            c->as_rem = 0;
            if (c->as_saved_f > c->f)
                c->f = c->as_saved_f;
            if (c->f > 1.0)
                c->f = 1.0;
            c->as_saved_f = 0.0;
            c->mode = 0;
            return;
        } else if (peak_g >= band_lo) {
            c->as_rem = 0;
            c->as_saved_f = 0.0;
        } else {
            c->as_rem--;
            if (c->as_rem == 0) {
                double saved = c->as_saved_f;
                c->as_saved_f = 0.0;
                if (saved > c->f) {
                    c->f = 0.5 * (c->f + saved);
                    if (c->f > 1.0)
                        c->f = 1.0;
                    c->mode = 2;
                    return;
                }
            }
        }
    }
    if (clean_aw && peak_g > 0.0 && eff_cm2 >= 0.5) {
        if (c->aw_ref_v1 <= 0.0 || c->f >= 0.85) {
            c->aw_ref_v1 = c->aw_ref_v1 <= 0.0 ? cur : (0.70 * c->aw_ref_v1 + 0.30 * cur);
            c->aw_ref_stress = c->aw_ref_stress <= 0.0 ? cur_stress : (0.70 * c->aw_ref_stress + 0.30 * cur_stress);
        }
        if (peak_g > lim && c->aw_ref_v1 > 0.0 && c->aw_ref_stress > 10.0) {
            double spd_drop = (c->aw_ref_v1 - cur) / c->aw_ref_v1;
            double str_drop = (c->aw_ref_stress - cur_stress) / c->aw_ref_stress;
            if (spd_drop >= 0.25 && str_drop < 0.12 && static_floor_ds > floor_ds) {
                floor_ds = static_floor_ds;
                c->aw_active = 1;
            }
        }
    }
    if (peak_g > lim) {
        /* Post-raft static-adhesion climb recovery: when trapped below static_floor_ds on a
         * clean layer with only mild excess (<= 1.08 * lim), climb back toward static_floor_ds
         * instead of stalling at 20-30 deg/s where slowing further cannot reduce static peel. */
        if (clean_aw && !hold && static_floor_ds > lo_ds && cur < static_floor_ds &&
            peak_g <= 1.08 * lim && base_ds > 0.0) {
            double sf_f = static_floor_ds / base_ds;
            if (sf_f > 1.0)
                sf_f = 1.0;
            c->f *= ramp;
            if (c->f > sf_f)
                c->f = sf_f;
            c->aw_active = 1;
            c->mode = 2;
        } else {
            double ratio = (DL_PROP_AIM * lim) / peak_g;
            double min_f = base_ds > 0.0 ? floor_ds / base_ds : 0.001;
            if (ratio < 0.45)
                ratio = 0.45;
            if (ratio > DL_DROP_MAX)
                ratio = DL_DROP_MAX;
            if (min_f > 1.0)
                min_f = 1.0;
            c->f *= ratio;
            if (c->f < min_f)
                c->f = min_f;
            c->mode = 1;
        }
    } else if (nopeel || peak_g < band_lo) {
        if (!hold && c->f < 1.0) {
            c->f *= ramp;
            if (c->f > 1.0)
                c->f = 1.0;
            c->mode = 2;
        } else {
            c->mode = 0;
        }
    } else if (clean_aw && !hold && static_floor_ds > lo_ds && cur < static_floor_ds && base_ds > 0.0) {
        double sf_f = static_floor_ds / base_ds;
        if (sf_f > 1.0)
            sf_f = 1.0;
        c->f *= ramp;
        if (c->f > sf_f)
            c->f = sf_f;
        c->aw_active = 1;
        c->mode = 2;
    } else {
        c->mode = 0;
    }
    if (c->f > 1.0) {
        c->f = 1.0;
        if (c->mode == 2)
            c->mode = 0;
    }
    if (c->f < lo_f)
        c->f = lo_f;
    if (c->f < 0.001)
        c->f = 0.001;
}

/* Backwards-compatible wrapper with default 0.82 upper band_lo */
static void dl_ctl_update_auto_ex(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds,
                                  double peak_g, int nopeel, double pmin, double eff_cm2,
                                  double static_floor_ds, int clean_aw, double min_ds, double step_up)
{
    dl_ctl_update_auto_ex2(c, cfg, base_ds, peak_g, nopeel, pmin, eff_cm2,
                           static_floor_ds, clean_aw, min_ds, step_up, 0.82);
}

/* Full Auto Physics v2 closed-loop update (wrapper using default DL_MIN_DS and 1.08 ramp) */
static void __attribute__((unused)) dl_ctl_update_auto(struct dl_ctl *c, const struct dl_cfg *cfg, double base_ds,
                               double peak_g, int nopeel, double pmin, double eff_cm2,
                               double static_floor_ds, int clean_aw)
{
    dl_ctl_update_auto_ex2(c, cfg, base_ds, peak_g, nopeel, pmin, eff_cm2,
                           static_floor_ds, clean_aw, DL_MIN_DS, 1.08, 0.82);
}

#endif
