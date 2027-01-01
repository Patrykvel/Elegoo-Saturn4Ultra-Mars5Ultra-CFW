/*
 * sgvat.c - Vat Debris Guard (print-start protection) & Vat Debris Test (gentle 20 Hz probe).
 * #included by sgtap.c after sgzmon.c; ticked at 20 Hz from sgwait.c's wait thread (sgvat_idle / sgvat_step).
 *
 * Automatic Z baseline:
 *   Learned automatically as the median of the last <=5 valid zero_machine entries in
 *   <csvdir>/LEVELS.csv (fallback: current machine Z zero I0 A0 Y). Adapts within 3 clean
 *   prints if PFA is replaced or levelling force (I205 E) is changed.
 *
 * Print-start Vat Debris Guard (when enabled via "vatguard 1", persisted in <csvdir>/VATGUARD):
 *   - Calibrate (s_phase_code == 7): refreshes Z_base and captures air tare.
 *   - Probe     (s_phase_code == 8): instant SG_Z_STOP if force >= 600 g (2 ticks) or >= 1200 g spike.
 *   - Heat      (s_phase_code == 11): instant SG_Z_STOP if force >= 1800 g (0.10 s) above Z_base + 10 mm
 *                                     or >= 3200 g (0.10 s) above Z_base + 0.85 mm (filters cold-resin drag).
 *   - Level     (s_phase_code == 9): instant SG_Z_STOP if force >= 1800 g sustained (1.20 s, filters
 *                                    cold-resin spikes) while Z > Z_base + 1.50 mm, or >= 3200 g (0.10 s)
 *                                    while Z > Z_base + 0.85 mm.
 *   - End level (first wait/expo):   alerts if zero_machine > Z_base + 0.35 mm.
 *
 * Manual Vat Debris Test ("vatcheck start" | "vatcheck stop"):
 *   - 1.0 s air tare -> fast approach (5 mm/s) waiting for lg_z_idle -> gentle probe (0.6 mm/s)
 *     stopping immediately via SG_Z_STOP at ~900 g (5-8x softer than stock levelling) -> 0.6 s
 *     settle hold -> lift back up. Logs full curve to <csvdir>/vat_check.csv & summary to VAT_TESTS.csv.
 *
 * Data: live.json "vat": {...}
 * Kill switch: /customer/mod/sgvat_disable
 */

#define VAT_FILE         "VATGUARD"
#define VAT_REC_MAX      600      /* 30 s at 20 Hz */
#define VAT_FAST_SPD     5.0f     /* mm/s approach down to z_base + 12 mm */
#define VAT_LIFT_SPD     5.0f     /* mm/s retract back to safe Z */
#define VAT_LIFT_CLR     20.0     /* mm minimum upward clearance above hit Z on debris stop */
#define VAT_TOP_MARGIN   2.0      /* mm margin below Z_max so retract never hits top endstop */
#define VAT_FAST_G       600.0    /* g sustained (2 ticks) during fast approach -> stop */
#define VAT_FAST_PEAK_G  1200.0   /* g single-tick spike during fast approach -> stop */
#define VAT_STOP_G       900.0    /* g sustained (2 ticks) during slow probe -> stop */
#define VAT_STOP_PEAK_G  1200.0   /* g single-tick spike during slow probe -> stop */
#define VAT_TARE_TICKS   20       /* 1.0 s tare in air */

#include "sgvat_ctl.h"

/* Print-start guard thresholds (leveling thresholds live in sgvat_ctl.h) */
#define VAT_G_PROBE_G    600.0    /* g sustained during probe (normal median 70 g, max 227 g) */
#define VAT_G_PROBE_PK   1200.0   /* g single-tick spike during probe */
#define VAT_G_HEAT_OPEN_DZ 10.0   /* mm above z_base: open resin during 16K pre-heat (no squeeze film) */
#define VAT_G_HEAT_OPEN_G 1800.0  /* g (0.10 s) impact stop during 16K pre-heat above open-resin DZ */
#define VAT_G_HEAT_PK    3200.0   /* g (0.10 s) hard-impact stop during 16K pre-heat near bottom (matches level) */
#define VAT_G_FINAL_DZ   0.35     /* mm above z_base for end-of-level zero_machine check */

/* Test verdict thresholds are defined in sgvat_ctl.h (VAT_TEST_WARN_DZ / VAT_TEST_BAD_DZ) */

/* Boot / pre-print strain-gauge zero guard (SG_Z_ARMED + 4 = chitu's calibrated zero in raw/100) */
#define ZCHK_ZERO        (SG_Z_ARMED + 4u)
#define ZCHK_WARN_TICKS  4        /* 2.0 s steady at 2 Hz -> show warning */
#define ZCHK_FIX_TICKS   10       /* 5.0 s steady at 2 Hz -> auto-rezero */
#define ZCHK_COOLDOWN_MS 30000ull /* min ms between auto-rezeros */
#define ZCHK_MAX_AUTO_G  6000.0   /* max |diff_g| eligible for automatic re-zero (larger may be a broken load cell) */
#define VAT_STALE_TICKS  20       /* 0.5 s at 40 Hz event-driven / 1.0 s at 20 Hz (5 Hz gauge) -> abort probe */

static pthread_mutex_t zchk_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    int st;                /* 0 ok, 1 bad zero warning, 2 auto-recalibrated */
    int armed;
    int bad_ticks;
    int fixed_n;
    int over_alerted;      /* 1 = already alerted that |diff_g| > ZCHK_MAX_AUTO_G (cleared when !bad) */
    int32_t chitu_zero;
    int32_t cur_scaled;
    int32_t diff_u;
    int32_t flim;
    double diff_g;
    int32_t old_zero;
    int32_t new_zero;
    double fix_diff_g;
    long fix_t;
    uint64_t last_fix_ms;
} zchk;

static int32_t zchk_round_div100(double raw)
{
    return (int32_t)(raw >= 0.0 ? (raw + 50.0) / 100.0 : (raw - 50.0) / 100.0);
}

static int32_t zchk_foreign_lim(void)
{
    int32_t flim = (int32_t)sg_zlim_real();
    if (flim < SG_MS_FOREIGN_LO || flim > SG_MS_FOREIGN_HI)
        flim = SG_MS_FOREIGN_DEF;
    return flim;
}

static void zchk_thresholds(int32_t flim, double k_abs, int32_t *pos_out, int32_t *neg_out)
{
    int32_t pos = (flim * 65) / 100;
    int32_t crit = (flim * 80) / 100;
    if (pos < 2000)
        pos = 2000;
    if (w_plate_g > 0.0) {
        int32_t pl_u = (int32_t)((w_plate_g + 500.0) * k_abs / 100.0);
        if (pl_u > pos && pl_u < crit)
            pos = pl_u;
    }
    if (pos > crit && crit >= 1000)
        pos = crit;
    *pos_out = pos;
    *neg_out = flim > 4000 ? flim : 4000;
}

static int zchk_z_safe(int top_only)
{
    double d;
    uint32_t p = z_axis(&d);
    if (!p || HB(p + SG_AX_STATE) != 3 || !HB(p + SG_AX_HOMED))
        return 1; /* Z not homed yet (e.g. right after boot) */
    double pos = HI(p + SG_AX_POS_STEPS) * d;
    if (pos < -5.0 || pos > SG_Z_MAX_MM + 5.0)
        return 1;
    return top_only ? (pos >= SG_Z_MAX_MM - 50.0) : (pos >= 25.0);
}

/* Called at 2 Hz from sgweb_tick() */
static void sgzchk_tick(void)
{
    if (!in_chitu || !h_ok)
        return;
    double mean = 0.0, sd = 0.0;
    int min_n = SG_GAUGE_CS1237 ? 40 : 8;
    int n = recent(3000000ull, &mean, &sd);
    int armed = HW(Z_ARMED) ? 1 : 0;
    int32_t cz = (int32_t)HI(ZCHK_ZERO);
    int32_t flim = zchk_foreign_lim();
    double k_abs = w_k < 0.0 ? -w_k : w_k;
    if (k_abs < 1.0)
        k_abs = SG_GAUGE_K_DEFAULT;

    if (n < min_n) {
        pthread_mutex_lock(&zchk_lock);
        zchk.armed = armed;
        zchk.chitu_zero = cz;
        zchk.flim = flim;
        pthread_mutex_unlock(&zchk_lock);
        return;
    }

    int32_t cur = zchk_round_div100(mean);
    int32_t diff_u = cur - cz;
    double diff_g = (mean - (double)cz * 100.0) / k_abs;
    double sd_g = sd / k_abs;
    int32_t pos_thr = 2000, neg_thr = 4000;
    zchk_thresholds(flim, k_abs, &pos_thr, &neg_thr);

    int idle = (HW(H_PSTATE) != 10 && !s_active && !vat_busy && !wt_busy && !mix_ph && !z_st);
    int steady = (sd_g < 15.0);
    int bad = (armed && idle && steady && zchk_z_safe(0) && (diff_u >= pos_thr || diff_u <= -neg_thr));
    int do_alert = 0;
    char amsg[96], araw[104];

    pthread_mutex_lock(&zchk_lock);
    zchk.armed = armed;
    zchk.chitu_zero = cz;
    zchk.cur_scaled = cur;
    zchk.diff_u = diff_u;
    zchk.flim = flim;
    zchk.diff_g = diff_g;
    if (bad) {
        double abs_dg = diff_g < 0.0 ? -diff_g : diff_g;
        zchk.bad_ticks++;
        if (zchk.bad_ticks >= ZCHK_WARN_TICKS && zchk.st != 2)
            zchk.st = 1;
        uint64_t now_ms = mono_raw_ms();
        if (zchk.bad_ticks >= ZCHK_FIX_TICKS && abs_dg > ZCHK_MAX_AUTO_G) {
            zchk.st = 1;
            if (!zchk.over_alerted) {
                zchk.over_alerted = 1;
                snprintf(amsg, sizeof amsg,
                         "Force sensor zero offset too large (%+.1f kg) — auto-fix skipped; check load cell & plate",
                         diff_g / 1000.0);
                snprintf(araw, sizeof araw, "boot_zero_cap zero=%d cur=%d (diff %+d, %.0fg > %.0fg)",
                         (int)cz, (int)cur, (int)diff_u, abs_dg, ZCHK_MAX_AUTO_G);
                do_alert = 1;
            }
        } else if (zchk.bad_ticks >= ZCHK_FIX_TICKS && !SG_READONLY &&
            access("/customer/mod/zguard_disable", F_OK) != 0 &&
            (zchk.last_fix_ms == 0 || now_ms - zchk.last_fix_ms >= ZCHK_COOLDOWN_MS)) {
            HI(ZCHK_ZERO) = (uint32_t)cur;
            zchk.st = 2;
            zchk.fixed_n++;
            zchk.old_zero = cz;
            zchk.new_zero = cur;
            zchk.chitu_zero = cur;
            zchk.diff_u = 0;
            zchk.diff_g = 0.0;
            zchk.fix_diff_g = diff_g;
            zchk.fix_t = (long)time(NULL);
            zchk.last_fix_ms = now_ms;
            zchk.bad_ticks = 0;
            zchk.over_alerted = 0;
            snprintf(amsg, sizeof amsg,
                     "Force sensor startup zero was off (%+.1f kg) and was fixed automatically — safe to print",
                     diff_g / 1000.0);
            snprintf(araw, sizeof araw, "boot_zero %d -> %d (diff %+d, lim %d, sd %.1fg)",
                     (int)cz, (int)cur, (int)diff_u, (int)flim, sd_g);
            do_alert = 1;
        }
    } else {
        zchk.bad_ticks = 0;
        zchk.over_alerted = 0;
        if (zchk.st == 1)
            zchk.st = 0;
    }
    pthread_mutex_unlock(&zchk_lock);
    if (do_alert)
        alert_add(5, "calibrate", amsg, araw);
}

/* Called at 20 Hz from sgvat_step() during pre-calibrate homing (s_phase_code == 10) */
static void sgzchk_preprint(void)
{
    if (!in_chitu || !h_ok || SG_READONLY || s_phase_code != 10)
        return;
    if (access("/customer/mod/zguard_disable", F_OK) == 0)
        return;
    if (!HW(Z_ARMED) || !zchk_z_safe(1))
        return;
    double mean = 0.0, sd = 0.0;
    int min_n = SG_GAUGE_CS1237 ? 15 : 3;
    if (recent(1000000ull, &mean, &sd) < min_n)
        return;
    int32_t cz = (int32_t)HI(ZCHK_ZERO);
    int32_t cur = zchk_round_div100(mean);
    int32_t diff_u = cur - cz;
    int32_t flim = zchk_foreign_lim();
    double k_abs = w_k < 0.0 ? -w_k : w_k;
    if (k_abs < 1.0)
        k_abs = SG_GAUGE_K_DEFAULT;
    double diff_g = (mean - (double)cz * 100.0) / k_abs;
    double sd_g = sd / k_abs;
    int32_t crit = (flim * 80) / 100;
    int32_t neg_thr = flim > 4000 ? flim : 4000;
    if (diff_u < crit && diff_u > -neg_thr)
        return;

    uint64_t now_ms = mono_raw_ms();
    double abs_dg = diff_g < 0.0 ? -diff_g : diff_g;
    int do_alert = 0;
    char amsg[96], araw[104];
    pthread_mutex_lock(&zchk_lock);
    if (zchk.last_fix_ms == 0 || now_ms - zchk.last_fix_ms >= ZCHK_COOLDOWN_MS) {
        if (abs_dg > ZCHK_MAX_AUTO_G) {
            zchk.st = 1;
            zchk.last_fix_ms = now_ms;
            snprintf(amsg, sizeof amsg,
                     "Force sensor zero offset too large (%+.1f kg) — auto-fix skipped; check load cell & plate",
                     diff_g / 1000.0);
            snprintf(araw, sizeof araw, "preprint_zero_cap zero=%d cur=%d (diff %+d, %.0fg > %.0fg)",
                     (int)cz, (int)cur, (int)diff_u, abs_dg, ZCHK_MAX_AUTO_G);
            do_alert = 1;
        } else {
            if (sd_g < 25.0) {
                HI(ZCHK_ZERO) = (uint32_t)cur;
                zchk.new_zero = cur;
                zchk.chitu_zero = cur;
                snprintf(amsg, sizeof amsg,
                         "Force sensor startup zero was off (%+.1f kg) — fixed automatically before print start",
                         diff_g / 1000.0);
                snprintf(araw, sizeof araw, "preprint_zero %d -> %d (diff %+d, lim %d)",
                         (int)cz, (int)cur, (int)diff_u, (int)flim);
            } else {
                HW(Z_ARMED) = 0;
                zchk.new_zero = cz;
                snprintf(amsg, sizeof amsg,
                         "Force sensor startup zero was off (%+.1f kg) — reset so printer re-zeros before print",
                         diff_g / 1000.0);
                snprintf(araw, sizeof araw, "preprint_disarm zero=%d cur=%d (diff %+d, lim %d)",
                         (int)cz, (int)cur, (int)diff_u, (int)flim);
            }
            zchk.st = 2;
            zchk.fixed_n++;
            zchk.old_zero = cz;
            zchk.diff_u = 0;
            zchk.diff_g = 0.0;
            zchk.fix_diff_g = diff_g;
            zchk.fix_t = (long)time(NULL);
            zchk.last_fix_ms = now_ms;
            zchk.bad_ticks = 0;
            do_alert = 1;
        }
    }
    pthread_mutex_unlock(&zchk_lock);
    if (do_alert)
        alert_add(5, "calibrate", amsg, araw);
}

static void sgzchk_cmd(char *res, size_t len)
{
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!in_chitu || !h_ok) {
        snprintf(res, len, "error: gauge zero control not available");
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active) {
        snprintf(res, len, "error: a print job is running");
        return;
    }
    if (vat_busy || wt_busy || mix_ph || z_st) {
        snprintf(res, len, "error: the plate is busy");
        return;
    }
    if (!zchk_z_safe(0)) {
        snprintf(res, len, "error: lift plate above 25 mm before re-zeroing guard");
        return;
    }
    double mean = 0.0, sd = 0.0;
    int min_n = SG_GAUGE_CS1237 ? 20 : 5;
    if (recent(2000000ull, &mean, &sd) < min_n) {
        snprintf(res, len, "error: no live gauge readings");
        return;
    }
    double k_abs = w_k < 0.0 ? -w_k : w_k;
    if (k_abs < 1.0)
        k_abs = SG_GAUGE_K_DEFAULT;
    if (sd / k_abs >= 20.0) {
        snprintf(res, len, "error: gauge reading is not steady (sd %.1f g)", sd / k_abs);
        return;
    }
    int32_t old_z = (int32_t)HI(ZCHK_ZERO);
    int32_t cur = zchk_round_div100(mean);
    HI(ZCHK_ZERO) = (uint32_t)cur;
    HW(Z_ARMED) = 1;
    pthread_mutex_lock(&zchk_lock);
    zchk.armed = 1;
    zchk.chitu_zero = cur;
    zchk.cur_scaled = cur;
    zchk.diff_u = 0;
    zchk.diff_g = 0.0;
    zchk.bad_ticks = 0;
    if (zchk.st == 1)
        zchk.st = 0;
    pthread_mutex_unlock(&zchk_lock);
    snprintf(res, len, "ok: force sensor zero reset (%d -> %d)", (int)old_z, (int)cur);
}

static int sgzchk_json(char *buf, size_t len)
{
    if (!in_chitu || !h_ok)
        return snprintf(buf, len, ",\"zchk\":null");
    int st, armed, fn;
    int32_t cz, cur, du, flim, oz, nz;
    double dg, fg;
    long ft;
    pthread_mutex_lock(&zchk_lock);
    st = zchk.st;
    armed = zchk.armed;
    fn = zchk.fixed_n;
    cz = zchk.chitu_zero;
    cur = zchk.cur_scaled;
    du = zchk.diff_u;
    flim = zchk.flim;
    dg = zchk.diff_g;
    oz = zchk.old_zero;
    nz = zchk.new_zero;
    fg = zchk.fix_diff_g;
    ft = zchk.fix_t;
    pthread_mutex_unlock(&zchk_lock);
    return snprintf(buf, len,
        ",\"zchk\":{\"ok\":1,\"armed\":%d,\"zero\":%d,\"cur\":%d,\"diff_u\":%d,\"diff_g\":%.0f,"
        "\"flim\":%d,\"st\":%d,\"fixed_n\":%d,\"old_z\":%d,\"new_z\":%d,\"fix_g\":%.0f,\"t\":%ld}",
        armed, (int)cz, (int)cur, (int)du, dg, (int)flim, st, fn, (int)oz, (int)nz, fg, ft);
}

enum {
    VAT_IDLE = 0,
    VAT_TARE = 1,
    VAT_FAST = 2,
    VAT_PROBE = 3,
    VAT_HOLD = 4,
    VAT_LIFT = 5
};

static int vat_ok;
static int vat_cfg_loaded;
static uint64_t vat_base_try_ms;
static volatile int vat_guard_on = 1;
static volatile int vat_det_on = 1;    /* 0 = off, 1 = alert only, 2 = alert + auto-pause */
static volatile int vat_det_beep = 0;  /* 0 = silent, 1 = printer buzzer on detachment */
static pthread_mutex_t vat_lock = PTHREAD_MUTEX_INITIALIZER;

static struct {
    /* Manual test state */
    int st;
    int ticks;
    int hit_ticks;
    int stale_ticks;
    int hit_kind;          /* 0 none, 1 fast-approach impact, 2 probe force stop, 3 floor limit, 4 stock guard, 5 abort */
    uint64_t t0_ms;
    uint64_t stage_ms;
    uint64_t fast_min_ms;
    unsigned trig0;
    unsigned idle0;
    double z_base;
    int n_base;
    double z_start, z_ret;
    double z_now, g_now;
    double g_tare, g_tare_sum;
    int g_tare_n;
    double g_peak, hold_peak, g_set_sum;
    double hold_ring[8];
    int hold_rn;
    int g_set_n;
    float probe_spd;
    int visc_pauses;
    double z_hit, g_set, dz, ramp;
    double z_300, z_600, z_1000;
    int has_300, has_600, has_1000;
    int has_res;
    char verdict[16];
    char msg[128];

    /* Print-start guard state */
    int g_job_init;
    int g_job_checked;
    int g_job_tripped;
    int g_hit_ticks;
    int g_pk_ticks;
    double g_hit_peak;
    double g_trip_z;
    double g_trip_high_z;
    uint64_t g_trip_lift_ms;
    uint64_t g_trip_sdcp_ms;
    int g_trip_sdcp_n;
    double g_job_tare, g_job_tare_sum;
    int g_job_tare_n;
    char g_trip_msg[128];
} vat;

static struct {
    uint32_t dt_ms;
    float z_mm;
    float g_rel;
    uint8_t st;
} vat_rec[VAT_REC_MAX];
static int vat_rec_n;

/* parse simple signed decimal float without strtod/sscanf (glibc 2.28 safe) */
static int vat_parse_f(const char *s, double *out)
{
    int neg = 0, digits = 0;
    double v = 0.0, scale = 0.1;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '-') {
        neg = 1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        v = v * 10.0 + (*s - '0');
        digits++;
        s++;
    }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') {
            v += (*s - '0') * scale;
            scale *= 0.1;
            digits++;
            s++;
        }
    }
    if (!digits)
        return 0;
    *out = neg ? -v : v;
    return 1;
}

static int vat_z_mm(double *mm_out)
{
    double d;
    uint32_t p;
    if (!in_chitu || !(p = z_axis(&d)))
        return 0;
    if (HB(p + SG_AX_STATE) != 3 || !HB(p + SG_AX_HOMED))
        return 0;
    double mm = HI(p + SG_AX_POS_STEPS) * d;
    double max_z = HI(p + SG_AX_MAX_STEPS) * d;
    if (mm < -5.0 || mm > max_z + 2.0)
        return 0;
    *mm_out = mm;
    return 1;
}

static int vat_force_g(double *g_out)
{
    double mean, sd;
    double k_abs = w_k < 0.0 ? -w_k : w_k;
    uint64_t win = SG_GAUGE_CS1237 ? 80000ull : 250000ull;
    if (!recent(win, &mean, &sd) || k_abs < 0.1)
        return 0;
    *g_out = mean / w_k;
    return 1;
}

static void vat_save_cfg(void)
{
    char path[160], line[32];
    int n;
    if (!sg_csvdir[0])
        return;
    n = snprintf(line, sizeof line, "%d %d %d\n",
                 vat_guard_on ? 1 : 0,
                 vat_det_on < 0 ? 0 : (vat_det_on > 2 ? 2 : (int)vat_det_on),
                 vat_det_beep ? 1 : 0);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, VAT_FILE);
    write_small(path, line, n);
}

static int vat_load_cfg(void)
{
    char path[160], buf[32];
    double v[3];
    int n;
    if (!sg_csvdir[0] || access(sg_csvdir, F_OK) != 0)
        return 0; /* storage not mounted yet: retry on later idle ticks */
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, VAT_FILE);
    if (read_small(path, buf, sizeof buf) > 0 && (n = parse_nums(buf, v, 3)) >= 1) {
        if (v[0] == 0.0 || v[0] == 1.0)
            vat_guard_on = (int)v[0];
        if (n >= 2 && (v[1] == 0.0 || v[1] == 1.0 || v[1] == 2.0))
            vat_det_on = (int)v[1];
        if (n >= 3 && (v[2] == 0.0 || v[2] == 1.0))
            vat_det_beep = (int)v[2];
    }
    return 1;
}

static void sgvat_get_cfg(int *on, int *det, int *beep)
{
    *on = vat_guard_on ? 1 : 0;
    *det = vat_det_on < 0 ? 0 : (vat_det_on > 2 ? 2 : (int)vat_det_on);
    if (beep)
        *beep = vat_det_beep ? 1 : 0;
}

static void sgvat_set_cfg(int on, int det, int beep)
{
    vat_guard_on = on ? 1 : 0;
    vat_det_on = det < 0 ? 0 : (det > 2 ? 2 : det);
    if (beep >= 0)
        vat_det_beep = beep ? 1 : 0;
    vat_cfg_loaded = 1;
    vat_save_cfg();
}

/* Read last <=5 valid zero_machine values from <csvdir>/LEVELS.csv sequentially (no lseek) */
static void vat_load_base(double *base_out, int *n_out)
{
    char path[192], chunk[512], line[256];
    double vals[5];
    int n = 0, lpos = 0;
    *n_out = 0;
    *base_out = 0.0;
    if (sg_csvdir[0]) {
        snprintf(path, sizeof path, "%s/LEVELS.csv", sg_csvdir);
        int fd = real_open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            ssize_t rd;
            while ((rd = real_read(fd, chunk, sizeof chunk)) > 0) {
                for (ssize_t i = 0; i < rd; i++) {
                    char ch = chunk[i];
                    if (ch == '\n' || ch == '\r') {
                        if (lpos > 0) {
                            line[lpos] = 0;
                            char *c1 = strchr(line, ',');
                            char *c2 = c1 ? strchr(c1 + 1, ',') : NULL;
                            if (c2 && c2[1] != '?' && c2[1] != 'z') {
                                double v;
                                if (vat_parse_f(c2 + 1, &v) && v > -5.0 && v < 30.0) {
                                    if (n < 5) {
                                        vals[n++] = v;
                                    } else {
                                        memmove(&vals[0], &vals[1], sizeof vals[0] * 4);
                                        vals[4] = v;
                                    }
                                }
                            }
                            lpos = 0;
                        }
                    } else if (ch != 0 && lpos < (int)sizeof line - 1) {
                        line[lpos++] = ch;
                    }
                }
            }
            if (lpos > 0) {
                line[lpos] = 0;
                char *c1 = strchr(line, ',');
                char *c2 = c1 ? strchr(c1 + 1, ',') : NULL;
                if (c2 && c2[1] != '?' && c2[1] != 'z') {
                    double v;
                    if (vat_parse_f(c2 + 1, &v) && v > -5.0 && v < 30.0) {
                        if (n < 5) {
                            vals[n++] = v;
                        } else {
                            memmove(&vals[0], &vals[1], sizeof vals[0] * 4);
                            vals[4] = v;
                        }
                    }
                }
            }
            real_close(fd);
        }
    }
    if (n > 0) {
        for (int i = 1; i < n; i++) {
            double key = vals[i];
            int j = i - 1;
            while (j >= 0 && vals[j] > key) {
                vals[j + 1] = vals[j];
                j--;
            }
            vals[j + 1] = key;
        }
        *base_out = (n & 1) ? vals[n / 2] : 0.5 * (vals[n / 2 - 1] + vals[n / 2]);
        *n_out = n;
        return;
    }
    double z0 = 0.0;
    if (zm_zero_mm(&z0))
        *base_out = z0;
}

static void vat_save_logs(void)
{
    char path[192], line[256], ts[32];
    struct timespec rt;
    struct tm tm;
    int fd, fresh;
    if (!sg_csvdir[0])
        return;
    clock_gettime(CLOCK_REALTIME, &rt);
    gmtime_r(&rt.tv_sec, &tm);
    if (tm.tm_year + 1900 >= 2020)
        strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tm);
    else
        snprintf(ts, sizeof ts, "clock_unset");

    /* 1. Latest curve: <csvdir>/vat_check.csv */
    snprintf(path, sizeof path, "%s/vat_check.csv", sg_csvdir);
    fd = real_open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd >= 0) {
        int n = snprintf(line, sizeof line,
                         "# time_utc=%s z_base=%.3f n_base=%d z_hit=%.3f dz=%.3f g_peak=%.1f g_settled=%.1f ramp_mm=%.3f kind=%d verdict=%s\n"
                         "t_ms,stage,z_mm,g_rel\n",
                         ts, vat.z_base, vat.n_base, vat.z_hit, vat.dz, vat.g_peak, vat.g_set,
                         vat.ramp, vat.hit_kind, vat.verdict);
        real_write(fd, line, (size_t)n);
        for (int i = 0; i < vat_rec_n; i++) {
            n = snprintf(line, sizeof line, "%u,%u,%.3f,%.1f\n",
                         vat_rec[i].dt_ms, vat_rec[i].st,
                         (double)vat_rec[i].z_mm, (double)vat_rec[i].g_rel);
            real_write(fd, line, (size_t)n);
        }
        real_close(fd);
    }

    /* 2. Append summary row: <csvdir>/VAT_TESTS.csv */
    snprintf(path, sizeof path, "%s/VAT_TESTS.csv", sg_csvdir);
    fresh = access(path, F_OK) != 0;
    fd = real_open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd >= 0) {
        if (fresh) {
            const char *hdr = "time_utc,z_base,n_base,z_hit,dz_mm,g_peak,g_settled,z_300,z_600,z_1000,ramp_mm,hit_kind,verdict\n";
            real_write(fd, hdr, strlen(hdr));
        }
        int n = snprintf(line, sizeof line,
                         "%s,%.3f,%d,%.3f,%.3f,%.1f,%.1f,%.3f,%.3f,%.3f,%.3f,%d,%s\n",
                         ts, vat.z_base, vat.n_base, vat.z_hit, vat.dz, vat.g_peak, vat.g_set,
                         vat.has_300 ? vat.z_300 : -99.0,
                         vat.has_600 ? vat.z_600 : -99.0,
                         vat.has_1000 ? vat.z_1000 : -99.0,
                         vat.ramp, vat.hit_kind, vat.verdict);
        real_write(fd, line, (size_t)n);
        real_close(fd);
    }
}

static void vat_rec_add(uint64_t now_ms, uint8_t st, double z, double g_rel)
{
    if (vat_rec_n >= VAT_REC_MAX)
        return;
    vat_rec[vat_rec_n].dt_ms = (uint32_t)(now_ms - vat.t0_ms);
    vat_rec[vat_rec_n].st = st;
    vat_rec[vat_rec_n].z_mm = (float)z;
    vat_rec[vat_rec_n].g_rel = (float)g_rel;
    vat_rec_n++;
}

static void vat_begin_hold(uint64_t now_ms, int kind, double z, double g_rel)
{
    ((void (*)(int))(uintptr_t)Z_STOP)(0);
    vat.st = VAT_HOLD;
    vat.ticks = 0;
    vat.hit_kind = kind;
    vat.stage_ms = now_ms;
    vat.z_hit = z;
    vat.hold_peak = g_rel;
    vat.hold_rn = 0;
    vat.g_set_sum = 0.0;
    vat.g_set_n = 0;
    snprintf(vat.msg, sizeof vat.msg, "Stopped (%.0f g), measuring contact...", g_rel);
}

static void sgvat_abort(const char *why)
{
    int was;
    pthread_mutex_lock(&vat_lock);
    was = vat.st != VAT_IDLE;
    if (was) {
        ((void (*)(int))(uintptr_t)Z_STOP)(0);
        vat.st = VAT_IDLE;
        vat.hit_kind = 5;
        snprintf(vat.verdict, sizeof vat.verdict, "abort");
        snprintf(vat.msg, sizeof vat.msg, "%s", why);
        vat_busy = 0;
    }
    pthread_mutex_unlock(&vat_lock);
}

static void sgvat_init(void)
{
    if (!in_chitu || !h_ok || access("/customer/mod/sgvat_disable", F_OK) == 0)
        return;
    vat_load_cfg();
    double zb = 0.0;
    int nb = 0;
    vat_load_base(&zb, &nb);
    pthread_mutex_lock(&vat_lock);
    vat.z_base = zb;
    vat.n_base = nb;
    snprintf(vat.msg, sizeof vat.msg, "Ready");
    vat_ok = 1;
    pthread_mutex_unlock(&vat_lock);
}

static void sgvat_guard_cmd(const char *c, char *res, size_t len)
{
    if (!vat_ok) {
        snprintf(res, len, "error: vat guard not available");
        return;
    }
    while (*c == ' ')
        c++;
    if (strncmp(c, "det ", 4) == 0) {
        const char *p = c + 4;
        while (*p == ' ')
            p++;
        if (strncmp(p, "ignore", 6) == 0) {
            sgtilt_det_ignore();
            snprintf(res, len, "ok: detachment guard ignored for this print");
            return;
        }
        if (strncmp(p, "beep ", 5) == 0) {
            const char *q = p + 5;
            while (*q == ' ')
                q++;
            if (*q != '0' && *q != '1') {
                snprintf(res, len, "error: use vatguard det beep 0|1");
                return;
            }
            vat_det_beep = (*q == '1') ? 1 : 0;
            vat_cfg_loaded = 1;
            vat_save_cfg();
            snprintf(res, len, "ok: detachment buzzer %s", vat_det_beep ? "on" : "off");
            return;
        }
        if (*p != '0' && *p != '1' && *p != '2') {
            snprintf(res, len, "error: use vatguard det 0|1|2");
            return;
        }
        vat_det_on = *p - '0';
        vat_cfg_loaded = 1;
        vat_save_cfg();
        snprintf(res, len, "ok: failed print guard %s",
                 vat_det_on == 2 ? "auto-pause" : (vat_det_on == 1 ? "alert" : "off"));
        return;
    }
    if (*c != '0' && *c != '1') {
        snprintf(res, len, "error: use vatguard 0|1");
        return;
    }
    vat_guard_on = (*c == '1') ? 1 : 0;
    vat_cfg_loaded = 1;
    vat_save_cfg();
    double zb = 0.0;
    int nb = 0;
    vat_load_base(&zb, &nb);
    pthread_mutex_lock(&vat_lock);
    vat.z_base = zb;
    vat.n_base = nb;
    pthread_mutex_unlock(&vat_lock);
    snprintf(res, len, "ok: vat guard %s", vat_guard_on ? "on" : "off");
}

static void sgvat_cmd(const char *c, char *res, size_t len)
{
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!vat_ok || !h_ok || !in_chitu) {
        snprintf(res, len, "error: vat check not available");
        return;
    }
    while (*c == ' ')
        c++;
    if (strncmp(c, "stop", 4) == 0) {
        sgvat_abort("Stopped by user");
        snprintf(res, len, "ok: vat check stopped");
        return;
    }
    if (strncmp(c, "start", 5) != 0) {
        snprintf(res, len, "error: use vatcheck start|stop");
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active) {
        snprintf(res, len, "error: a print job is running");
        return;
    }
    if (wt_busy || mix_ph || z_st) {
        snprintf(res, len, "error: the plate is busy");
        return;
    }
    double pos = 0.0;
    const char *why = z_why_not(1, &pos);
    if (why) {
        snprintf(res, len, "error: %s", why);
        return;
    }
    double zb = 0.0;
    int nb = 0;
    vat_load_base(&zb, &nb);
    if (pos < zb + 10.0) {
        snprintf(res, len, "error: lift plate above %.0f mm before testing (now %.1f mm)", zb + 10.0, pos);
        return;
    }
    pthread_mutex_lock(&vat_lock);
    if (vat.st != VAT_IDLE) {
        pthread_mutex_unlock(&vat_lock);
        snprintf(res, len, "error: vat check already running");
        return;
    }
    vat.st = VAT_TARE;
    vat.ticks = 0;
    vat.hit_ticks = 0;
    vat.hit_kind = 0;
    vat.t0_ms = mono_raw_ms();
    vat.stage_ms = vat.t0_ms;
    vat.fast_min_ms = 0;
    vat.trig0 = lg_z_trig;
    vat.idle0 = lg_z_idle;
    vat.z_base = zb;
    vat.n_base = nb;
    vat.z_start = pos;
    vat.z_ret = pos >= 50.0 ? 50.0 : (pos < 30.0 ? 30.0 : pos);
    vat.z_now = pos;
    vat.g_now = 0.0;
    vat.g_tare = 0.0;
    vat.g_tare_sum = 0.0;
    vat.g_tare_n = 0;
    vat.g_peak = 0.0;
    vat.hold_peak = 0.0;
    vat.g_set_sum = 0.0;
    vat.g_set_n = 0;
    vat.probe_spd = VAT_PROBE_SPD;
    vat.visc_pauses = 0;
    vat.has_300 = vat.has_600 = vat.has_1000 = 0;
    vat_rec_n = 0;
    snprintf(vat.msg, sizeof vat.msg, "Taring gauge in air...");
    vat_busy = 1;
    pthread_mutex_unlock(&vat_lock);
    snprintf(res, len, "ok: vat check started");
}

static double vat_z_max_mm(void)
{
    double d;
    uint32_t p = z_axis(&d);
    if (p) {
        double mz = HI(p + SG_AX_MAX_STEPS) * d;
        if (mz >= 100.0 && mz <= SG_Z_MAX_MM + 5.0)
            return mz;
    }
    return SG_Z_MAX_MM;
}

/* Compute an upward-only safe retract height: at least max(min_z, z_now + VAT_LIFT_CLR),
 * clamped below Z_max - VAT_TOP_MARGIN, and never below z_now (safe for >50 mm objects). */
static double vat_safe_lift_z(double z_now, double min_z)
{
    double z_cap = vat_z_max_mm() - VAT_TOP_MARGIN;
    double tgt = z_now + VAT_LIFT_CLR;
    if (tgt < min_z)
        tgt = min_z;
    if (tgt > z_cap)
        tgt = z_cap;
    if (tgt < z_now)
        tgt = z_now;
    return tgt;
}

static void vat_guard_trip(int zok, double z_now, uint64_t now_ms, const char *msg, const char *raw)
{
    double z_safe = zok ? vat_safe_lift_z(z_now, 50.0) : 0.0;
    if (!SG_READONLY) {
        ((void (*)(int))(uintptr_t)Z_STOP)(0);
        if (zok && z_safe > z_now + 0.1)
            ((void (*)(int, int, float, float))(uintptr_t)Z_MOVE)(0, 0, (float)z_safe, VAT_LIFT_SPD);
        sg_sdcp_action("stop", 0, "debris");
    }
    vat.g_job_tripped = 1;
    vat.g_trip_z = z_safe;
    vat.g_trip_high_z = zok ? z_now : 0.0;
    vat.g_trip_lift_ms = now_ms;
    vat.g_trip_sdcp_ms = now_ms;
    vat.g_trip_sdcp_n = 1;
    snprintf(vat.g_trip_msg, sizeof vat.g_trip_msg, "%s", msg);
    alert_add(6, "debris", msg, raw);
}

static int sgvat_probe_active(void)
{
    int st;
    pthread_mutex_lock(&vat_lock);
    st = vat.st;
    pthread_mutex_unlock(&vat_lock);
    return (st == VAT_FAST || st == VAT_PROBE);
}

/* 20 Hz from sgwait.c when a print job is active */
static void sgvat_step(uintptr_t P, uint64_t now_ms)
{
    (void)P;
    sgzchk_preprint();
    if (!vat_ok)
        return;
    if (vat_busy)
        sgvat_abort("Aborted: print job started");

    uint8_t ph = s_phase_code;
    double g = 0.0, z = 0.0;
    int gok = vat_force_g(&g);
    int zok = vat_z_mm(&z);

    pthread_mutex_lock(&vat_lock);
    if (!vat.g_job_init) {
        double zb = 0.0;
        int nb = 0;
        pthread_mutex_unlock(&vat_lock);
        vat_load_base(&zb, &nb);
        pthread_mutex_lock(&vat_lock);
        vat.z_base = zb;
        vat.n_base = nb;
        vat.g_job_init = 1;
        vat.g_job_checked = 0;
        vat.g_job_tripped = 0;
        vat.g_hit_ticks = 0;
        vat.g_pk_ticks = 0;
        vat.g_hit_peak = 0.0;
        vat.g_trip_z = 0.0;
        vat.g_trip_high_z = 0.0;
        vat.g_trip_lift_ms = 0;
        vat.g_trip_sdcp_ms = 0;
        vat.g_trip_sdcp_n = 0;
        vat.g_job_tare = 0.0;
        vat.g_job_tare_sum = 0.0;
        vat.g_job_tare_n = 0;
        vat.g_trip_msg[0] = 0;
    }

    if (!vat_guard_on) {
        pthread_mutex_unlock(&vat_lock);
        return;
    }

    /* Keep plate safely lifted above the hit point and retry SDCP stop if chitu ignores it during early phases */
    if (vat.g_job_tripped) {
        if (!SG_READONLY && vat.g_trip_sdcp_n < 5 && now_ms - vat.g_trip_sdcp_ms >= 3000ull) {
            sg_sdcp_action("stop", 0, "debris");
            vat.g_trip_sdcp_ms = now_ms;
            vat.g_trip_sdcp_n++;
        }
        if ((ph == 8 || ph == 9 || ph == 11) && zok && !SG_READONLY) {
            if (vat.g_trip_z <= 0.0) {
                vat.g_trip_z = vat_safe_lift_z(z, 50.0);
                vat.g_trip_high_z = z;
                vat.g_trip_lift_ms = now_ms;
                if (vat.g_trip_z > z + 0.1) {
                    ((void (*)(int))(uintptr_t)Z_STOP)(0);
                    ((void (*)(int, int, float, float))(uintptr_t)Z_MOVE)(0, 0, (float)vat.g_trip_z, VAT_LIFT_SPD);
                }
            } else if (z > vat.g_trip_high_z + 0.05) {
                vat.g_trip_high_z = z;
                vat.g_trip_lift_ms = now_ms;
            } else if (z < vat.g_trip_high_z - 0.15 ||
                       (z < vat.g_trip_z - 1.0 && now_ms - vat.g_trip_lift_ms >= 2000ull)) {
                ((void (*)(int))(uintptr_t)Z_STOP)(0);
                if (vat.g_trip_z > z + 0.1)
                    ((void (*)(int, int, float, float))(uintptr_t)Z_MOVE)(0, 0, (float)vat.g_trip_z, VAT_LIFT_SPD);
                vat.g_trip_high_z = z;
                vat.g_trip_lift_ms = now_ms;
            }
        }
        pthread_mutex_unlock(&vat_lock);
        return;
    }

    /* Phase 7 = calibrate: average clean air zero */
    if (ph == 7) {
        if (gok) {
            vat.g_job_tare_sum += g;
            vat.g_job_tare_n++;
            vat.g_job_tare = vat.g_job_tare_sum / vat.g_job_tare_n;
        }
        vat.g_hit_ticks = 0;
        vat.g_pk_ticks = 0;
    } else if (ph == 8) {
        /* Phase 8 = probe: catch thick debris before level ever starts */
        if (gok && vat.g_job_tare_n >= 5) {
            double g_rel = g - vat.g_job_tare;
            if (g_rel >= VAT_G_PROBE_PK || (g_rel >= VAT_G_PROBE_G && ++vat.g_hit_ticks >= 2)) {
                char msg[96], raw[104];
                if (zok && z > 20.0) {
                    snprintf(msg, sizeof msg, "Vat Debris Guard: hit at Z=%.1f mm (%.0f g) — check plate lock & vat!", z, g_rel);
                    snprintf(raw, sizeof raw, "Unexpected %.0f g force at Z=%.1f mm (expected bottom %.2f mm). Make sure the plate lever is locked.", g_rel, z, vat.z_base);
                } else {
                    snprintf(msg, sizeof msg, "Vat Debris Guard: impact during probe (%.0f g) — inspect vat!", g_rel);
                    snprintf(raw, sizeof raw, "Unexpected %.0f g contact at Z=%.2f mm (expected bottom %.2f mm). Check FEP for cured debris.", g_rel, zok ? z : 0.0, vat.z_base);
                }
                vat_guard_trip(zok, z, now_ms, msg, raw);
            } else if (g_rel < VAT_G_PROBE_G) {
                vat.g_hit_ticks = 0;
            }
        }
    } else if (ph == 11) {
        /* Phase 11 = pre-print vat heat (16K dips to 5-8 mm at 5 mm/s into cold resin):
         * Viscous drag >600 g is normal, so the 600 g probe threshold is skipped; keep
         * a 2-tier impact guard so a stuck print or thick debris still stops fast:
         *   - open resin (Z > Z_base + 10 mm): >= 1800 g (0.10 s) catches >=1 cm stuck prints softly;
         *   - near-bottom (Z > Z_base + 0.85 mm): >= 3200 g (0.10 s) catches hard impacts faster than stock I206 C. */
        if (gok && zok && vat.g_job_tare_n >= 5) {
            double g_rel = g - vat.g_job_tare;
            double dz = z - vat.z_base;
            double thr = (dz > VAT_G_HEAT_OPEN_DZ) ? VAT_G_HEAT_OPEN_G : VAT_G_HEAT_PK;
            if (dz > VAT_G_LVL_DZ && g_rel >= thr) {
                if (++vat.g_pk_ticks >= 2) {
                    char msg[96], raw[104];
                    if (z > 20.0) {
                        snprintf(msg, sizeof msg, "Vat Debris Guard: pre-heat hit Z=%.1f mm (%.0f g) — check plate lock & vat!", z, g_rel);
                        snprintf(raw, sizeof raw, "Unexpected %.0f g force during pre-heat at Z=%.1f mm (bottom %.2f mm). Check plate lock & vat.", g_rel, z, vat.z_base);
                    } else {
                        snprintf(msg, sizeof msg, "Vat Debris Guard: impact during pre-heat at Z=%.2f mm (%.0f g) — inspect vat!", z, g_rel);
                        snprintf(raw, sizeof raw, "Hit %.0f g (+%.2f mm above bottom %.2f mm, limit %.0f g). Inspect vat for debris or stuck print.", g_rel, dz, vat.z_base, thr);
                    }
                    vat_guard_trip(1, z, now_ms, msg, raw);
                }
            } else {
                vat.g_pk_ticks = 0;
            }
            vat.g_hit_ticks = 0;
        } else {
            vat.g_hit_ticks = 0;
            vat.g_pk_ticks = 0;
        }
    } else if (ph == 9) {
        /* Phase 9 = level (2-zone guard in sgvat_ctl.h):
         * High zone (dz > 1.50 mm): >= 1800 g sustained 1.20 s without fluid relaxation.
         * Near-bottom transition (0.85 < dz <= 1.50 mm): >= 3200 g fast backstop (0.10 s),
         * allowing normal 4-spring compression + cold viscous squeeze (1500-2200 g around +0.90 mm). */
        if (gok && zok && vat.g_job_tare_n >= 5) {
            double g_rel = g - vat.g_job_tare;
            double dz = z - vat.z_base;
            int trip = vat_lvl_guard_step(dz, g_rel, &vat.g_hit_ticks, &vat.g_pk_ticks, &vat.g_hit_peak);
            if (trip) {
                char msg[96], raw[104];
                snprintf(msg, sizeof msg, "Vat Debris Guard: early hit at Z=%.2f mm (+%.2f mm, %.0f g) — inspect vat!", z, dz, g_rel);
                snprintf(raw, sizeof raw, "%s %.0f g resistance +%.2f mm above expected bottom (%.2f mm). Inspect FEP for debris.",
                         trip == 2 ? "Hard" : "Sustained", g_rel, dz, vat.z_base);
                vat_guard_trip(1, z, now_ms, msg, raw);
            }
        }
    } else if ((ph == 4 || ph == 5) && !vat.g_job_checked) {
        /* End of level (first wait/exposure): check final zero_machine vs Z_base */
        vat.g_job_checked = 1;
        double z0 = 0.0;
        if (zm_zero_mm(&z0)) {
            double dz = z0 - vat.z_base;
            if (dz > VAT_G_FINAL_DZ) {
                char msg[96], raw[104];
                snprintf(msg, sizeof msg, "Vat Debris Guard: plate stopped +%.2f mm too high (Z=%.2f vs %.2f) — inspect vat!", dz, z0, vat.z_base);
                snprintf(raw, sizeof raw, "Leveling finished +%.2f mm higher than expected (Z=%.2f vs %.2f mm). Check FEP for a flat cured layer.", dz, z0, vat.z_base);
                vat_guard_trip(1, zok ? z : z0, now_ms, msg, raw);
            }
        }
    }
    pthread_mutex_unlock(&vat_lock);
}

/* 20 Hz from sgwait.c while idle */
static void sgvat_idle(uint64_t now_ms)
{
    if (!vat_ok)
        return;

    /* Lazy-load VATGUARD and LEVELS.csv once /media/mmcblk0p2/sglog is mounted after boot */
    if (sg_csvdir[0] && ((!vat_cfg_loaded && now_ms - vat_base_try_ms > 1000ull) ||
                         (vat.n_base == 0 && now_ms - vat_base_try_ms > 5000ull))) {
        vat_base_try_ms = now_ms;
        if (!vat_cfg_loaded) {
            if (vat_load_cfg())
                vat_cfg_loaded = 1;
        }
        double zb = 0.0;
        int nb = 0;
        vat_load_base(&zb, &nb);
        pthread_mutex_lock(&vat_lock);
        if (nb > 0 || vat.z_base == 0.0) {
            vat.z_base = zb;
            vat.n_base = nb;
        }
        pthread_mutex_unlock(&vat_lock);
    }

    /* Reset per-job guard state once idle */
    if (vat.g_job_init && HW(H_PSTATE) != 10 && !s_active) {
        pthread_mutex_lock(&vat_lock);
        vat.g_job_init = 0;
        vat.g_job_checked = 0;
        vat.g_job_tripped = 0;
        vat.g_hit_ticks = 0;
        vat.g_pk_ticks = 0;
        vat.g_hit_peak = 0.0;
        vat.g_trip_z = 0.0;
        vat.g_trip_high_z = 0.0;
        vat.g_trip_lift_ms = 0;
        vat.g_trip_sdcp_ms = 0;
        vat.g_trip_sdcp_n = 0;
        pthread_mutex_unlock(&vat_lock);
    }

    if (!vat_busy)
        return;
    if (HW(H_PSTATE) == 10 || s_active) {
        sgvat_abort("Aborted: print job started");
        return;
    }

    double z = 0.0, g = 0.0;
    int zok = vat_z_mm(&z);
    int gok = vat_force_g(&g);

    pthread_mutex_lock(&vat_lock);
    if (vat.st == VAT_IDLE) {
        vat_busy = 0;
        pthread_mutex_unlock(&vat_lock);
        return;
    }
    if (zok)
        vat.z_now = z;
    double g_rel = gok ? (g - vat.g_tare) : vat.g_now;
    if (gok && vat.st >= VAT_FAST)
        vat.g_now = g_rel;

    void (*move)(int, int, float, float) = (void (*)(int, int, float, float))(uintptr_t)Z_MOVE;

    if (vat.st == VAT_TARE) {
        vat.ticks++;
        if (gok) {
            vat.g_tare_sum += g;
            vat.g_tare_n++;
        }
        if (vat.ticks >= VAT_TARE_TICKS) {
            if (vat.g_tare_n < 5) {
                vat.st = VAT_IDLE;
                vat_busy = 0;
                snprintf(vat.verdict, sizeof vat.verdict, "abort");
                snprintf(vat.msg, sizeof vat.msg, "Aborted: no gauge samples");
                pthread_mutex_unlock(&vat_lock);
                return;
            }
            vat.g_tare = vat.g_tare_sum / vat.g_tare_n;
            vat.g_now = 0.0;
            vat.ticks = 0;
            vat.hit_ticks = 0;
            vat.stale_ticks = 0;
            vat.stage_ms = now_ms;
            double fast_tgt = vat.z_base + 12.0;
            if (vat.z_start > fast_tgt + 0.5) {
                double dist = vat.z_start - fast_tgt;
                vat.st = VAT_FAST;
                vat.idle0 = lg_z_idle;
                vat.fast_min_ms = now_ms + (uint64_t)(dist / VAT_FAST_SPD * 800.0);
                snprintf(vat.msg, sizeof vat.msg, "Approaching Z=%.1f mm...", fast_tgt);
                move(0, 0, (float)fast_tgt, VAT_FAST_SPD);
            } else {
                float floor_z = (float)(vat.z_base - 1.0);
                if (floor_z < -3.0f)
                    floor_z = -3.0f;
                vat.st = VAT_PROBE;
                snprintf(vat.msg, sizeof vat.msg, "Probing %.1f mm/s...", (double)VAT_PROBE_SPD);
                move(0, 0, floor_z, VAT_PROBE_SPD);
            }
        }
    } else if (vat.st == VAT_FAST) {
        if (gok)
            vat.stale_ticks = 0;
        else if (++vat.stale_ticks >= VAT_STALE_TICKS) {
            ((void (*)(int))(uintptr_t)Z_STOP)(0);
            vat.z_ret = vat_safe_lift_z(vat.z_now, vat.z_ret);
            snprintf(vat.verdict, sizeof vat.verdict, "abort");
            snprintf(vat.msg, sizeof vat.msg, "Aborted: force sensor signal lost");
            if (vat.z_ret > vat.z_now + 0.1) {
                vat.st = VAT_LIFT;
                vat.ticks = 0;
                vat.idle0 = lg_z_idle;
                vat.stage_ms = now_ms;
                move(0, 0, (float)vat.z_ret, VAT_LIFT_SPD);
            } else {
                vat.st = VAT_IDLE;
                vat_busy = 0;
            }
            pthread_mutex_unlock(&vat_lock);
            return;
        }
        if (lg_z_trig != vat.trig0) {
            vat_begin_hold(now_ms, 4, vat.z_now, g_rel);
        } else if (gok && (g_rel >= VAT_FAST_PEAK_G || (g_rel >= VAT_FAST_G && ++vat.hit_ticks >= 2))) {
            if (g_rel > vat.g_peak)
                vat.g_peak = g_rel;
            vat_rec_add(now_ms, VAT_FAST, vat.z_now, g_rel);
            vat_begin_hold(now_ms, 1, vat.z_now, g_rel);
        } else {
            if (gok && g_rel < VAT_FAST_G)
                vat.hit_ticks = 0;
            /* Wait for the fast approach move to ACTUALLY finish (lg_z_idle + min travel time) */
            int arrived = (lg_z_idle != vat.idle0 && now_ms >= vat.fast_min_ms) ||
                          (now_ms >= vat.fast_min_ms + 3000ull);
            if (arrived) {
                float floor_z = (float)(vat.z_base - 1.0);
                if (floor_z < -3.0f)
                    floor_z = -3.0f;
                vat.st = VAT_PROBE;
                vat.ticks = 0;
                vat.hit_ticks = 0;
                vat.stale_ticks = 0;
                vat.stage_ms = now_ms;
                snprintf(vat.msg, sizeof vat.msg, "Probing %.1f mm/s...", (double)VAT_PROBE_SPD);
                move(0, 0, floor_z, VAT_PROBE_SPD);
            } else if (now_ms - vat.stage_ms > 60000ull) {
                ((void (*)(int))(uintptr_t)Z_STOP)(0);
                vat.st = VAT_IDLE;
                vat_busy = 0;
                snprintf(vat.verdict, sizeof vat.verdict, "abort");
                snprintf(vat.msg, sizeof vat.msg, "Aborted: approach timeout");
            }
        }
    } else if (vat.st == VAT_PROBE) {
        vat.ticks++;
        if (gok)
            vat.stale_ticks = 0;
        else if (++vat.stale_ticks >= VAT_STALE_TICKS) {
            ((void (*)(int))(uintptr_t)Z_STOP)(0);
            vat.z_ret = vat_safe_lift_z(vat.z_now, vat.z_ret);
            snprintf(vat.verdict, sizeof vat.verdict, "abort");
            snprintf(vat.msg, sizeof vat.msg, "Aborted: force sensor signal lost");
            if (vat.z_ret > vat.z_now + 0.1) {
                vat.st = VAT_LIFT;
                vat.ticks = 0;
                vat.idle0 = lg_z_idle;
                vat.stage_ms = now_ms;
                move(0, 0, (float)vat.z_ret, VAT_LIFT_SPD);
            } else {
                vat.st = VAT_IDLE;
                vat_busy = 0;
            }
            pthread_mutex_unlock(&vat_lock);
            return;
        }
        if (zok && gok) {
            vat_rec_add(now_ms, VAT_PROBE, z, g_rel);
            if (g_rel > vat.g_peak)
                vat.g_peak = g_rel;
            if (!vat.has_300 && g_rel >= 300.0) { vat.z_300 = z; vat.has_300 = 1; }
            if (!vat.has_600 && g_rel >= 600.0) { vat.z_600 = z; vat.has_600 = 1; }
            if (!vat.has_1000 && g_rel >= 1000.0) { vat.z_1000 = z; vat.has_1000 = 1; }
        }
        if (lg_z_trig != vat.trig0) {
            vat_begin_hold(now_ms, 4, vat.z_now, g_rel);
        } else if (gok && (g_rel >= VAT_STOP_PEAK_G || (g_rel >= VAT_STOP_G && ++vat.hit_ticks >= 2))) {
            vat_begin_hold(now_ms, 2, vat.z_now, g_rel);
        } else if (now_ms - vat.stage_ms > 45000ull) {
            vat_begin_hold(now_ms, 5, vat.z_now, g_rel);
        } else {
            if (gok && g_rel < VAT_STOP_G)
                vat.hit_ticks = 0;
        }
    } else if (vat.st == VAT_HOLD) {
        vat.ticks++;
        if (zok && gok) {
            vat_rec_add(now_ms, VAT_HOLD, z, g_rel);
            if (g_rel > vat.g_peak)
                vat.g_peak = g_rel;
            if (g_rel > vat.hold_peak)
                vat.hold_peak = g_rel;
            vat.hold_ring[vat.hold_rn & 7] = g_rel;
            vat.hold_rn++;
            vat.z_hit = z;
        }
        if (vat.ticks >= VAT_HOLD_MIN_TICKS) {
            double g_cur = vat.g_now, recent_drop = 0.0;
            if (vat.hold_rn >= 4) {
                double s_new = 0.0;
                for (int i = 0; i < 4; i++)
                    s_new += vat.hold_ring[(vat.hold_rn - 1 - i) & 7];
                g_cur = s_new * 0.25;
                if (vat.hold_rn >= 8) {
                    double s_old = 0.0;
                    for (int i = 4; i < 8; i++)
                        s_old += vat.hold_ring[(vat.hold_rn - 1 - i) & 7];
                    recent_drop = (s_old * 0.25) - g_cur;
                }
            }
            double dz_now = vat.z_hit - vat.z_base;
            if (vat_hold_should_extend(vat.hit_kind, dz_now, vat.hold_peak, g_cur,
                                       recent_drop, vat.visc_pauses, vat.ticks)) {
                if (vat.ticks == VAT_HOLD_MIN_TICKS)
                    snprintf(vat.msg, sizeof vat.msg, "Thick resin — waiting for force to settle...");
            } else {
                vat.g_set = g_cur;
                vat.dz = dz_now;
                float next_spd = vat.probe_spd;
                const char *verd = "clean";
                int at_max = (vat.ticks >= VAT_HOLD_MAX_TICKS) ? 1 : 0;
                enum vat_hold_act act = vat_eval_hold(
                    vat.hit_kind, vat.dz, vat.hold_peak, vat.g_set,
                    recent_drop, vat.visc_pauses, at_max,
                    (int)(now_ms - vat.t0_ms), VAT_TEST_MAX_MS,
                    &next_spd, &verd);
                if (act == VAT_ACT_RETRY) {
                    float floor_z = (float)(vat.z_base - 1.0);
                    if (floor_z < -3.0f)
                        floor_z = -3.0f;
                    vat.visc_pauses++;
                    vat.probe_spd = next_spd;
                    vat.st = VAT_PROBE;
                    vat.ticks = 0;
                    vat.hit_ticks = 0;
                    vat.stale_ticks = 0;
                    vat.hold_peak = 0.0;
                    vat.hold_rn = 0;
                    vat.has_300 = vat.has_600 = vat.has_1000 = 0;
                    vat.stage_ms = now_ms;
                    snprintf(vat.msg, sizeof vat.msg, "Viscous resin — slowing probe to %.2f mm/s...", (double)vat.probe_spd);
                    move(0, 0, floor_z, vat.probe_spd);
                } else {
                    vat.ramp = (vat.has_300 && vat.has_1000) ? (vat.z_300 - vat.z_1000) : 0.0;
                    vat.has_res = 1;
                    snprintf(vat.verdict, sizeof vat.verdict, "%s", verd);
                    vat_save_logs();
                    vat.z_ret = vat_safe_lift_z(vat.z_hit, vat.z_ret);
                    if (vat.z_ret > vat.z_hit + 0.1) {
                        vat.st = VAT_LIFT;
                        vat.ticks = 0;
                        vat.idle0 = lg_z_idle;
                        vat.stage_ms = now_ms;
                        snprintf(vat.msg, sizeof vat.msg, "Lifting to %.0f mm...", vat.z_ret);
                        move(0, 0, (float)vat.z_ret, VAT_LIFT_SPD);
                    } else {
                        vat.st = VAT_IDLE;
                        vat_busy = 0;
                        snprintf(vat.msg, sizeof vat.msg, "Z=%.2f mm (dZ %+.2f mm)", vat.z_hit, vat.dz);
                    }
                }
            }
        }
    } else if (vat.st == VAT_LIFT) {
        vat.ticks++;
        if ((lg_z_idle != vat.idle0 && now_ms - vat.stage_ms > 1500ull) || now_ms - vat.stage_ms > 20000ull) {
            vat.st = VAT_IDLE;
            vat_busy = 0;
            if (strcmp(vat.verdict, "abort") != 0)
                snprintf(vat.msg, sizeof vat.msg, "Z=%.2f mm (dZ %+.2f mm)", vat.z_hit, vat.dz);
        }
    }
    pthread_mutex_unlock(&vat_lock);
}

static int sgvat_json(char *buf, size_t len)
{
    if (!vat_ok)
        return snprintf(buf, len, ",\"vat\":null");
    char msg[160], verd[24], tmsg[160];
    int st, nb, hr, hk, gon, gdet, gbeep, gtrip, vp;
    double zb, zn, gn, zh, dz, gp, gs, rm;
    pthread_mutex_lock(&vat_lock);
    st = vat.st;
    gon = vat_guard_on ? 1 : 0;
    gdet = vat_det_on < 0 ? 0 : (vat_det_on > 2 ? 2 : (int)vat_det_on);
    gbeep = vat_det_beep ? 1 : 0;
    gtrip = vat.g_job_tripped ? 1 : 0;
    vp = vat.visc_pauses;
    zb = vat.z_base;
    nb = vat.n_base;
    zn = vat.z_now;
    gn = vat.g_now;
    hr = vat.has_res;
    hk = vat.hit_kind;
    zh = vat.z_hit;
    dz = vat.dz;
    gp = vat.g_peak;
    gs = vat.g_set;
    rm = vat.ramp;
    js(msg, sizeof msg, vat.msg);
    js(verd, sizeof verd, vat.verdict);
    js(tmsg, sizeof tmsg, vat.g_trip_msg);
    pthread_mutex_unlock(&vat_lock);
    return snprintf(buf, len,
        ",\"vat\":{\"ok\":1,\"on\":%d,\"det\":%d,\"det_beep\":%d,\"trip\":%d,\"tmsg\":\"%s\",\"st\":%d,\"z_base\":%.3f,\"n_base\":%d,"
        "\"z_now\":%.2f,\"g_now\":%.0f,\"has_res\":%d,\"kind\":%d,\"vp\":%d,\"verdict\":\"%s\","
        "\"z_hit\":%.3f,\"dz\":%.3f,\"g_peak\":%.0f,\"g_set\":%.0f,\"ramp\":%.3f,\"msg\":\"%s\"}",
        gon, gdet, gbeep, gtrip, tmsg, st, zb, nb, zn, gn, hr, hk, vp, verd, zh, dz, gp, gs, rm, msg);
}
