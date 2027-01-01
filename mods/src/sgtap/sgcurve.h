/*
 * sgcurve.h - Lightweight 40 Hz Force Waveform Anomaly Scanner (telemetry & closed-loop feedback).
 *
 * Pure, allocation-free C (no libm, no app memory pointers, glibc 2.28-safe).
 * #included by sgtap.c after sgauto.h and unit-tested standalone on host (sgcurvetest.c).
 *
 * Measures per-layer waveform shape metrics across Release F(theta) and Retract/Wait:
 *   - 40-bin angular peel profile (0..140 deg, 3.5 deg/bin) + rolling EMA baseline
 *   - Peel work integral: work_gdeg = integral(max(0, F(theta)) d_theta) in g*deg
 *   - Shape correlation:  shape_r   = Pearson r (0..100%) vs rolling EMA baseline
 *   - Mechanical chatter: chatter_g = oscillation-only |d2| (slope reversals minus main peak)
 *   - Suction/FEP plateau: plateau_deg = longest contiguous span >= 80% of peak
 *   - Return double-peak ("M"): wait_peaks = distinct hydraulic squish peaks in Wait
 *
 * Logs to peel_log.csv, exports live.json ("curve") for WebGUI visualization, and feeds
 * debounced M-peak / Plateau / Chatter flags into Full Auto Tilt Control (sgauto_update_wave).
 */
#ifndef SGCURVE_H
#define SGCURVE_H

#include <string.h>

#define SGCURVE_BINS        40
#define SGCURVE_MAX_DEG     140.0
#define SGCURVE_BIN_DEG     (SGCURVE_MAX_DEG / (double)SGCURVE_BINS) /* 3.5 deg */

#define SGCURVE_WBINS       35
#define SGCURVE_WBIN_MS     100   /* 100 ms/bin -> covers the peak counter from -250 to +3200 ms */
#define SGCURVE_WPRE_MS     250   /* pre-wait lead matching sgwait sq_from (captures retract hydraulic apex) */

#define SGCURVE_F_MPEAK       1   /* Double-peak ("M") hydraulic wave in Retract/Wait */
#define SGCURVE_F_WORK_DROP   2   /* Peel work per cm^2 dropped >45% vs recent EMA on stable RLE */
#define SGCURVE_F_SHAPE_SHIFT 4   /* Release F(theta) shape correlation <72% on stable RLE */
#define SGCURVE_F_CHATTER     8   /* High-frequency oscillation / support-snap spikes on release */
#define SGCURVE_F_PLATEAU     16  /* Flat suction/stretched-FEP plateau >=33 deg at >=80% peak */

struct sgcurve_acc {
    int n;
    int n_d2;
    int n_rev;
    double prev_deg;
    double prev_f;
    double prev2_f;
    double max_deg;
    double work_gdeg;
    double chatter_sum;
    double chatter_max;
    double bins[SGCURVE_BINS];
    int bin_n[SGCURVE_BINS];
};

struct sgcurve_state {
    int layer;
    int valid;
    int flags;                     /* SGCURVE_F_* bitmask for latest layer */
    int shape_r;                   /* 0..100 Pearson match %, -1 if baseline not ready */
    int wait_peaks;                /* 0..N hydraulic peaks in Retract/Wait */
    double work_gdeg;              /* trapezoidal integral of F(theta) d_theta (g*deg) */
    double chatter_g;              /* mean |second difference| during release (g) */
    double plateau_deg;            /* longest span >= 80% peak (deg) */
    double max_deg;                /* max release angle reached on latest layer */
    double cur_bins[SGCURVE_BINS]; /* latest layer 40-bin F(theta) profile (g) */
    int cur_nbins;                 /* number of covered bins on latest layer */

    /* Rolling baseline (updated on non-raft layers; resets on big RLE area jumps) */
    double ema_bins[SGCURVE_BINS];
    int ema_nbins;
    int ema_n;
    double work_ema;               /* EMA of work_gdeg / cm^2 */
    int work_n;
    double chatter_ema;            /* EMA of chatter_g on clean non-raft layers */
    int chatter_n;
    double prev_cm2;
};

static double sgcurve_sqrt(double x)
{
    double r, scale = 1.0;
    if (x <= 0.0)
        return 0.0;
    while (x > 4.0) {
        x *= 0.25;
        scale *= 2.0;
    }
    while (x < 0.25) {
        x *= 4.0;
        scale *= 0.5;
    }
    r = 0.5 * (1.0 + x);
    for (int i = 0; i < 8; i++)
        r = 0.5 * (r + x / r);
    return r * scale;
}

static void sgcurve_acc_reset(struct sgcurve_acc *a)
{
    memset(a, 0, sizeof *a);
}

static void sgcurve_state_reset(struct sgcurve_state *st)
{
    memset(st, 0, sizeof *st);
    st->shape_r = -1;
}

/* Feed one 40 Hz sample during Release: force_g = positive peel tension (g), deg = crank angle (0..140) */
static void sgcurve_feed(struct sgcurve_acc *a, double force_g, double deg)
{
    double f = force_g > 0.0 ? force_g : 0.0;
    int bi;
    if (deg < 0.0) deg = 0.0;
    if (deg > SGCURVE_MAX_DEG) deg = SGCURVE_MAX_DEG;
    if (a->n > 0) {
        double dd = deg - a->prev_deg;
        if (dd > 0.0 && dd < 45.0)
            a->work_gdeg += 0.5 * (a->prev_f + f) * dd;
        if (a->n >= 2) {
            double df1 = a->prev_f - a->prev2_f;
            double df2 = f - a->prev_f;
            /* Count only true slope-reversing zig-zags using symmetric reversal amplitude
             * 2*min(|df1|,|df2|): identical to |df2-df1| on real oscillation, while preventing
             * a steep post-peel drop hitting a +2..16 g flat-floor tick from inflating chatter. */
            if ((df1 > 0.0 && df2 < 0.0) || (df1 < 0.0 && df2 > 0.0)) {
                double a1 = df1 < 0.0 ? -df1 : df1;
                double a2 = df2 < 0.0 ? -df2 : df2;
                double d2 = 2.0 * (a1 < a2 ? a1 : a2);
                a->chatter_sum += d2;
                if (d2 > a->chatter_max)
                    a->chatter_max = d2;
                a->n_rev++;
            }
            a->n_d2++;
        }
    }
    bi = (int)(deg / SGCURVE_BIN_DEG);
    if (bi < 0) bi = 0;
    if (bi >= SGCURVE_BINS) bi = SGCURVE_BINS - 1;
    if (!a->bin_n[bi] || f > a->bins[bi])
        a->bins[bi] = f;
    a->bin_n[bi]++;
    if (deg > a->max_deg)
        a->max_deg = deg;
    a->prev2_f = a->prev_f;
    a->prev_f = f;
    a->prev_deg = deg;
    a->n++;
}

/* Count distinct positive hydraulic squish peaks in Retract/Wait (hysteresis: >= 80 g drop & rebound).
 * Returns 0 if no peak >= 80 g, 1 for a clean single squish peak, 2+ for double-peak ("M") wave. */
static int sgcurve_count_wait_peaks(const double *g, int n)
{
    const double HYS = 80.0;
    int peaks = 0, state = 0; /* 0 = seeking rise, 1 = on peak/descending, 2 = in valley */
    double cur_hi = 0.0, cur_lo = 0.0;
    if (!g || n <= 0)
        return 0;
    for (int i = 0; i < n; i++) {
        double v = g[i];
        if (state == 0) {
            if (v >= HYS) {
                cur_hi = v;
                peaks = 1;
                state = 1;
            }
        } else if (state == 1) {
            if (v > cur_hi) {
                cur_hi = v;
            } else if (v <= cur_hi - HYS) {
                cur_lo = v;
                state = 2;
            }
        } else {
            if (v < cur_lo) {
                cur_lo = v;
            } else if (v >= cur_lo + HYS && v >= HYS) {
                cur_hi = v;
                peaks++;
                state = 1;
            }
        }
    }
    return peaks;
}

/* Downsample Retract/Wait hydraulic squish samples into up to SGCURVE_WBINS (35 x 100 ms) bins.
 * g[i] = positive compression force relative to settled baseline (g), dt_ms[i] = ms since t_lo (wc.us0 - 250 ms).
 * dur_ms = total valid window from t_lo to wait end (clamped to the detector window so bins never bleed into exposure).
 * Uses bin mean for smooth decay & faithful M-peak valleys, preserving exact apex in the peak bin,
 * and linearly interpolates sparse gaps (e.g. 5 Hz UART on 16K). */
static void sgcurve_bin_wait(const double *g, const int *dt_ms, int n, int dur_ms,
                             int *out_bins, int *out_nbins)
{
    double sum[SGCURVE_WBINS], bmax[SGCURVE_WBINS], vals[SGCURVE_WBINS];
    int cnt[SGCURVE_WBINS];
    int cap_ms, cap_bins, last_b = -1, peak_bi = -1;
    double g_peak = 0.0;

    if (!out_bins || !out_nbins)
        return;
    *out_nbins = 0;
    if (!g || !dt_ms || n <= 0)
        return;

    cap_ms = dur_ms;
    if (cap_ms <= 0) return;
    if (cap_ms > SGCURVE_WBINS * SGCURVE_WBIN_MS) cap_ms = SGCURVE_WBINS * SGCURVE_WBIN_MS;
    cap_bins = (cap_ms + SGCURVE_WBIN_MS - 1) / SGCURVE_WBIN_MS;
    if (cap_bins < 1) cap_bins = 1;
    if (cap_bins > SGCURVE_WBINS) cap_bins = SGCURVE_WBINS;

    memset(sum, 0, sizeof sum);
    memset(bmax, 0, sizeof bmax);
    memset(vals, 0, sizeof vals);
    memset(cnt, 0, sizeof cnt);

    for (int i = 0; i < n; i++) {
        int dt = dt_ms[i];
        int bi;
        double f;
        if (dt < 0 || dt >= cap_ms)
            continue;
        bi = dt / SGCURVE_WBIN_MS;
        if (bi < 0 || bi >= cap_bins)
            continue;
        f = g[i] > 0.0 ? g[i] : 0.0;
        if (cnt[bi] == 0 || f > bmax[bi])
            bmax[bi] = f;
        sum[bi] += f;
        cnt[bi]++;
        if (f > g_peak) {
            g_peak = f;
            peak_bi = bi;
        }
        if (bi > last_b)
            last_b = bi;
    }
    if (last_b < 0)
        return;

    for (int i = 0; i <= last_b; i++) {
        if (cnt[i] > 0)
            vals[i] = (i == peak_bi) ? bmax[i] : (sum[i] / (double)cnt[i]);
    }
    for (int i = 0; i <= last_b; i++) {
        if (cnt[i] == 0) {
            int lo = i - 1, hi = i + 1;
            while (hi <= last_b && cnt[hi] == 0)
                hi++;
            if (lo >= 0 && hi <= last_b) {
                double t = (double)(i - lo) / (double)(hi - lo);
                vals[i] = vals[lo] + t * (vals[hi] - vals[lo]);
            } else if (hi <= last_b) {
                vals[i] = vals[hi] * 0.5;
            }
        }
    }
    for (int i = 0; i <= last_b; i++) {
        int v = (int)(vals[i] + 0.5);
        if (v < 0) v = 0;
        if (v > 30000) v = 30000;
        out_bins[i] = v;
    }
    *out_nbins = last_b + 1;
}

static int sgcurve_pearson_pct(const double *a, const double *b, int n)
{
    double ma = 0.0, mb = 0.0, num = 0.0, da2 = 0.0, db2 = 0.0, den, r;
    if (n < 4)
        return -1;
    for (int i = 0; i < n; i++) {
        ma += a[i];
        mb += b[i];
    }
    ma /= (double)n;
    mb /= (double)n;
    for (int i = 0; i < n; i++) {
        double da = a[i] - ma;
        double db = b[i] - mb;
        num += da * db;
        da2 += da * da;
        db2 += db * db;
    }
    den = sgcurve_sqrt(da2) * sgcurve_sqrt(db2);
    if (den < 1e-3)
        return -1;
    r = num / den;
    if (r < 0.0) r = 0.0;
    if (r > 1.0) r = 1.0;
    return (int)(r * 100.0 + 0.5);
}

static void sgcurve_finish(struct sgcurve_state *st, const struct sgcurve_acc *a,
                           int layer1, int in_raft, double cm2, double peak_g, int wait_peaks)
{
    int last_b = -1, fl = 0, r_pct = -1, rle_stable = 0;
    double bins[SGCURVE_BINS], bmax = 0.0, chatter = 0.0, plat_deg = 0.0;
    int run = 0, max_run = 0;

    memset(bins, 0, sizeof bins);
    if (a && a->n > 0) {
        for (int i = 0; i < SGCURVE_BINS; i++) {
            if (a->bin_n[i] > 0) {
                bins[i] = a->bins[i];
                last_b = i;
            }
        }
        /* Linearly interpolate sparse gaps between visited bins up to last_b */
        for (int i = 0; i <= last_b; i++) {
            if (a->bin_n[i] == 0) {
                int lo = i - 1, hi = i + 1;
                while (hi <= last_b && a->bin_n[hi] == 0)
                    hi++;
                if (lo >= 0 && hi <= last_b) {
                    double t = (double)(i - lo) / (double)(hi - lo);
                    bins[i] = bins[lo] + t * (bins[hi] - bins[lo]);
                } else if (hi <= last_b) {
                    bins[i] = bins[hi] * 0.5;
                }
            }
            if (bins[i] > bmax)
                bmax = bins[i];
        }
        if (a->n_d2 > 0 && a->n_rev > 1) {
            double excess = a->chatter_sum - a->chatter_max;
            if (excess > 0.0)
                chatter = excess / (double)a->n_d2;
        }
    }

    if (bmax >= 250.0 && last_b >= 1) {
        double thr = bmax * 0.80;
        for (int i = 0; i <= last_b; i++) {
            if (bins[i] >= thr) {
                run++;
                if (run > max_run) max_run = run;
            } else {
                run = 0;
            }
        }
        plat_deg = (double)max_run * SGCURVE_BIN_DEG;
    }

    if (st->prev_cm2 > 0.1 && cm2 > 0.1) {
        double ratio = cm2 / st->prev_cm2;
        if (ratio >= 0.65 && ratio <= 1.55)
            rle_stable = 1;
        else if (ratio < 0.55 || ratio > 1.80) {
            /* Major geometry transition (e.g. raft -> supports -> solid body): reset baseline */
            st->ema_n = 0;
            st->work_n = 0;
            st->chatter_n = 0;
            st->chatter_ema = 0.0;
        }
    }

    if (wait_peaks >= 2)
        fl |= SGCURVE_F_MPEAK;

    if (!in_raft && a && a->n >= 4 && last_b >= 5) {
        int ncmp = (last_b + 1) < st->ema_nbins ? (last_b + 1) : st->ema_nbins;
        if (st->ema_n >= 3 && ncmp >= 6)
            r_pct = sgcurve_pearson_pct(bins, st->ema_bins, ncmp);
        if (st->ema_n >= 4 && rle_stable && a->n >= 10 && peak_g >= 200.0 && r_pct >= 0 && r_pct < 72)
            fl |= SGCURVE_F_SHAPE_SHIFT;
        if (st->work_n >= 4 && rle_stable && cm2 >= 1.0 && st->work_ema > 200.0) {
            double w_per = a->work_gdeg / cm2;
            if (w_per < st->work_ema * 0.55)
                fl |= SGCURVE_F_WORK_DROP;
        }
        if (a->n_d2 >= 8 && a->n_rev >= 3) {
            double cthr = peak_g * 0.008;
            if (cthr < 14.0) cthr = 14.0;
            if (st->chatter_n >= 4) {
                double ema_thr = st->chatter_ema * 4.5;
                if (ema_thr > cthr) cthr = ema_thr;
            }
            if (chatter > cthr)
                fl |= SGCURVE_F_CHATTER;
        }
        if (a->n >= 10 && peak_g >= 250.0 && plat_deg >= 33.0)
            fl |= SGCURVE_F_PLATEAU;

        /* Update rolling EMA baseline (only on non-raft layers without severe work drop) */
        if (!(fl & SGCURVE_F_WORK_DROP)) {
            if (st->ema_n == 0) {
                memcpy(st->ema_bins, bins, sizeof bins);
                st->ema_nbins = last_b + 1;
            } else {
                int nb = last_b + 1;
                int old_nb = st->ema_nbins;
                if (nb > SGCURVE_BINS) nb = SGCURVE_BINS;
                for (int i = 0; i < nb; i++) {
                    if (i < old_nb)
                        st->ema_bins[i] = 0.75 * st->ema_bins[i] + 0.25 * bins[i];
                    else
                        st->ema_bins[i] = bins[i];
                }
                st->ema_nbins = nb;
            }
            st->ema_n++;
            if (cm2 >= 0.5 && a->work_gdeg > 10.0) {
                double w_per = a->work_gdeg / cm2;
                st->work_ema = (st->work_n == 0) ? w_per : (0.78 * st->work_ema + 0.22 * w_per);
                st->work_n++;
            }
            if (a->n_d2 >= 8 && !(fl & SGCURVE_F_CHATTER)) {
                st->chatter_ema = (st->chatter_n == 0) ? chatter : (0.80 * st->chatter_ema + 0.20 * chatter);
                st->chatter_n++;
            }
        }
    }

    st->layer = layer1;
    st->valid = (a && a->n >= 4) ? 1 : 0;
    st->flags = fl;
    st->shape_r = r_pct;
    st->wait_peaks = wait_peaks;
    st->work_gdeg = a ? a->work_gdeg : 0.0;
    st->chatter_g = chatter;
    st->plateau_deg = plat_deg;
    st->max_deg = a ? a->max_deg : 0.0;
    memcpy(st->cur_bins, bins, sizeof bins);
    st->cur_nbins = last_b + 1;
    if (cm2 > 0.05)
        st->prev_cm2 = cm2;
}

#endif
