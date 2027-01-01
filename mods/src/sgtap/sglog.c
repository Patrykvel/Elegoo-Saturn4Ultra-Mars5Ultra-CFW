/*
 * sglog.c - strain-gauge datalogger (step 8.3c), #included by sgtap.c (shares its
 * real_* pointers, owner checks and writer thread). See docs/strain_gauge_protocol.txt.
 *
 * - Parses the gauge board replies on the gauge tty (default /dev/ttyS1):
 *     01 03 04 v0 v1 v2 v3 c_hi c_lo, value = int32 LE, CRC-16/KERMIT (high byte first)
 *   Keeps the latest value, min/max of the current 0.5 s window and a short history.
 * - Follows the app's own log (/media/mmcblk0p2/log -> log1/log2, read only) for the
 *   print session (printer_main_routine enter/exit), layer number and phase. The log
 *   tick [..][..][..][TICK] is CLOCK_MONOTONIC in ms.
 * - Per session: <csvdir>/<YYYYmmdd_HHMMSS>_<printfile>.csv (+ .txt with metadata),
 *   one row every 0.5 s:
 *     time_utc,t_s,layer,phase,g,g_min,g_max,
 *     tank_c,wait_s,wait_end,heat_w,cpu,rel_v1,rel_v2,sep_deg,sep_kind,ret_v1,ret_v2,dl_peak_g,dl_f,expo_file,expo_set,expo_used,z_ret_mm,z_step_um
 *   value = raw/100 - zero (chitu's own units, same as its thresholds), zero = median
 *   of raw/100 over the 2 s before the session start. n = readings in the window.
 *   raw_min/raw_max = extremes of the window. g = (raw - ref) / k in grams, ref = mean
 *   raw_last of the calibrate rows once that phase is over (before: zero * 100, as
 *   noted in the .txt), k = raw counts per gram: 100.33 (calibrated ) or the
 *   number in <csvdir>/K (sign allowed), read at each session start. Weight on the plate
 *   -> negative with a positive k. tank_c = vat temperature in C (sgheat.c, empty when
 *   heating is not available). wait_s/wait_end/heat_w (sgwait.c): on the first row after each
 *   wait after retract: the wait used (s), settled|max|off, 1 = heated in the wait.
 *   cpu = the printer's CPU use in % (busy share of all cores over the last 2 s, sgsys.c; empty before the first value).
 *   rel_v1,rel_v2,sep_deg,sep_kind,ret_v1,ret_v2,dl_peak_g,dl_f (sgtilt.c): on the first row after a release / return: planned X tilt speeds
 *   in deg/s (v2 empty = one stage; see peel s2_cmd_ds for the applied command), Dynamic lift's separation angle in deg
 *   and how it ended (sep | nopeel | none), dl_peak_g = the peel peak of that release in g, dl_f = its start speed / the set speed, all empty when not applicable. csv_printf lines are limited to 383 chars.
 *   z_ret_mm,z_step_um (sgzmon.c): on the first row after the start of each exposure: the print height (mm: the app's Z step counter minus the Z zero of the machine settings) after the retract, and the step from the previous layer in um (the first layer: its height above the Z zero).
 *   expo_file,expo_set,expo_used (sgexpo.c): on the first row after each finished exposure: the print file's exposure time, the value set by the
 *   exposure override (empty = none) and the measured exposure (s). The wait row (the row with wait_s) carries the same three columns with the PLANNED
 *   values of its layer (file, set, used = set else file), next to z_ret_mm / z_step_um; the measured value follows on the first row after the exposure.
 *   Line 2 of the CSV = one quoted description per column (sgcolumns.h, same text in the .txt as column_help); data from line 3.
 * - <csvdir>/DISABLE stops new sessions. Oldest files deleted above 200 MB in total.
 * Env (tests): SGTAP_GAUGE (tty path prefix), SGTAP_LOG, SGTAP_CSVDIR.
 */
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "sgcolumns.h"

#define CSV_TOTAL_MAX  (200u << 20)
#define CSV_FILE_MAX   (50u << 20)
#define HIST           16384          /* ~6.8 min at 40 Hz (12K/M5U or 16K 40 Hz patch), ~54 min at 5 Hz UART */

/* sgweb.c (live feed, tare), #included after this file */
static void sgweb_session_start(void);
static void sgweb_calib(double ref);
static void sgweb_tick(void);
static void sgweb_fast_tick(void);
static double parse_sk(const char *p);
static int k_ok(double k);
/* sgheat.c */
static int sgheat_temp(double *c);
static void sgheat_tick(void);
/* sgwait.c */
static void sgwait_csv(char *buf, size_t len, char *heat_diag, size_t diag_len);
static void sgtilt_csv(char *buf, size_t len);
static void sgpeel_csv(char *buf, size_t len);
static void sgpeel_csv_reset(void);
static void sgtilt_mode_str(char *buf, size_t len);
static void sgexpo_csv(char *buf, size_t len);
static void sgexpo_plan_csv(char *buf, size_t len);
static const char *sgphase_app(const char *cur);    /* sgexpo.c: exact exposure/rest phase from chitu's own flag */
static void sgzmon_csv(char *buf, size_t len);
static void sgmx_on_print_file(const char *path);   /* sgmx.c / sgnoaa.c: auto-arm CFWMX .goo on reprint */
static void sgefc_on_print_file(const char *path);  /* sgefc.c / sgnoaa.c: auto-arm CFWEFC .goo on reprint */
static void sglumen_on_print_file(const char *path);/* sglumen_rt.c / sgnoaa.c: auto-arm CFWLUM .lumen.goo */
static void sgla_on_print_file(const char *path);   /* sglookahead_rt.c: shadow lookahead (.goo) */
static void sgla_on_session_end(void);              /* sglookahead_rt.c: release FD/ctx on job end */
static int sgsys_cpu(double *cpu);
static int sgheat_out(void);
static void sgheat_emergency_off(void);

static char sg_gauge[64] = "/dev/ttyS1";
static char sg_logpath[128] = "/media/mmcblk0p2/log";
static char sg_csvdir[128] = "/media/mmcblk0p2/sglog";

/* ---- gauge state, written by the app's reader thread, read by our writer thread ---- */
static pthread_mutex_t glock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_sample_cond = PTHREAD_COND_INITIALIZER;
static int g_sample_cond_mono;
static unsigned g_wake_seq;

static void sglog_sample_cond_init(void)
{
    pthread_condattr_t ca;
    if (pthread_condattr_init(&ca) == 0) {
        if (pthread_condattr_setclock(&ca, CLOCK_MONOTONIC) == 0 &&
            pthread_cond_init(&g_sample_cond, &ca) == 0) {
            g_sample_cond_mono = 1;
        }
        pthread_condattr_destroy(&ca);
    }
}
static int gauge_fd = -1;
static volatile int cs1237_fd = -1;
static int cs1237_have_prev, cs1237_rej, cs1237_crun, cs1237_raw_mode;
static int32_t cs1237_m0, cs1237_m1, cs1237_cand;
static unsigned char gbuf[64];
static int glen;
static int g_have;
static int32_t g_last, w_min, w_max;
static int32_t g_prev_unfilt;
static int g_have_unfilt;
static int w_n;
static uint32_t g_crc_bad, g_frames;
static struct { uint64_t ts; int32_t raw; uint8_t phase; uint8_t uniq; int16_t layer; } hist[HIST];
static volatile uint8_t s_phase_code;
static volatile int16_t s_layer_live = -1;
static unsigned hpos;
/* live effective gauge sample rate (fresh readings in the last 1.0 s), used to auto-adapt NRISE & GPOLL.
 * Skips <20 ms duplicate polls (uniq == 0) so fast polling of a slower ADC never inflates the rate. */
static int sg_gauge_hz(void)
{
    uint64_t now = now_us(), prev_ts = 0;
    int cnt = 0;
    unsigned pos;
    pthread_mutex_lock(&glock);
    pos = hpos;
    for (unsigned k = 0; k < 128 && k < pos; k++) {
        unsigned idx = (pos - 1u - k) % HIST;
        uint64_t ts = hist[idx].ts;
        if (!ts || now < ts || now - ts > 1000000u)
            break;
        if (hist[idx].uniq || !prev_ts || (prev_ts > ts && prev_ts - ts >= 20000u)) {
            cnt++;
            prev_ts = ts;
        }
    }
    pthread_mutex_unlock(&glock);
    return cnt;
}

static double sg_sqrt(double x)
{
    double r;
    if (x <= 0.0)
        return 0.0;
    r = x > 1.0 ? x : 1.0;
    for (int i = 0; i < 16; i++)
        r = 0.5 * (r + x / r);
    return r;
}

/* live gauge diagnostics over the last 2.0 s (max 128 samples): poll Hz, unique Hz, median dt ms, RMS noise (raw) */
static void sg_gauge_stats(double *hz_out, double *uhz_out, double *dt_ms_out, double *sd_raw_out)
{
    uint64_t now = now_us();
    uint64_t ts_buf[128];
    int32_t raw_buf[128];
    uint8_t uniq_buf[128];
    uint64_t dts[127];
    int n = 0, uniq = 0, ndt = 0;
    double hz = 0.0, uhz = 0.0, dt_ms = 0.0, sd = 0.0;
    unsigned pos;

    pthread_mutex_lock(&glock);
    pos = hpos;
    for (unsigned k = 0; k < 128 && k < pos; k++) {
        unsigned idx = (pos - 1u - k) % HIST;
        uint64_t ts = hist[idx].ts;
        if (!ts || now < ts || now - ts > 2000000u)
            break;
        ts_buf[n] = ts;
        raw_buf[n] = hist[idx].raw;
        uniq_buf[n] = hist[idx].uniq;
        n++;
    }
    pthread_mutex_unlock(&glock);

    if (n >= 2 && ts_buf[0] > ts_buf[n - 1]) {
        double span_s = (double)(ts_buf[0] - ts_buf[n - 1]) / 1e6;
        double sum = 0.0, mean, var = 0.0;
        if (span_s > 0.0) {
            hz = (double)(n - 1) / span_s;
            for (int i = n - 2; i >= 0; i--) {
                if (uniq_buf[i])
                    uniq++;
                if (ts_buf[i] > ts_buf[i + 1]) {
                    uint64_t d = ts_buf[i] - ts_buf[i + 1];
                    int j = ndt++;
                    while (j > 0 && dts[j - 1] > d) {
                        dts[j] = dts[j - 1];
                        j--;
                    }
                    dts[j] = d;
                }
            }
            uhz = (double)uniq / span_s;
            if (ndt > 0)
                dt_ms = (double)dts[ndt / 2] / 1e3;
        }
        for (int i = 0; i < n; i++)
            sum += (double)raw_buf[i];
        mean = sum / (double)n;
        for (int i = 0; i < n; i++) {
            double dv = (double)raw_buf[i] - mean;
            var += dv * dv;
        }
        sd = sg_sqrt(var / (double)n);
    }

    if (hz_out) *hz_out = hz;
    if (uhz_out) *uhz_out = uhz;
    if (dt_ms_out) *dt_ms_out = dt_ms;
    if (sd_raw_out) *sd_raw_out = sd;
}
/* the gauge readings for the tilt code (Dynamic lift, sgtilt.c): position counter, readings since a position, mean of the last n */
static unsigned sg_hist_pos(void)
{
    unsigned p;
    pthread_mutex_lock(&glock);
    p = hpos;
    pthread_mutex_unlock(&glock);
    return p;
}

/* Duplicate ADC polls do not prove liveness and must not count as rebounds.
 * Reject a backlog instead of deciding from a truncated prefix. */
static int sg_hist_since(unsigned *pos, int32_t *raw, int max, uint64_t *last_change)
{
    int n = 0;
    pthread_mutex_lock(&glock);
    if (hpos - *pos > HIST) {
        *pos = hpos;
        n = -1;
    }
    while (*pos != hpos) {
        unsigned idx = (*pos)++ % HIST;
        if (!hist[idx].uniq)
            continue;
        if (n == max) {
            *pos = hpos;
            n = -1;
            break;
        }
        raw[n++] = hist[idx].raw;
        *last_change = hist[idx].ts;
    }
    pthread_mutex_unlock(&glock);
    return n;
}

/* Wait for a new filtered gauge sample (hpos != seen_pos) or an explicit move wakeup
 * (g_wake_seq != wake_seq), with a short CLOCK_MONOTONIC safety timeout. Used only by
 * sgtilt.c on 40 Hz gauges during peel-detection waiting. */
static unsigned sg_sample_wake_seq(void)
{
    unsigned s;
    pthread_mutex_lock(&glock);
    s = g_wake_seq;
    pthread_mutex_unlock(&glock);
    return s;
}

static void sg_wake_sample(void)
{
    pthread_mutex_lock(&glock);
    g_wake_seq++;
    pthread_cond_broadcast(&g_sample_cond);
    pthread_mutex_unlock(&glock);
}

static int sg_wait_sample(unsigned seen_pos, unsigned wake_seq, int timeout_ms)
{
    struct timespec ts;
    int clk, rc;
    if (timeout_ms < 1)
        timeout_ms = 1;
    pthread_mutex_lock(&glock);
    if (!g_sample_cond_mono)
        sglog_sample_cond_init();
    if (hpos != seen_pos || g_wake_seq != wake_seq) {
        pthread_mutex_unlock(&glock);
        return 1;
    }
    clk = g_sample_cond_mono ? CLOCK_MONOTONIC : CLOCK_REALTIME;
    clock_gettime(clk, &ts);
    ts.tv_nsec += (long)timeout_ms * 1000000L;
    while (ts.tv_nsec >= 1000000000L) {
        ts.tv_nsec -= 1000000000L;
        ts.tv_sec++;
    }
    while (hpos == seen_pos && g_wake_seq == wake_seq) {
        rc = pthread_cond_timedwait(&g_sample_cond, &glock, &ts);
        if (rc != 0)
            break;
    }
    rc = (hpos != seen_pos || g_wake_seq != wake_seq);
    pthread_mutex_unlock(&glock);
    return rc;
}

/* Allow several missed conversions, including 5 Hz UART jitter. */
static uint64_t sg_change_timeout_us(int hz)
{
    return (hz > 0 ? hz >= 15 : SG_GAUGE_CS1237) ? 150000u : 500000u;
}

static int sg_hist_mean(int n, double *mean)      /* 1 = ok (at least one fresh unique reading within 2 s) */
{
    double s = 0;
    int k = 0;
    uint64_t now, next_ts = 0;
    pthread_mutex_lock(&glock);
    now = now_us();
    if (hpos == 0 || (now > hist[(hpos - 1u) % HIST].ts && now - hist[(hpos - 1u) % HIST].ts > 2000000u)) {
        pthread_mutex_unlock(&glock);
        return 0;
    }
    for (unsigned p = hpos; k < n && hpos - p < HIST && p != 0; ) {
        unsigned idx;
        uint64_t ts;
        p--;
        idx = p % HIST;
        ts = hist[idx].ts;
        if (now > ts && now - ts > 2000000u)
            break;
        if (!hist[idx].uniq && next_ts && next_ts >= ts && next_ts - ts < 20000u)
            continue;
        s += hist[idx].raw;
        next_ts = ts;
        k++;
    }
    pthread_mutex_unlock(&glock);
    if (!k)
        return 0;
    *mean = s / k;
    return 1;
}

/* 1 = at least one unique (changed) unfiltered reading arrived within win_us (catches dead or frozen ADC) */
static int sg_hist_changing(uint64_t win_us)
{
    uint64_t now;
    int ok = 0;
    pthread_mutex_lock(&glock);
    now = now_us();
    for (unsigned k = 0; k < 256 && k < hpos; k++) {
        unsigned idx = (hpos - 1u - k) % HIST;
        uint64_t ts = hist[idx].ts;
        if (!ts)
            break;
        if (now >= ts && now - ts > win_us)
            break;
        if (hist[idx].uniq) {
            ok = 1;
            break;
        }
    }
    pthread_mutex_unlock(&glock);
    return ok;
}

static volatile uint64_t gp_last_us;      /* gauge poll clock for the release sync (sgtilt.c): time of the app's last request */
static volatile double gp_dt_us = 196700; /* its interval, learned (150-260 ms replies only) */
static unsigned gp_n;
static volatile unsigned lg_lift2;        /* app log "lifting = 2" lines (end of a release) seen */
static char print_file[160];         /* last print file opened by the app */

static uint16_t crc_kermit(const unsigned char *p, int n)
{
    uint16_t c = 0;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = (c & 1) ? (c >> 1) ^ 0x8408 : c >> 1;
    }
    return c;
}

/* own decimal parser: with _GNU_SOURCE the new glibc headers turn strtoull/atoi into
 * __isoc23_* symbols that the printer's glibc 2.28 does not have */
static unsigned long long parse_u(const char *p)
{
    unsigned long long v = 0;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (unsigned)(*p++ - '0');
    return v;
}

static int is_print_file(const char *p);

/* "100.33" -> 100.33 (no strtod: keep the libc imports minimal) */
static double parse_k(const char *p)
{
    double v = 0, f = 0.1;
    while (*p == ' ')
        p++;
    for (; *p >= '0' && *p <= '9'; p++)
        v = v * 10 + (*p - '0');
    if (*p == '.')
        for (p++; *p >= '0' && *p <= '9'; p++, f /= 10)
            v += (*p - '0') * f;
    return v;
}

static int has_suffix(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcasecmp(s + a - b, suf) == 0;
}

/* called (owner process only) for every successful open of the app */
static void sglog_on_open(int fd, const char *path)
{
    if (!path)
        return;
    if (fd >= 0 && strncmp(path, sg_gauge, strlen(sg_gauge)) == 0) {
        pthread_mutex_lock(&glock);
        gauge_fd = fd;
        glen = 0;
        pthread_mutex_unlock(&glock);
        return;
    }
    if (is_print_file(path)) {
        pthread_mutex_lock(&glock);
        snprintf(print_file, sizeof print_file, "%s", path);
        pthread_mutex_unlock(&glock);
    }
}

static void sglog_on_close(int fd)
{
    if (fd == gauge_fd) {
        pthread_mutex_lock(&glock);
        gauge_fd = -1;
        glen = 0;
        pthread_mutex_unlock(&glock);
    }
}

/* app -> board: a new request starts a new reply */
static void sglog_on_write(int fd)
{
    if (fd == gauge_fd) {
        uint64_t t = now_us();
        if (gp_last_us) {
            double d = (double)(t - gp_last_us);
            if (d > 150000 && d < 260000) {
                gp_dt_us += (d - gp_dt_us) * (gp_n < 30 ? 0.2 : 0.01);
                gp_n++;
            }
        }
        gp_last_us = t;
        pthread_mutex_lock(&glock);
        glen = 0;
        pthread_mutex_unlock(&glock);
    }
}

static void sglog_push_raw_locked_u(int32_t v, int32_t unfilt)
{
    uint8_t uniq = (!g_have_unfilt || unfilt != g_prev_unfilt) ? 1u : 0u;
    g_prev_unfilt = unfilt;
    g_have_unfilt = 1;
    g_last = v;
    g_have = 1;
    if (!w_n || v < w_min)
        w_min = v;
    if (!w_n || v > w_max)
        w_max = v;
    w_n++;
    g_frames++;
    hist[hpos % HIST].ts = now_us();
    hist[hpos % HIST].raw = v;
    hist[hpos % HIST].phase = s_phase_code;
    hist[hpos % HIST].uniq = uniq;
    hist[hpos % HIST].layer = s_layer_live;
    hpos++;
    pthread_cond_broadcast(&g_sample_cond);
}

static void sglog_push_raw_locked(int32_t v)
{
    sglog_push_raw_locked_u(v, v);
}

/* Direct CS1237 ADC driver (/dev/cs1237_device, cs1237.ko): 4-byte LE signed 24-bit sample, 40 Hz.
 * Kernel GPIO bit-banging produces occasional bit-shift glitches (raw << k, raw >> 1, rail reads) and
 * 100..200 ms (4..8 sample) sinc3 settling bursts if SCLK is preempted >100 us (CS1237 power-down/wakeup).
 * Stage 1 holds the trusted anchor across up to 10 consecutive burst samples (250 ms) when >220k counts away
 * from m0, m1, and linear velocity continuation — zero added latency on real squeeze/peel ramps — and re-anchors
 * on genuine sustained step changes. Stage 2 recursive 3-point median (25 ms = 1-sample latency at 40 Hz)
 * strips any remaining sub-threshold single-sample glitches. */
#define CS1237_STEP_MAX       220000
#define CS1237_STEP_MAX_MOVE  650000  /* allow fast 70..144 deg/s peel ramps during lift/drop/rest */
#define CS1237_VEL_MAX        350000
#define CS1237_VEL_MAX_MOVE   800000
#define CS1237_HOLD_MAX       10
#define CS1237_REJ_MAX        16

static int32_t cs1237_median3(int32_t a, int32_t b, int32_t c)
{
    if (a > b) {
        int32_t t = a;
        a = b;
        b = t;
    }
    if (b > c)
        b = c;
    return a > b ? a : b;
}

static void cs1237_reset_locked(void)
{
    cs1237_have_prev = 0;
    cs1237_rej = 0;
    cs1237_crun = 0;
}

static void sglog_on_cs1237_open(int fd)
{
    int raw = access("/tmp/cs1237_fixed", F_OK) == 0;
    pthread_mutex_lock(&glock);
    cs1237_fd = fd;
    cs1237_raw_mode = raw;
    cs1237_reset_locked();
    pthread_mutex_unlock(&glock);
}

static void sglog_on_cs1237_close(int fd)
{
    if (fd == cs1237_fd) {
        pthread_mutex_lock(&glock);
        cs1237_fd = -1;
        cs1237_reset_locked();
        pthread_mutex_unlock(&glock);
    }
}

static void sglog_on_cs1237_read(const void *buf)
{
    uint32_t raw;
    int32_t v, d0, d1, vel, dp, out;
    memcpy(&raw, buf, 4);
    v = (raw & 0x800000u) ? (int32_t)(raw | 0xff000000u) : (int32_t)(raw & 0x00ffffffu);
    pthread_mutex_lock(&glock);
    if (v == 0x7fffff || v == -0x800000) {
        g_crc_bad++;
        pthread_mutex_unlock(&glock);
        return;
    }
    if (cs1237_raw_mode) {
        sglog_push_raw_locked(v);
        pthread_mutex_unlock(&glock);
        return;
    }
    if (cs1237_have_prev == 0) {
        cs1237_cand = v;
        cs1237_have_prev = 1;
        pthread_mutex_unlock(&glock);
        return;
    }
    if (cs1237_have_prev == 1) {
        int32_t ds = v - cs1237_cand;
        if (ds > CS1237_STEP_MAX || ds < -CS1237_STEP_MAX) {
            cs1237_cand = v;
            g_crc_bad++;
            pthread_mutex_unlock(&glock);
            return;
        }
        cs1237_m1 = cs1237_cand;
        cs1237_m0 = v;
        cs1237_rej = 0;
        cs1237_crun = 0;
        cs1237_have_prev = 2;
        sglog_push_raw_locked(cs1237_m1);
        sglog_push_raw_locked(cs1237_m0);
        pthread_mutex_unlock(&glock);
        return;
    }
    int moving = (s_phase_code == 1 || s_phase_code == 2 || s_phase_code == 6); /* lift / drop / rest */
    int32_t step_max = moving ? CS1237_STEP_MAX_MOVE : CS1237_STEP_MAX;
    int32_t vel_max = moving ? CS1237_VEL_MAX_MOVE : CS1237_VEL_MAX;
    d0 = v - cs1237_m0;
    d1 = v - cs1237_m1;
    vel = cs1237_m0 - cs1237_m1;
    if (vel > vel_max)
        vel = vel_max;
    else if (vel < -vel_max)
        vel = -vel_max;
    dp = v - (cs1237_m0 + vel);
    if ((d0 > step_max || d0 < -step_max) &&
        (d1 > step_max || d1 < -step_max) &&
        (dp > step_max || dp < -step_max)) {
        int32_t dc = v - cs1237_cand;
        if (cs1237_crun > 0 && dc >= -step_max && dc <= step_max)
            cs1237_crun++;
        else
            cs1237_crun = 1;
        cs1237_cand = v;
        cs1237_rej++;
        if (cs1237_crun <= CS1237_HOLD_MAX && cs1237_rej <= CS1237_REJ_MAX) {
            g_crc_bad++;
            pthread_mutex_unlock(&glock);
            return;
        }
        cs1237_m0 = cs1237_m1 = v;
        cs1237_rej = 0;
        cs1237_crun = 0;
        sglog_push_raw_locked(v);
        pthread_mutex_unlock(&glock);
        return;
    }
    cs1237_rej = 0;
    cs1237_crun = 0;
    out = cs1237_median3(cs1237_m1, cs1237_m0, v);
    cs1237_m1 = out;
    cs1237_m0 = v;
    sglog_push_raw_locked_u(out, v);
    pthread_mutex_unlock(&glock);
}

/* board -> app bytes: reassemble 9-byte replies (they arrive as "01" + 8 bytes) */
#if !SG_GAUGE_CS1237
#define BLD_CHUNKS 64
#define BLD_CSZ    256
#define BLD_SIZE   (BLD_CHUNKS * BLD_CSZ)
static volatile int bld_st;            /* 0 idle, 1 dumping, 2 done, -1 error */
static volatile int bld_idx, bld_retries;
static uint64_t bld_last_us;
static char bld_err[64];
static unsigned char bld_img[BLD_SIZE];
static unsigned char bld_rx[BLD_CSZ + 8];
static int bld_rxlen;

static void bld_send_chunk_locked(int idx)
{
    unsigned char cmd[4];
    if (gauge_fd < 0 || !real_write)
        return;
    cmd[0] = 0xAA;
    cmd[1] = 0x04;
    cmd[2] = (unsigned char)idx;
    cmd[3] = (unsigned char)(idx ^ 0xFF);
    bld_last_us = now_us();
    (void)real_write(gauge_fd, cmd, 4);
}

static void bld_save_file_locked(void)
{
    char path[192], tmp[200];
    int fd;
    snprintf(path, sizeof path, "%s/stm32_bl.bin", sg_csvdir);
    snprintf(tmp, sizeof tmp, "%s/stm32_bl.tmp", sg_csvdir);
    fd = real_open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        snprintf(bld_err, sizeof bld_err, "cannot open stm32_bl.bin");
        bld_st = -1;
        return;
    }
    if (real_write(fd, bld_img, BLD_SIZE) == BLD_SIZE) {
        fsync(fd);
        real_close(fd);
        rename(tmp, path);
        bld_st = 2;
        bld_err[0] = 0;
    } else {
        real_close(fd);
        unlink(tmp);
        snprintf(bld_err, sizeof bld_err, "short write stm32_bl.bin");
        bld_st = -1;
    }
}

static void bld_on_bytes_locked(const unsigned char *p, size_t n)
{
    if (bld_st != 1)
        return;
    while (n) {
        size_t k = sizeof bld_rx - (size_t)bld_rxlen;
        if (k > n)
            k = n;
        memcpy(bld_rx + bld_rxlen, p, k);
        bld_rxlen += (int)k;
        p += k;
        n -= k;
        while (bld_rxlen > 0) {
            if (bld_rx[0] != 0x55) {
                memmove(bld_rx, bld_rx + 1, (size_t)--bld_rxlen);
                continue;
            }
            if (bld_rxlen < 4)
                break;
            if (bld_rx[1] != 0x04 || bld_rx[2] != (unsigned char)bld_idx ||
                bld_rx[3] != (unsigned char)(bld_idx ^ 0xFF)) {
                memmove(bld_rx, bld_rx + 1, (size_t)--bld_rxlen);
                continue;
            }
            if (bld_rxlen < 4 + BLD_CSZ + 2)
                break;
            {
                uint16_t calc = crc_kermit(bld_rx + 4, BLD_CSZ);
                uint16_t got = (uint16_t)((unsigned)bld_rx[4 + BLD_CSZ] |
                                          ((unsigned)bld_rx[4 + BLD_CSZ + 1] << 8));
                if (calc == got) {
                    memcpy(bld_img + bld_idx * BLD_CSZ, bld_rx + 4, BLD_CSZ);
                    bld_rxlen -= (4 + BLD_CSZ + 2);
                    if (bld_rxlen > 0)
                        memmove(bld_rx, bld_rx + 4 + BLD_CSZ + 2, (size_t)bld_rxlen);
                    bld_idx++;
                    bld_retries = 0;
                    if (bld_idx >= BLD_CHUNKS)
                        bld_save_file_locked();
                    else
                        bld_send_chunk_locked(bld_idx);
                    return;
                }
                memmove(bld_rx, bld_rx + 1, (size_t)--bld_rxlen);
            }
        }
    }
}

static int bl_dump_start(char *res, size_t rlen)
{
    pthread_mutex_lock(&glock);
    if (gauge_fd < 0) {
        pthread_mutex_unlock(&glock);
        snprintf(res, rlen, "error: gauge UART not open");
        return -1;
    }
    if (bld_st == 1) {
        pthread_mutex_unlock(&glock);
        snprintf(res, rlen, "error: dump already running");
        return -1;
    }
    bld_idx = 0;
    bld_retries = 0;
    bld_rxlen = 0;
    bld_err[0] = 0;
    bld_st = 1;
    bld_send_chunk_locked(0);
    pthread_mutex_unlock(&glock);
    snprintf(res, rlen, "ok");
    return 0;
}

static void bl_dump_tick(void)
{
    pthread_mutex_lock(&glock);
    if (bld_st == 1 && now_us() - bld_last_us > 1500000u) {
        if (bld_retries < 5) {
            bld_retries++;
            bld_rxlen = 0;
            bld_send_chunk_locked(bld_idx);
        } else {
            snprintf(bld_err, sizeof bld_err, "no reply from STM32 at chunk %d (dump-bl FW?)", bld_idx);
            bld_st = -1;
        }
    }
    pthread_mutex_unlock(&glock);
}

static int bl_dump_json(char *buf, size_t len)
{
    int st, idx;
    char err[64];
    pthread_mutex_lock(&glock);
    st = bld_st;
    idx = bld_idx;
    snprintf(err, sizeof err, "%s", bld_err);
    pthread_mutex_unlock(&glock);
    return snprintf(buf, len, ",\"bl\":{\"st\":%d,\"n\":%d,\"tot\":%d,\"err\":\"%s\"}",
                    st, idx, BLD_CHUNKS, err);
}
#else
static void bld_on_bytes_locked(const unsigned char *p, size_t n) { (void)p; (void)n; }
static int bl_dump_start(char *res, size_t rlen)
{
    snprintf(res, rlen, "error: STM32 bootloader dump is 16K only");
    return -1;
}
static void bl_dump_tick(void) {}
static int bl_dump_json(char *buf, size_t len) { return snprintf(buf, len, ",\"bl\":null"); }
#endif

static void sglog_on_read(int fd, const unsigned char *p, size_t n)
{
    if (fd != gauge_fd)
        return;
    pthread_mutex_lock(&glock);
    bld_on_bytes_locked(p, n);
    while (n) {
        size_t k = sizeof gbuf - (size_t)glen;
        if (k > n)
            k = n;
        memcpy(gbuf + glen, p, k);
        glen += (int)k;
        p += k;
        n -= k;
        for (;;) {
            while (glen > 0 && gbuf[0] != 0x01) {      /* resync on the start byte */
                memmove(gbuf, gbuf + 1, (size_t)--glen);
            }
            if (glen < 9)
                break;
            if (gbuf[1] == 0x03 && gbuf[2] == 0x04) {
                uint16_t c = crc_kermit(gbuf, 7);
                if (gbuf[7] == (c >> 8) && gbuf[8] == (c & 0xff)) {
                    int32_t v = (int32_t)((uint32_t)gbuf[3] | (uint32_t)gbuf[4] << 8 |
                                          (uint32_t)gbuf[5] << 16 | (uint32_t)gbuf[6] << 24);
                    sglog_push_raw_locked(v);
                    glen -= 9;
                    memmove(gbuf, gbuf + 9, (size_t)glen);
                    continue;
                }
                g_crc_bad++;
            }
            memmove(gbuf, gbuf + 1, (size_t)--glen);   /* not a reply: drop one byte */
        }
    }
    pthread_mutex_unlock(&glock);
}

/* ---- session / CSV (writer thread only) ---- */
static int s_active, s_pending;       /* pending: CSV opens 1 s after the start line */
static volatile int lg_heat_on;                 /* the app's tank heater output: 1 after "heat_control on", 0 after "heat_control off" (shown as the yellow dot in the Status card) */
static volatile int lg_last_layer, lg_print_done; /* post-print fan guard: chitu turns fan off after last-layer Z lift ~36 s before printer_main_routine exit */
static volatile int lg_print_paused, lg_print_idle; /* pause/idle tracking independent of CSV logging DISABLE */
static volatile unsigned lg_z_idle, lg_x_idle, lg_z_trig;   /* app log: "axis 0 is idle" / "sg_trig" lines seen (sgheat.c plate move) */
static uint64_t lg_z_top_ms, lg_cal_done_ms;                /* tick_ms of "index 0 max stop" / "sg_calibrate done" (top-Z deadlock guard) */
static void z_clear_deadlock(const char *why);              /* sgheat.c: disarm Z_ARMED on top-of-Z false sg_trig deadlock */
static uint64_t s_idle_tick;           /* log tick of the first of the consecutive IDLE state lines, 0 = none */
static uint64_t s_start_us;
static int s_layer = -1;
static char s_phase[16] = "start";
static pthread_mutex_t phase_lock = PTHREAD_MUTEX_INITIALIZER;

static void get_phase_copy(char *out, size_t len)
{
    if (!out || !len)
        return;
    pthread_mutex_lock(&phase_lock);
    snprintf(out, len, "%s", s_phase);
    pthread_mutex_unlock(&phase_lock);
}
static int32_t s_zero;
static double s_ref, s_k = SG_GAUGE_K_DEFAULT, cal_sum;   /* grams: (raw - s_ref) / s_k */
static int cal_n, cal_done;
static char txt_name[256];
static char csv_path[256];
static int csv_fd = -1;
static uint32_t csv_bytes;

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static long file_size(const char *path)
{
    int fd = real_open(path, O_RDONLY | O_CLOEXEC);
    long n;
    if (fd < 0)
        return 0;
    n = lseek(fd, 0, SEEK_END);
    real_close(fd);
    return n < 0 ? 0 : n;
}

/* delete the oldest files (names start with the date) while the total is too big */
static void retention(void)
{
    static char names[512][80];
    static char *ptr[512];
    char path[256];
    unsigned long total = 0;
    int n = 0, i;
    DIR *d = opendir(sg_csvdir);
    struct dirent *e;
    if (!d)
        return;
    while ((e = readdir(d)) && n < 512)
        if (has_suffix(e->d_name, ".csv") || has_suffix(e->d_name, ".gz") || has_suffix(e->d_name, ".txt")) {
            snprintf(names[n], sizeof names[n], "%s", e->d_name);
            ptr[n] = names[n];
            n++;
        }
    closedir(d);
    qsort(ptr, (size_t)n, sizeof ptr[0], cmp_str);
    for (i = 0; i < n; i++) {
        snprintf(path, sizeof path, "%s/%s", sg_csvdir, ptr[i]);
        total += (unsigned long)file_size(path);
    }
    for (i = 0; i < n && total > CSV_TOTAL_MAX; i++) {
        snprintf(path, sizeof path, "%s/%s", sg_csvdir, ptr[i]);
        total -= (unsigned long)file_size(path);
        unlink(path);
    }
}

static int csv_printf(const char *fmt, ...)
{
    char line[1536];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (csv_fd < 0 || n <= 0 || csv_bytes > CSV_FILE_MAX)
        return -1;
    if (n > (int)sizeof line - 1)
        n = sizeof line - 1;
    if (real_write(csv_fd, line, (size_t)n) == n)
        csv_bytes += (uint32_t)n;
    return n;
}

static void sg_cfw_ver(char *buf, size_t len)
{
    char raw[128];
    int fd;
    ssize_t r;
    const char *p, *v;
    size_t o = 0;
    if (!len)
        return;
    buf[0] = 0;
    fd = real_open("/customer/mod/VERSION", O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        snprintf(buf, len, "unknown");
        return;
    }
    r = real_read(fd, raw, sizeof raw - 1);
    real_close(fd);
    if (r <= 0) {
        snprintf(buf, len, "unknown");
        return;
    }
    raw[r] = 0;
    /* Prefer explicit version token like "V1.5.5" if present, else trimmed prefix before '(' */
    v = NULL;
    for (p = raw; *p && *p != '\r' && *p != '\n' && *p != '('; p++) {
        if ((*p == 'V' || *p == 'v') && p[1] >= '0' && p[1] <= '9' &&
            (p == raw || p[-1] == ' ' || p[-1] == '-' || p[-1] == '_')) {
            v = p;
            break;
        }
    }
    if (v) {
        for (p = v; *p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' &&
             *p != '(' && *p != ';' && *p != ',' && *p != '"' && *p != '[' && *p != ']'; p++) {
            if (o + 1 < len)
                buf[o++] = *p;
        }
    } else {
        for (p = raw; *p == ' ' || *p == '\t'; p++)
            ;
        for (; *p && *p != '\r' && *p != '\n' && *p != '('; p++) {
            if (*p == ';' || *p == ',' || *p == '"' || *p == '[' || *p == ']')
                continue;
            if (o + 1 < len)
                buf[o++] = *p;
        }
        while (o > 0 && (buf[o - 1] == ' ' || buf[o - 1] == '\t'))
            o--;
    }
    buf[o] = 0;
    if (!buf[0])
        snprintf(buf, len, "unknown");
}

static int cmp_i32(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    return (x > y) - (x < y);
}

static uint64_t s_wait0_us;     /* start of the first wait of the session (phase wait), 0 = not yet */

static void session_start(uint64_t start_us)
{
    int32_t v[64];                                /* the readings of 2 s (~10); not HIST: it is 4096 now */
    int n = 0;
    s_active = 1;
    s_idle_tick = 0;
    s_pending = 1;
    s_start_us = start_us;
    s_wait0_us = 0;                               /* t_wait_hms counts from the first wait of the session */
    s_layer = -1;
    s_layer_live = -1;
    s_phase_code = 10;
    pthread_mutex_lock(&phase_lock);
    snprintf(s_phase, sizeof s_phase, "start");
    pthread_mutex_unlock(&phase_lock);
    /* zero = median of raw/100 over the 2 s before the start line */
    pthread_mutex_lock(&glock);
    for (unsigned i = 0; i < HIST && i < hpos; i++) {
        unsigned k = (hpos - 1 - i) % HIST;
        if (n < 64 && hist[k].ts <= start_us && hist[k].ts + 2000000u >= start_us)
            v[n++] = hist[k].raw / 100;
    }
    s_zero = n ? 0 : (g_have ? g_last / 100 : 0);
    pthread_mutex_unlock(&glock);
    if (n) {
        qsort(v, (size_t)n, sizeof v[0], cmp_i32);
        s_zero = v[n / 2];
    }
    s_ref = s_zero * 100.0;
    cal_sum = 0;
    cal_n = cal_done = 0;
    s_k = SG_GAUGE_K_DEFAULT;
    {
        char path[160], buf[32];
        int fd;
        ssize_t r;
        snprintf(path, sizeof path, "%s/K", sg_csvdir);
        fd = real_open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            r = real_read(fd, buf, sizeof buf - 1);
            real_close(fd);
            buf[r > 0 ? r : 0] = 0;
            if (k_ok(parse_sk(buf)))
                s_k = parse_sk(buf);
        }
    }
    sgpeel_csv_reset();
    sgweb_session_start();
}

static int is_print_file(const char *p)
{
    static const char *const ext[] = {".ctb", ".goo", ".prz", ".cbddlp", ".jxs", ".pwmx",
                                      ".pm4u", ".photon", ".photons", NULL};
    for (int i = 0; ext[i]; i++)
        if (has_suffix(p, ext[i]))
            return 1;
    return 0;
}

/* fallback: the print file the app has open right now (/proc/self/fd) */
static void print_file_from_fds(char *out, size_t len)
{
    char link[48], target[160];
    DIR *d = opendir("/proc/self/fd");
    struct dirent *e;
    ssize_t n;
    if (!d)
        return;
    while ((e = readdir(d))) {
        snprintf(link, sizeof link, "/proc/self/fd/%s", e->d_name);
        n = readlink(link, target, sizeof target - 1);
        if (n <= 0)
            continue;
        target[n] = 0;
        if (is_print_file(target)) {
            snprintf(out, len, "%s", target);
            break;
        }
    }
    closedir(d);
}

static void csv_open(void)
{
    char base[64], name[256], ts[32], file[160], cfw_ver[32], tilt_mode[48];
    const char *b;
    struct timespec rt;
    struct tm tm;
    int i, hz;

    sg_cfw_ver(cfw_ver, sizeof cfw_ver);
    sgtilt_mode_str(tilt_mode, sizeof tilt_mode);
    hz = sg_gauge_hz();

    file[0] = 0;
    print_file_from_fds(file, sizeof file);       /* what is open now wins */
    if (!*file) {
        pthread_mutex_lock(&glock);
        snprintf(file, sizeof file, "%s", print_file);
        pthread_mutex_unlock(&glock);
    }
    if (*file) {
        sgmx_on_print_file(file);
        sgefc_on_print_file(file);
        sglumen_on_print_file(file);
        sgla_on_print_file(file);
    }
    b = strrchr(file, '/');
    snprintf(base, sizeof base, "%s", b ? b + 1 : (*file ? file : "unknown"));
    if ((b = strrchr(base, '.')))
        base[b - base] = 0;
    for (i = 0; base[i]; i++)                     /* keep file names Excel/FAT friendly */
        if (!((base[i] >= 'a' && base[i] <= 'z') || (base[i] >= 'A' && base[i] <= 'Z') ||
              (base[i] >= '0' && base[i] <= '9') || base[i] == '-' || base[i] == '.'))
            base[i] = '_';
    clock_gettime(CLOCK_REALTIME, &rt);
    gmtime_r(&rt.tv_sec, &tm);
    if (tm.tm_year + 1900 >= 2020)
        strftime(ts, sizeof ts, "%Y%m%d_%H%M%S", &tm);
    else                                          /* clock not set yet */
        snprintf(ts, sizeof ts, "boot%llu", (unsigned long long)(now_us() / 1000000u));

    mkdir(sg_csvdir, 0755);
    retention();
    snprintf(name, sizeof name, "%s/%s_%s.txt", sg_csvdir, ts, base);
    snprintf(txt_name, sizeof txt_name, "%s", name);
    csv_fd = real_open(name, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    csv_bytes = 0;
    csv_printf("printer=%s\ncfw=%s\ntilt_mode=%s\ngauge_hz=%d\n"
               "lcd=%ux%u (%.2fx%.2f mm) heater=%d cs1237=%d peakmin=%.1f\n",
               SG_BOARD, cfw_ver, tilt_mode, hz, (unsigned)SG_LCD_W, (unsigned)SG_LCD_H,
               (double)SG_LCD_MM_W, (double)SG_LCD_MM_H,
               (int)SG_HAS_HEATER, (int)SG_GAUGE_CS1237, (double)SG_PEEL_PEAKMIN);
    csv_printf("print_file=%s\nstart_mono_s=%.3f\nzero=%d\n", file, s_start_us / 1e6, (int)s_zero);
    csv_printf("units=value = raw/100 - zero (chitu sg units, e.g. probe ths 55, level 4000)\n");
    csv_printf("k=%.2f\ngrams=g = (raw - ref) / k, ref = zero*100 until calibrate ends\n", s_k);
    csv_printf("columns=");
    for (unsigned ci = 0; ci < sizeof csv_cols / sizeof csv_cols[0]; ci++)
        csv_printf("%s%s", ci ? "," : "", csv_cols[ci][0]);
    csv_printf("\n");
    csv_printf("column_help:\n");
    for (unsigned ci = 0; ci < sizeof csv_cols / sizeof csv_cols[0]; ci++)
        csv_printf("  %-18s = %s\n", csv_cols[ci][0], csv_cols[ci][1]);
    if (csv_fd >= 0)
        real_close(csv_fd);
    snprintf(name, sizeof name, "%s/%s_%s.csv", sg_csvdir, ts, base);
    snprintf(csv_path, sizeof csv_path, "%s", name);
    csv_fd = real_open(name, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    csv_bytes = 0;
    for (unsigned ci = 0; ci < sizeof csv_cols / sizeof csv_cols[0]; ci++)
        csv_printf("%s%s", ci ? "," : "", csv_cols[ci][0]);
    csv_printf("\n");
    /* line 2: one quoted description per column (cell 0 embeds printer + session metadata); data starts on line 3 */
    csv_printf("\"%s [%s; %.1fx%.1fmm; h=%d; cs=%d; cfw=%s; tilt=%s; hz=%d]\"", csv_cols[0][1],
               SG_BOARD, (double)SG_LCD_MM_W, (double)SG_LCD_MM_H,
               (int)SG_HAS_HEATER, (int)SG_GAUGE_CS1237, cfw_ver, tilt_mode, hz);
    for (unsigned ci = 1; ci < sizeof csv_cols / sizeof csv_cols[0]; ci++)
        csv_printf(",\"%s\"", csv_cols[ci][1]);
    csv_printf("\n");
}

/* calibrate phase over: its mean raw becomes the grams reference (noted in the .txt) */
static void calib_done(void)
{
    int fd;
    cal_done = 1;
    if (!cal_n)
        return;
    s_ref = cal_sum / cal_n;
    sgweb_calib(s_ref);
    fd = real_open(txt_name, O_WRONLY | O_APPEND | O_CLOEXEC);
    if (fd >= 0) {
        char line[96];
        int n = snprintf(line, sizeof line, "ref_calibrate=%.1f (mean raw_last of %d rows)\n",
                         s_ref, cal_n);
        if (real_write(fd, line, (size_t)n) < 0)
            n = 0;
        real_close(fd);
    }
}

static void gzip_job_async(const char *cpath, const char *ppath)
{
    pid_t p1;
    if (!cpath || !*cpath || getenv("SGTAP_NO_GZIP") || access("/bin/gzip", X_OK) != 0)
        return;
    p1 = fork();
    if (p1 < 0)
        return;
    if (p1 == 0) {
        pid_t p2 = fork();
        if (p2 == 0) {
            if (nice(10) < 0) { /* best-effort priority */ }
            sleep(1); /* let any final layer peel_log write flush before compressing */
            {
                pid_t g1 = fork();
                if (g1 == 0) {
                    execl("/bin/gzip", "gzip", "-f", cpath, (char *)NULL);
                    _exit(127);
                }
                if (g1 > 0)
                    (void)waitpid(g1, NULL, 0);
            }
            if (ppath && *ppath && file_size(ppath) > 0) {
                pid_t g2 = fork();
                if (g2 == 0) {
                    execl("/bin/gzip", "gzip", "-f", ppath, (char *)NULL);
                    _exit(127);
                }
                if (g2 > 0)
                    (void)waitpid(g2, NULL, 0);
            }
            _exit(0);
        }
        _exit(0);
    }
    (void)waitpid(p1, NULL, 0);
}

static void session_end(void)
{
    char cpath[256], ppath[272];
    cpath[0] = ppath[0] = 0;
    if (csv_fd >= 0) {
        real_close(csv_fd);
        snprintf(cpath, sizeof cpath, "%s", csv_path);
    }
    csv_fd = -1;
    csv_path[0] = 0;
    if (txt_name[0] && s_layer >= 0 && s_start_us) {
        int fd = real_open(txt_name, O_WRONLY | O_APPEND | O_CLOEXEC);
        if (fd >= 0) {
            char line[96];
            uint64_t now = now_us();
            unsigned long secs = now > s_start_us ? (unsigned long)((now - s_start_us) / 1000000u) : 0;
            int n = snprintf(line, sizeof line, "summary_layers=%d summary_secs=%lu\n", s_layer + 1, secs);
            if (n > 0 && real_write(fd, line, (size_t)n) < 0)
                n = 0;
            real_close(fd);
        }
    }
    s_active = s_pending = 0;
    s_phase_code = 0;
    sgla_on_session_end();
    s_layer_live = -1;
    if (cpath[0]) {
        size_t cl = strlen(cpath);
        if (cl > 4 && strcmp(cpath + cl - 4, ".csv") == 0 && cl + 6 < sizeof ppath) {
            memcpy(ppath, cpath, cl - 4);
            memcpy(ppath + cl - 4, ".peel.csv", 10);
        }
        gzip_job_async(cpath, ppath);
    }
}

static void csv_row(void)
{
    int32_t last, mn, mx;
    int n, have;
    char ts[32], layer[12], tank[16] = "", wait[40], heat_diag[48], cpu[12] = "", tilt[96], peel[704], expo[48], zmon[40], thms[16] = ",";
    double cp;
    double tc;
    struct timespec rt;
    struct tm tm;
    uint64_t now = now_us();

    pthread_mutex_lock(&glock);
    last = g_last; mn = w_min; mx = w_max; n = w_n; have = g_have;
    w_n = 0;                                      /* next window */
    pthread_mutex_unlock(&glock);
    if (!s_active)
        return;
    if (s_pending) {
        if (now < s_start_us + 1000000u)          /* let the app open the print file */
            return;
        s_pending = 0;
        csv_open();
    }
    if (!n)
        mn = mx = last;
    clock_gettime(CLOCK_REALTIME, &rt);
    gmtime_r(&rt.tv_sec, &tm);
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tm);
    if (s_layer >= 0)
        snprintf(layer, sizeof layer, "%d", s_layer);
    else
        layer[0] = 0;
    char ph_cur[16];
    get_phase_copy(ph_cur, sizeof ph_cur);
    if (!cal_done && cal_n && strcmp(ph_cur, "calibrate") != 0)
        calib_done();
    if (have && !cal_done && strcmp(ph_cur, "calibrate") == 0) {
        cal_sum += last;
        cal_n++;
    }
    if (sgheat_temp(&tc))
        snprintf(tank, sizeof tank, "%.2f", tc);
    sgwait_csv(wait, sizeof wait, heat_diag, sizeof heat_diag);
    sgtilt_csv(tilt, sizeof tilt);
    sgpeel_csv(peel, sizeof peel);
    sgexpo_csv(expo, sizeof expo);
    if (strcmp(wait, ",,,") != 0 && strcmp(expo, ",,,") == 0)       /* the wait row also carries the planned exposure of its layer (z_ret_mm / z_step_um are on it already) */
        sgexpo_plan_csv(expo, sizeof expo);
    sgzmon_csv(zmon, sizeof zmon);
    if (!s_wait0_us && strcmp(ph_cur, "wait") == 0)
        s_wait0_us = now;
    if (s_wait0_us) {
        unsigned long ws = (unsigned long)((now - s_wait0_us) / 1000000u);
        snprintf(thms, sizeof thms, ",%02lu:%02lu:%02lu", ws / 3600, ws / 60 % 60, ws % 60);
    }
    if (sgsys_cpu(&cp))
        snprintf(cpu, sizeof cpu, "%.1f", cp);
    {
        const char *ph = sgphase_app(ph_cur);
        if (have)
            csv_printf("%s.%03ld,%.3f,%s,%s,%.1f,%.1f,%.1f,%s%s,%s%s%s%s%s,%d%s%s\n", ts,
                       rt.tv_nsec / 1000000, (now - s_start_us) / 1e6, layer, ph,
                       (last - s_ref) / s_k, (mn - s_ref) / s_k, (mx - s_ref) / s_k, tank, wait, cpu, tilt, expo, zmon, thms, sgheat_out(), heat_diag, peel);
        else
            csv_printf("%s.%03ld,%.3f,%s,%s,,,,%s%s,%s%s%s%s%s,%d%s%s\n", ts, rt.tv_nsec / 1000000,
                       (now - s_start_us) / 1e6, layer, ph, tank, wait, cpu, tilt, expo, zmon, thms, sgheat_out(), heat_diag, peel);
    }
}

/* ---- app log follower (writer thread only) ---- */
static int lf_fd = -1, lf_started;
static long lf_off;
static char lf_target[160];
static char lf_part[512];
static int lf_partlen;

static uint8_t phase_to_code(const char *p)
{
    if (!p || !*p) return 0;
    if (strcmp(p, "lift") == 0) return 1;
    if (strcmp(p, "drop") == 0) return 2;
    if (strcmp(p, "settle") == 0) return 3;
    if (strcmp(p, "wait") == 0) return 4;
    if (strcmp(p, "exposure") == 0) return 5;
    if (strcmp(p, "rest") == 0) return 6;
    if (strcmp(p, "calibrate") == 0) return 7;
    if (strcmp(p, "probe") == 0) return 8;
    if (strcmp(p, "level") == 0) return 9;
    if (strcmp(p, "start") == 0) return 10;
    if (strcmp(p, "heat") == 0) return 11;
    return 0;
}

static void set_phase(const char *p)
{
    pthread_mutex_lock(&phase_lock);
    snprintf(s_phase, sizeof s_phase, "%s", p);
    s_phase_code = s_active ? phase_to_code(p) : 0;
    pthread_mutex_unlock(&phase_lock);
}

/* ---- alerts: lines of the app log that mean a job was stopped or refused (foreign matter, resin too high / too low, probe /
 * level / calibration / homing failed, "print error code"). The dashboard shows a pop-up for every alert it has not shown yet (live.json
 * "alerts"). Only while a job session is open (s_active), so the plate move of the dashboard (sgheat.c) and the start-up are not reported.
 * One alert per kind in 15 s (the app repeats its lines). Writer thread adds, the json builder reads: al_lock. */
#define AL_N 8
static struct { unsigned n; long t; int layer; char kind[12]; char msg[96]; char raw[104]; } al_ring[AL_N];
static unsigned al_seq;
static long al_kind_t[12];
static pthread_mutex_t al_lock = PTHREAD_MUTEX_INITIALIZER;

static void alert_add(int ki, const char *kind, const char *msg, const char *raw)
{
    struct timespec rt;
    unsigned i;
    clock_gettime(CLOCK_REALTIME, &rt);
    if (ki >= 0 && ki < 12) {
        if (al_kind_t[ki] && rt.tv_sec - al_kind_t[ki] < 15)
            return;
        al_kind_t[ki] = rt.tv_sec;
    }
    pthread_mutex_lock(&al_lock);
    i = al_seq % AL_N;
    al_ring[i].n = ++al_seq;
    al_ring[i].t = (long)rt.tv_sec;
    al_ring[i].layer = s_layer;
    snprintf(al_ring[i].kind, sizeof al_ring[i].kind, "%s", kind);
    snprintf(al_ring[i].msg, sizeof al_ring[i].msg, "%s", msg);
    snprintf(al_ring[i].raw, sizeof al_ring[i].raw, "%s", raw);
    pthread_mutex_unlock(&al_lock);
}

static void alert_scan(const char *m)
{
    if (strncmp(m, "sg_trig ", 8) == 0)
        alert_add(0, "foreign", "Foreign matter detected: the force limit was exceeded while the plate moved down", m);
    else if (strstr(m, "the resin pos is abnormal high"))
        alert_add(1, "resin_high", "Too much resin: the resin level is above the maximum line", m);
    else if (strstr(m, "the resin pos is abnormal low"))
        alert_add(2, "resin_low", "Too little resin: the resin level is below the minimum line", m);
    else if (strstr(m, "probe1 failed") || strstr(m, "probe failed") || strstr(m, "probe error"))
        alert_add(3, "probe", "Resin probe failed: no resin detected, or something on the plate", m);
    else if (strstr(m, "level fail") || strstr(m, "level error"))
        alert_add(4, "level", "Auto-leveling failed", m);
    else if (strstr(m, "calibrate error"))
        alert_add(5, "calibrate", "Force sensor calibration failed", m);
    else if (strstr(m, "motor home failed") || strstr(m, "home fail"))
        alert_add(6, "home", "Homing failed: check the motor or the limit switch", m);
    else if (strstr(m, "print error code"))
        alert_add(7, "error", "The printer reports a print error", m);
}

static void log_line(char *l)
{
    char *m = strstr(l, "]:"), *b;
    uint64_t tick_ms;
    if (!m)
        return;
    *m = 0;                                       /* l = "[mod][lvl][line][tick" */
    b = strrchr(l, '[');
    if (!b)
        return;
    tick_ms = parse_u(b + 1);
    m += 2;
    if (strstr(m, "printer_main_routine enter")) {
        char flag[160];
        lg_last_layer = 0;
        lg_print_done = 0;
        lg_print_paused = 0;
        lg_print_idle = 0;
        if (s_active)
            session_end();
        snprintf(flag, sizeof flag, "%s/DISABLE", sg_csvdir);
        if (access(flag, F_OK) != 0)
            session_start(tick_ms * 1000u);
        return;
    }
    if (strstr(m, "lifting = 2"))
        lg_lift2++;
    if (strstr(m, "index 0 max stop:"))
        lg_z_top_ms = tick_ms ? tick_ms : 1;
    else if (strstr(m, "sg_calibrate done"))
        lg_cal_done_ms = tick_ms ? tick_ms : 1;
    else if (strstr(m, "sg_calibrate sg_trigered failed") || strstr(m, "sg_calibrate_err -2"))
        z_clear_deadlock(m);
    if (strstr(m, "axis 0 is idle"))
        lg_z_idle++;
    else if (strstr(m, "axis 1 is idle"))
        lg_x_idle++;
    else if (strncmp(m, "sg_trig ", 8) == 0) {     /* a REAL trip ("sg_trig 1" / "sg_trig 2"); NOT the per-check lines "foregin zero .. sg_trigered 0" */
        lg_z_trig++;
        if ((lg_z_top_ms && tick_ms >= lg_z_top_ms && tick_ms - lg_z_top_ms <= 5000) ||
            (lg_cal_done_ms && tick_ms >= lg_cal_done_ms && tick_ms - lg_cal_done_ms <= 8000))
            z_clear_deadlock(m);
    }
    if (strncmp(m, "heat_control on", 15) == 0)
        lg_heat_on = 1;
    else if (strstr(m, "heat_control off"))
        lg_heat_on = 0;
    if (strstr(m, "power_detect != last_power_detect") || strstr(m, "power_detect = "))
        sgheat_emergency_off();
    if (strstr(m, "last layer"))
        lg_last_layer = 1;
    else if (strstr(m, "print complete") || strstr(m, "rtm_machine_status_unregister"))
        lg_print_done = 1;
    else if (strstr(m, "printer start exposure")) {
        lg_last_layer = 0;
        lg_print_done = 0;
        lg_print_paused = 0;
        lg_print_idle = 0;
    }
    if (strstr(m, "curr : printer->")) {
        if (strstr(m, "printer->PAUSE"))
            lg_print_paused = 1;
        else if (strstr(m, "printer->IDLE")) {
            lg_print_idle = 1;
            lg_print_paused = 0;
        } else if (strstr(m, "printer->PRINT") || strstr(m, "printer->RUN")) {
            lg_print_paused = 0;
            lg_print_idle = 0;
        }
    } else if (strstr(m, "pause print") || strstr(m, "printer_pause")) {
        lg_print_paused = 1;
    } else if (strstr(m, "resume print") || strstr(m, "printer_resume")) {
        lg_print_paused = 0;
    }
    if (!s_active)
        return;
    alert_scan(m);
    if (strstr(m, "printer_main_routine exit") || strstr(m, "print complete")) {
        csv_row();                                /* last row, then close */
        session_end();
    } else if (strncmp(m, "layer ", 6) == 0 && m[6] >= '0' && m[6] <= '9' &&
               m[7 + strspn(m + 7, "0123456789")] == ':') {
        /* Require "layer N:" to exclude empty numbers and "layer 1st capture : 600". */
        s_layer = (int)parse_u(m + 6);
        s_layer_live = (s_layer >= 0 && s_layer <= 32767) ? (int16_t)s_layer : -1;
        set_phase("wait");                 /* user: the CSV phase after "layer N:" is the wait after the retract, shown as "wait" (was "layer") */
    } else if (strstr(m, "curr : printer->")) {
        /* the app logs its state every 10 s. After a stop / finish it can take minutes until "main_routine exit"
         * (the print report to the blocked cloud times out), so an app state of IDLE for 20 s ends the session too */
        if (strstr(m, "printer->IDLE")) {
            if (!s_idle_tick)
                s_idle_tick = tick_ms ? tick_ms : 1;
            else if (tick_ms - s_idle_tick >= 20000) {
                csv_row();
                session_end();
            }
        } else {
            s_idle_tick = 0;
            if (strstr(m, "printer->HEAT"))
                set_phase("heat");
        }
    } else if (strstr(m, "start calibrate")) {
        set_phase("calibrate");
    } else if (strstr(m, "start probe")) {
        set_phase("probe");
    } else if (strstr(m, "start heat") && (s_phase_code == 7 || s_phase_code == 8 || s_phase_code == 10)) {
        set_phase("heat");
    } else if (strstr(m, "start level")) {
        set_phase("level");
    } else if (strstr(m, "printer start exposure")) {
        set_phase("exposure");
    } else if (strstr(m, "cs1237_recoder_stop 0")) {
        set_phase("rest");                        /* end of the exposure: the wait after exposure until the lift */
    } else if (strstr(m, "lifting = 1")) {
        set_phase("lift");
    } else if (strstr(m, "lifting = 2")) {
        set_phase("drop");
    } else if (strstr(m, "lifting = 3")) {
        set_phase("settle");
    }
}

/* all complete lines of the open log file from lf_off on */
static void lf_read(void)
{
    char buf[16384];
    ssize_t n;
    long size;
    int rounds;

    size = lseek(lf_fd, 0, SEEK_END);
    if (size < lf_off) {                          /* truncated / rotated in place */
        lf_off = 0;
        lf_partlen = 0;
    }
    for (rounds = 0; rounds < 8 && lf_off < size; rounds++) {
        char *s, *e;
        if (lseek(lf_fd, lf_off, SEEK_SET) < 0)
            return;
        n = real_read(lf_fd, buf, sizeof buf - 1);
        if (n <= 0)
            return;
        lf_off += n;
        buf[n] = 0;
        for (s = buf; (e = memchr(s, '\n', (size_t)(buf + n - s))); s = e + 1) {
            *e = 0;
            if (lf_partlen) {                     /* line continued from last read */
                char line[1024];
                snprintf(line, sizeof line, "%.*s%s", lf_partlen, lf_part, s);
                lf_partlen = 0;
                log_line(line);
            } else {
                log_line(s);
            }
        }
        if (s < buf + n) {                        /* keep the unfinished line */
            int k = (int)(buf + n - s);
            if (k > (int)sizeof lf_part - lf_partlen)
                k = (int)sizeof lf_part - lf_partlen;
            memcpy(lf_part + lf_partlen, s, (size_t)k);
            lf_partlen += k;
        }
    }
}

static pthread_mutex_t lf_lock = PTHREAD_MUTEX_INITIALIZER;   /* the writer thread (every 0.5 s) and sglog_force_follow (wait test thread) both read the app log */

static void follow_log_locked(void)
{
    char target[160];
    ssize_t n;

    n = readlink(sg_logpath, target, sizeof target - 1);
    if (n > 0) {
        target[n] = 0;
    } else {
        snprintf(target, sizeof target, "%s", sg_logpath);
    }
    if (lf_fd < 0 || strcmp(target, lf_target) != 0) {
        if (lf_fd >= 0) {
            lf_read();                            /* the rest of the old file first (an end line may be in it) */
            real_close(lf_fd);
        }
        lf_fd = real_open(target, O_RDONLY | O_CLOEXEC);
        if (lf_fd < 0)
            return;
        snprintf(lf_target, sizeof lf_target, "%s", target);
        /* first file: start at its end (no old sessions); after a switch: at 0 */
        lf_off = lf_started ? 0 : lseek(lf_fd, 0, SEEK_END);
        lf_started = 1;
        lf_partlen = 0;
    }
    lf_read();
}

static void follow_log(void)
{
    pthread_mutex_lock(&lf_lock);
    follow_log_locked();
    pthread_mutex_unlock(&lf_lock);
}

/* read the app log NOW (the idle / trip counters are up to date afterwards); for threads that wait for a log line (wait test) */
static void sglog_force_follow(void)
{
    follow_log();
}

/* every 0.5 s from the writer thread */
static void sglog_tick(void)
{
    follow_log();
    csv_row();
    sgheat_tick();
    sgweb_tick();
}

/* on the intermediate 0.25 s tick (4 Hz live.json + snappy cmd response, no eMMC CSV write) */
static void sglog_fast_tick(void)
{
    follow_log();
    sgweb_fast_tick();
}

static void sglog_atfork_child(void)
{
    pthread_mutex_t fresh = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t fresh_cond = PTHREAD_COND_INITIALIZER;
    memcpy(&glock, &fresh, sizeof glock);
    memcpy(&g_sample_cond, &fresh_cond, sizeof g_sample_cond);
    g_sample_cond_mono = 0;
    g_wake_seq = 0;
    memcpy(&lf_lock, &fresh, sizeof lf_lock);
    gauge_fd = -1;
    cs1237_fd = -1;
    cs1237_reset_locked();
    glen = 0;
    s_active = s_pending = 0;
    s_phase_code = 0;
    s_layer_live = -1;
    if (csv_fd >= 0)
        real_close(csv_fd);
    csv_fd = -1;
    if (lf_fd >= 0)
        real_close(lf_fd);
    lf_fd = -1;
}

static void sglog_init(void)
{
    const char *s;
    sglog_sample_cond_init();
    if ((s = getenv("SGTAP_GAUGE")) && *s)
        snprintf(sg_gauge, sizeof sg_gauge, "%s", s);
    if ((s = getenv("SGTAP_LOG")) && *s)
        snprintf(sg_logpath, sizeof sg_logpath, "%s", s);
    if ((s = getenv("SGTAP_CSVDIR")) && *s)
        snprintf(sg_csvdir, sizeof sg_csvdir, "%s", s);
}
