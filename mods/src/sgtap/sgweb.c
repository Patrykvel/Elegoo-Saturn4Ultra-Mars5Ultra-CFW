/*
 * sgweb.c - live feed for the dashboard hosted on the printer (step 8.6), #included by
 * sgtap.c after sglog.c. Runs in the writer thread: sgweb_tick every 0.5 s.
 *
 * - <livedir>/live.json (tmpfs; written to live.tmp, then renamed): the readings of the
 *   last ~4 s with sequence numbers, print session phase/layer/CSV, the zero reference,
 *   k, auto-tare state and the result of the last command. The app's own web server
 *   (port 3030) serves it to the page, read only.
 * - Zero reference of the live grams, (raw - ref) / k: a tare (manual or auto) wins;
 *   else the calibrate mean of the current/last job; else the job's start zero.
 *   A job's calibrate mean replaces a tare made before that job started.
 * - Auto-tare: no print session for 10 s -> every 10 s zero = mean of the last 10 s, only
 *   if >= 30 readings, sd < 1 g and within 25 g of the current zero (a weight put on the
 *   plate is never tared away). Off = <csvdir>/AUTOTARE_OFF exists.
 * - Commands: files <livedir>/cmd.* (sgwebd.tcl writes a temp file and renames it), one
 *   line: "tare", "untare", "auto 0|1", "k <raw counts per gram>",
 *   "heat P TPRE H TPRINT" (sgheat.c), "wait DW WH GRAD WIN MIN DB WT" and
 *   "settings save|restore|defaults" (sgwait.c), "slowset A B C D E F" (sgtilt.c, slow layers),
 *   "uisleep IDLE PRINT" (sgsys.c, UI loop sleep ms). Tare in the wait (WT, sgwait.c): the zero moves
 *   to the settled level of each wait after retract (src "wait tare"). k goes to <csvdir>/K
 *   (read by the CSV logger at each session start) and is used live right away; both
 *   files are re-read every 10 s.
 * Env (tests): SGTAP_LIVEDIR.
 */

#define AUTO_IDLE_US  10000000u
#define AUTO_SD_G     1.0
#define AUTO_MAX_G    25.0
#define LIVE_N        80              /* retain about 2 seconds at 40 Hz, including fast UART */
#define LIVE_MIN_N    20              /* retain at least the last 20 samples in slower modes */

/* sgwait.c, #included after this file */
static void sgwait_init(void);
static void sgwait_tick(int reload);
static void sgwait_cmd(const char *c, char *res, size_t len);
static void sgwait_min2_cmd(const char *c, char *res, size_t len);
static void sgwait_early_cmd(const char *c, char *res, size_t len);
static void sgtl_cmd(const char *c, char *res, size_t len);
static void sgset_cmd(const char *c, char *res, size_t len);
static int sgwait_json(char *buf, size_t len);
static int sgwait_take_tare(double *raw, int *layer);
static int sgwait_wt(void);
static double sgwait_last_squish_g(void);
static int sgwait_wh_get(void);
/* sgtilt.c, #included after sgwait.c */
static void sgtilt_init(void);
static void sgtilt_tick(int reload);
static int cfg_safe_now(void);                 /* sgtilt.c: idle, or wait-after-retract with no active release watch */
static int cfg_safe_nowait(void);              /* sgtilt.c: idle, or printing outside wait-after-retract */
static int sgtilt_json(char *buf, size_t len);
static int sgexpo_json(char *buf, size_t len);
static int sgzl_json(char *buf, size_t len);
static void sgzl_cmd(const char *c, char *res, size_t len);
static int sgzmon_json(char *buf, size_t len);
static int sgvat_json(char *buf, size_t len);
static void sgvat_cmd(const char *c, char *res, size_t len);
static void sgvat_guard_cmd(const char *c, char *res, size_t len);
static int sglevel_json(char *buf, size_t len);
static void sglevel_cmd(const char *c, char *res, size_t len);
static void sglevel_blink_cmd(const char *c, char *res, size_t len);
static void sglevel_blink_stop(void);
static void sgzchk_tick(void);
static void sgzchk_cmd(char *res, size_t len);
static int sgzchk_json(char *buf, size_t len);
static void sgexpo_cmd(const char *c, char *res, size_t len);
static void sgexpo_resin_cmd(const char *c, char *res, size_t len);
static void sgtilt_cmd(const char *c, char *res, size_t len);
static int sgtilt_queue(const double v[13], char *res, size_t len);
static int sgtilt_read(double v[13]);
static int tp_valid(const double v[13]);
static void sgtilt_stock(double v[13]);
static int tp_ok;
static void sgtilt_slow_wait(int layer0);
static void sgtilt_slow_cmd(const char *c, char *res, size_t len);
static void sgtilt_beep_cmd(const char *c, char *res, size_t len);
static void sgtilt_slowen_cmd(const char *c, char *res, size_t len);
static void sgtilt_dump_cmd(char *res, size_t len);
static void sgtilt_reg_cmd(const char *c, char *res, size_t len);
static void sgtilt_fix_cmd(const char *c, char *res, size_t len);
static void sgwait_ov_cmd(const char *c, char *res, size_t len);
static void sgtilt_gsync_cmd(const char *c, char *res, size_t len);
static void sgtilt_gsync_get(int *on, int *au, int *off);
static void sgtilt_dl_cmd(const char *c, char *res, size_t len);
static void sgtilt_mode_cmd(const char *c, char *res, size_t len);
static void sgtilt_xmove_cmd(const char *c, char *res, size_t len);
static void sgtilt_quiet_cmd(const char *c, char *res, size_t len);
static void sgtilt_peel_cmd(const char *c, char *res, size_t len);
static void sgtilt_peel_get(double v[9]);
static int sgtilt_stress_valid(double v);
static void sgtilt_auto_cmd(const char *c, char *res, size_t len);
static void sgtilt_auto_get(int v[3]);
static void sgtilt_man_cmd(const char *c, char *res, size_t len);
static void sgtilt_man_get(int v[12]);
static int sgtilt_man_wait(int layer0, int *in_raft, int *dw_rate, int *dw_win_auto, int *dw_area);
static int sgtilt_man_json(char *buf, size_t len);
static void sgtilt_visc_info(double *idx, int *n, int *cls, int *thick_run);
static int sgtilt_auto_wait(int layer0, double *grad, double *win, double *min_s, double *max_s, int *in_raft);
static void sgtilt_det_ignore(void);
static void sgwtest_cmd(const char *c, char *res, size_t len);
static int sgwtest_json(char *buf, size_t len);
/* sgfan.c */
static void sgfan_init(void);
static void sgfan_tick(void);
static void sgfan_cmd(const char *arg, char *res, size_t rlen);
static void sgfan_get(int v[7]);
static int sgfan_json(char *buf, size_t len);
static int sgtilt_tc_get(double v[13], int *on);
static void sgtilt_tc_set(const double v[13], int on);
static void sgtilt_dl_get(int v[7]);
static double sgtilt_peel_speed_ds(void);
static int sgtilt_suction_protect_active(void);
static int dl_valid(const double v[5]);
static int sgtilt_fix_get(void);
static int sl_enabled(void);
static int sgtilt_beep_get(void);
static void sgtilt_slow_get(double v[6]);
static int sl_valid(const double v[6]);
static int sl_apply_set(const double v[6], char *res, size_t len);
static const double sl_def[6];
/* sgsys.c */
static void sgsys_tick(void);
static int sgsys_json(char *buf, size_t len);
static void sgsys_ui_cmd(const char *c, char *res, size_t len);
static int u_valid(double i, double p);
static int u_apply(int i, int p, char *res, size_t len);
/* sgmach.c */
static void sgmach_cmd(const char *c, char *res, size_t len);
static void sgzmotion_cmd(const char *c, char *res, size_t len);
static int sgmach_json(char *buf, size_t len);
static void sgflex_cmd(const char *c, char *res, size_t len);
static int sgflex_json(char *buf, size_t len);
/* sgspi.c */
static void sgspi_tick(void);
static int sgspi_json(char *buf, size_t len);
/* sgdisp.c */
static void sgdisp_cmd(const char *c, char *res, size_t len);
static void sgdisp_swap(const char *c, char *res, size_t len);
static void sgdisp_seq(const char *c, char *res, size_t len);
static void sgdisp_test6(const char *c, char *res, size_t len);
static void sgdisp_clean(const char *c, char *res, size_t len);
static void sgdisp_tick(void);
static void sgmx_cmd(const char *c, char *res, size_t len);
static void sgmx_dry_cmd(const char *c, char *res, size_t len);
static void sgmx_tick(void);
static int sgmx_json(char *buf, size_t len);
static void sgefc_cmd(const char *c, char *res, size_t len);
static void sgaw_cmd(const char *c, char *res, size_t len);
static void sgefc_tick(void);
static int sgefc_json(char *buf, size_t len);
static void sglumen_tick(void);
static int sglumen_json(char *buf, size_t len);
struct lp_geom {
    unsigned seq;
    double cm2, ymin, ymax, chord_mm, mono;
    int zones;
    double max_isl_cm2, max_isl_ymin, max_isl_ymax;
    int isl_cnt;
    double max_cav_cm2, tot_cav_cm2, max_cav_ymin, max_cav_ymax;
    int cav_cnt;
    double peak_band_cm2, new_area_cm2;
};
static void sglayer_tick(void);
static void sgla_tick(void);
static int sgla_geom_for_layer(int layer0, struct lp_geom *out);
static int sgla_window_for_layer(int layer0, unsigned *flags_out, int *raft_exit_out);
static int sgla_json(char *buf, size_t len);
static void sgcpl_tick(void);
static int sgcpl_is_active(void);
static int sgcpl_z_motion_active(void);
static void sgcpl_last_s1_stats(uint32_t *s1_ms, double *s1_pk_g, uint32_t *w_ms);
static void sgcpl_cmd(const char *c, char *res, size_t len);
static void sgzctrl_cmd(const char *c, char *res, size_t len);
static int sgcpl_json(char *buf, size_t len);
static int sglayer_geom_ex(struct lp_geom *out, int use_envelope);
static int sglayer_geom(struct lp_geom *out);
static unsigned sglayer_seq(void);
static int sglayer_json(char *buf, size_t len);
static int sgdisp_json(char *buf, size_t len);
static int u_idle, u_print;
static volatile int u_ok;

static double sp_peakmin_from_plate(double plate_g);
static char sg_livedir[128] = "/tmp/sgweb";
static int w_init, w_auto = 1, w_cal_ready, w_cal_done, w_cal_skip;
static double w_k = SG_GAUGE_K_DEFAULT, w_plate_g;
static volatile int w_peakmin_dg;     /* calibrated peel floor in 0.1 g (0 = SG_PEEL_PEAKMIN) */
static struct { int have, is_auto, layer; double raw; time_t t; } tare;  /* is_auto: 0 manual,
                                                                          1 idle, 2 in the wait */
static struct { int have; double raw; } jref;   /* calibrate mean of the last job */
static uint64_t idle_since, auto_last;
static time_t s_start_wall;
static char auto_note[96] = "", cmd_id[48] = "", cmd_res[96] = "", w_boot[16] = "";

static double wall_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static double sq_root(double x)      /* no libm in the link */
{
    double r = x > 1 ? x : 1;
    if (x <= 0)
        return 0;
    for (int i = 0; i < 40; i++)
        r = (r + x / r) / 2;
    return r;
}

static int read_small(const char *path, char *buf, int len)
{
    int fd = real_open(path, O_RDONLY | O_CLOEXEC);
    ssize_t r;
    if (fd < 0)
        return -1;
    r = real_read(fd, buf, (size_t)len - 1);
    real_close(fd);
    buf[r > 0 ? r : 0] = 0;
    return r > 0 ? (int)r : 0;
}

/* "-100.33" -> -100.33 (parse_k with a sign) */
static double parse_sk(const char *p)
{
    while (*p == ' ')
        p++;
    return *p == '-' ? -parse_k(p + 1) : parse_k(p);
}

static int k_ok(double k)
{
    return (k >= 1 && k <= 100000) || (k <= -1 && k >= -100000);
}

static int plate_ok(double p)
{
    return p >= 50.0 && p <= 5000.0;
}

static double sg_peel_peakmin(void)
{
    int dg = w_peakmin_dg;
    return dg > 0 ? (double)dg / 10.0 : SG_PEEL_PEAKMIN;
}

static void set_plate_g(double p)
{
    if (plate_ok(p)) {
        w_plate_g = p;
        w_peakmin_dg = (int)(sp_peakmin_from_plate(p) * 10.0 + 0.5);
    } else {
        w_plate_g = 0.0;
        w_peakmin_dg = 0;
    }
}

static int csvdir_ready(void)
{
    char buf[2048];
    if (strncmp(sg_csvdir, "/media/mmcblk0p2", 16) != 0)
        return 1;
    return read_small("/proc/mounts", buf, sizeof buf) > 0 &&
           strstr(buf, " /media/mmcblk0p2 ") != NULL;
}

/* k, build-plate weight, first-run skip flag, and auto-tare switch from their files.
 * Re-read every 10 s (and every tick until mmcblk0p2 is mounted). */
static void load_settings(void)
{
    char path[160], buf[32];
    double p;
    if (!csvdir_ready())
        return;
    snprintf(path, sizeof path, "%s/K", sg_csvdir);
    if (read_small(path, buf, sizeof buf) > 0 && k_ok(parse_sk(buf))) {
        w_k = parse_sk(buf);
        if (!s_active)
            s_k = w_k;
        w_cal_done = 1;
    } else {
        w_cal_done = 0;
    }
    snprintf(path, sizeof path, "%s/PLATE", sg_csvdir);
    if (read_small(path, buf, sizeof buf) > 0 && plate_ok(p = parse_k(buf)))
        set_plate_g(p);
    else
        set_plate_g(0.0);
    snprintf(path, sizeof path, "%s/CAL_SKIP", sg_csvdir);
    w_cal_skip = access(path, F_OK) == 0;
    snprintf(path, sizeof path, "%s/AUTOTARE_OFF", sg_csvdir);
    w_auto = access(path, F_OK) != 0;
    w_cal_ready = 1;
}

static void sgweb_init(void)
{
    const char *s;
    if ((s = getenv("SGTAP_LIVEDIR")) && *s)
        snprintf(sg_livedir, sizeof sg_livedir, "%s", s);
    mkdir(sg_livedir, 0755);
    {
        char bid[40];
        if (read_small("/proc/sys/kernel/random/boot_id", bid, sizeof bid) >= 8) {
            int ok = 1;
            for (int i = 0; i < 8; i++) {
                char c = bid[i];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                    ok = 0;
                    break;
                }
            }
            if (ok) {
                memcpy(w_boot, bid, 8);
                w_boot[8] = 0;
            }
        }
    }
    sgheat_init();
    sgwait_init();
    sgtilt_init();
    sgfan_init();
    w_init = 1;
}

/* sglog.c: a session started / its calibrate phase is over */
static void sgweb_session_start(void)
{
    s_start_wall = time(NULL);
}

static void sgweb_calib(double ref)
{
    jref.have = 1;
    jref.raw = ref;
    if (tare.have && tare.t < s_start_wall)
        tare.have = 0;
}

/* mean (and sd) of the readings newer than now - span_us; returns the count */
static int recent(uint64_t span_us, double *mean, double *sd)
{
    uint64_t now = now_us();
    double sum = 0, sum2 = 0;
    int n = 0;
    pthread_mutex_lock(&glock);
    for (unsigned i = 0; i < HIST && i < hpos; i++) {
        unsigned k = (hpos - 1 - i) % HIST;
        if (hist[k].ts + span_us < now)
            break;
        sum += hist[k].raw;
        sum2 += (double)hist[k].raw * hist[k].raw;
        n++;
    }
    pthread_mutex_unlock(&glock);
    if (n) {
        *mean = sum / n;
        *sd = sq_root(sum2 / n - *mean * *mean);
    }
    return n;
}

static int sg_mix_force(double *g_out, int *valid)
{
    double mean, sd;
    double k_abs = w_k < 0.0 ? -w_k : w_k;
    if (!recent(400000, &mean, &sd) || k_abs < 0.1) {
        *valid = 0;
        return 0;
    }
    *g_out = mean / w_k;
    *valid = 1;
    return 1;
}

/* Request sgwebd.tcl local SDCP action ("pause" -> Cmd 129, "stop" -> Cmd 130) via atomic req file */
static void sg_sdcp_action(const char *action, int layer1, const char *reason)
{
    char path[168], tmp[176], line[64];
    int fd, n;
    if (SG_READONLY || !action || !*action)
        return;
    mkdir(sg_livedir, 0755);
    snprintf(path, sizeof path, "%s/sdcp_action.req", sg_livedir);
    snprintf(tmp, sizeof tmp, "%s/.sdcp_action.tmp", sg_livedir);
    n = snprintf(line, sizeof line, "%s %d %s %ld\n", action, layer1 < 0 ? 0 : layer1,
                 (reason && *reason) ? reason : "guard", (long)time(NULL));
    if (n <= 0 || n >= (int)sizeof line)
        return;
    fd = real_open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    if (real_write(fd, line, (size_t)n) == n) {
        real_close(fd);
        rename(tmp, path);
    } else {
        real_close(fd);
        unlink(tmp);
    }
}

/* the reference the live grams use: 1 = have one */
static int cur_ref(double *raw, const char **src)
{
    if (tare.have) {
        *raw = tare.raw;
        *src = tare.is_auto == 2 ? "wait tare" : tare.is_auto ? "auto-tare" : "tare";
    } else if (s_active && !cal_done) {
        *raw = s_ref;                             /* start zero until calibrate is over */
        *src = "job start";
    } else if (jref.have) {
        *raw = jref.raw;
        *src = "calibrate";
    } else {
        return 0;
    }
    return 1;
}

/* Air / idle reference for submerged buoyancy compensation (never uses submerged wait-tare) */
static int cur_air_ref(double *raw)
{
    if (jref.have) {
        *raw = jref.raw;
        return 1;
    }
    if (s_active && !cal_done) {
        *raw = s_ref;
        return 1;
    }
    if (tare.have && tare.is_auto != 2) {
        *raw = tare.raw;
        return 1;
    }
    return 0;
}

static void auto_tare(void)
{
    uint64_t now = now_us();
    double m, sd, ref;
    const char *src;
    int n;
    if (s_active) {
        idle_since = 0;
        snprintf(auto_note, sizeof auto_note, "paused: printing");
        return;
    }
    if (!idle_since)
        idle_since = now;
    if (!w_auto) {
        snprintf(auto_note, sizeof auto_note, "off");
        return;
    }
    if (now - idle_since < AUTO_IDLE_US) {
        snprintf(auto_note, sizeof auto_note, "waiting for 10 s idle");
        return;
    }
    if (auto_last && now - auto_last < AUTO_IDLE_US)
        return;
    auto_last = now;
    n = recent(AUTO_IDLE_US, &m, &sd);
    if (n < 30) {
        snprintf(auto_note, sizeof auto_note, n ? "not enough readings" : "no live readings");
        return;
    }
    sd /= w_k < 0 ? -w_k : w_k;
    if (sd > AUTO_SD_G) {
        snprintf(auto_note, sizeof auto_note, "skipped: readings not steady (%.1f g)", sd);
        return;
    }
    if (cur_ref(&ref, &src) && ((m - ref) / w_k > AUTO_MAX_G || (m - ref) / w_k < -AUTO_MAX_G)) {
        snprintf(auto_note, sizeof auto_note, "skipped: %.0f g from zero (load on the plate?)",
                 (m - ref) / w_k);
        return;
    }
    snprintf(auto_note, sizeof auto_note, "corrected %+.1f g",
             cur_ref(&ref, &src) ? (m - ref) / w_k : 0.0);
    tare.have = 1;
    tare.is_auto = 1;
    tare.layer = -1;
    tare.raw = m;
    tare.t = time(NULL);
}

static void write_k(double k)
{
    char path[160], tmp[168], line[32];
    int fd, n = snprintf(line, sizeof line, "%.3f\n", k);
    snprintf(path, sizeof path, "%s/K", sg_csvdir);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    mkdir(sg_csvdir, 0755);
    fd = real_open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    if (real_write(fd, line, (size_t)n) != n)
        n = -1;
    fsync(fd);
    real_close(fd);
    if (n > 0)
        rename(tmp, path);
}

static void write_plate(double p)
{
    char path[160], tmp[168], line[32];
    int fd, n = snprintf(line, sizeof line, "%.1f\n", p);
    snprintf(path, sizeof path, "%s/PLATE", sg_csvdir);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    mkdir(sg_csvdir, 0755);
    fd = real_open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    if (real_write(fd, line, (size_t)n) != n)
        n = -1;
    fsync(fd);
    real_close(fd);
    if (n > 0)
        rename(tmp, path);
}

static void set_calskip(int on)
{
    char path[160];
    int fd;
    w_cal_skip = on ? 1 : 0;
    if (!csvdir_ready())
        return;
    mkdir(sg_csvdir, 0755);
    snprintf(path, sizeof path, "%s/CAL_SKIP", sg_csvdir);
    if (!w_cal_skip) {
        unlink(path);
    } else if ((fd = real_open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0) {
        real_close(fd);
    }
}

static void set_auto(int on)
{
    char path[160];
    int fd;
    w_auto = on;
    auto_last = 0;
    snprintf(path, sizeof path, "%s/AUTOTARE_OFF", sg_csvdir);
    if (w_auto) {
        unlink(path);
    } else if ((fd = real_open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0) {
        real_close(fd);
    }
}

static void joblog_set(int on)         /* "joblog 0|1" and the settings snapshot */
{
    char fl[160];
    int fd;
    snprintf(fl, sizeof fl, "%s/DISABLE", sg_csvdir);
    if (on)
        unlink(fl);
    else if ((fd = real_open(fl, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0)
        real_close(fd);
}

static int joblog_on(void)             /* <csvdir>/DISABLE absent = job logging on */
{
    char fl[160];
    snprintf(fl, sizeof fl, "%s/DISABLE", sg_csvdir);
    return access(fl, F_OK) != 0;
}

/* ---- change queue: avoid mutating live print settings while a print thread may be reading them.
 * Class 1 (tilt/peel/exposure/sync: read at release or exposure start) runs in wait-after-retract;
 * Class 2 (Dynamic Wait settings: read throughout wait-after-retract) runs outside wait;
 * both run immediately when idle. Writer thread only (run_cmd and cq_flush both run there). */
#define CQ_N 16
static struct { char id[48], c[128]; int cls; } cq[CQ_N];
static int cq_n, cq_flushing;

static int cmd_class(const char *c)
{
    static const char *const c1[] = {"gsync ", "mx ", "aw ", "slowset ", "slowlayers ", "dynlift ", "peel ", "tiltauto "};
    static const char *const c2[] = {"wait ", "waitmin2 ", "waitearly ", "waitov "};
    for (unsigned i = 0; i < sizeof c1 / sizeof c1[0]; i++)
        if (strncmp(c, c1[i], strlen(c1[i])) == 0)
            return 1;
    for (unsigned i = 0; i < sizeof c2 / sizeof c2[0]; i++)
        if (strncmp(c, c2[i], strlen(c2[i])) == 0)
            return 2;
    return 0;
}

static void run_cmd(const char *id, char *c);

static void cq_flush(void)
{
    int s1, s2, i = 0;
    if (!cq_n)
        return;
    s1 = cfg_safe_now();
    s2 = cfg_safe_nowait();
    while (i < cq_n) {
        if (cq[i].cls == 1 ? s1 : s2) {
            char id[48], c[128], sid[48], sres[96];
            snprintf(id, sizeof id, "%s", cq[i].id);
            snprintf(c, sizeof c, "%s", cq[i].c);
            for (int k = i; k + 1 < cq_n; k++)
                cq[k] = cq[k + 1];
            cq_n--;
            snprintf(sid, sizeof sid, "%s", cmd_id);
            snprintf(sres, sizeof sres, "%s", cmd_res);
            cq_flushing = 1;
            run_cmd(id, c);
            cq_flushing = 0;
            snprintf(cmd_id, sizeof cmd_id, "%s", sid);
            snprintf(cmd_res, sizeof cmd_res, "%s", sres);
        } else {
            i++;
        }
    }
}

static void run_cmd(const char *id, char *c)
{
    double m, sd;
    snprintf(cmd_id, sizeof cmd_id, "%s", id);
    snprintf(cmd_res, sizeof cmd_res, "ok");
    if (!cq_flushing) {
        int cls = cmd_class(c), later = 0;
        if (cls) {
            for (int i = 0; i < cq_n; i++)
                if (cq[i].cls == cls)
                    later = 1;
            if (later || !(cls == 1 ? cfg_safe_now() : cfg_safe_nowait())) {
                if (cq_n < CQ_N) {
                    snprintf(cq[cq_n].id, sizeof cq[cq_n].id, "%s", id);
                    snprintf(cq[cq_n].c, sizeof cq[cq_n].c, "%s", c);
                    cq[cq_n].cls = cls;
                    cq_n++;
                } else {
                    snprintf(cmd_res, sizeof cmd_res, "error: too many changes are waiting for the next layer wait");
                }
                return;
            }
        }
    }
    if (strncmp(c, "tare", 4) == 0) {
        if (recent(2000000u, &m, &sd)) {
            tare.have = 1;
            tare.is_auto = 0;
            tare.layer = -1;
            tare.raw = m;
            tare.t = time(NULL);
        } else {
            snprintf(cmd_res, sizeof cmd_res, "error: no live readings");
        }
    } else if (strncmp(c, "untare", 6) == 0) {
        tare.have = 0;
    } else if (strncmp(c, "auto ", 5) == 0) {
        set_auto(c[5] == '1');
    } else if (strncmp(c, "k ", 2) == 0) {
        const char *p = c + 2;
        double k, pl = 0.0;
        int have_pl = 0;
        while (*p == ' ')
            p++;
        k = parse_sk(p);
        if (*p == '-')
            p++;
        while ((*p >= '0' && *p <= '9') || *p == '.')
            p++;
        while (*p == ' ')
            p++;
        if (*p >= '0' && *p <= '9') {
            have_pl = 1;
            pl = parse_k(p);
        }
        if (s_active) {
            snprintf(cmd_res, sizeof cmd_res, "error: cannot change k while printing");
        } else if (!k_ok(k)) {
            snprintf(cmd_res, sizeof cmd_res, "error: k out of range");
        } else if (have_pl && !plate_ok(pl)) {
            snprintf(cmd_res, sizeof cmd_res, "error: plate weight out of range");
        } else {
            w_k = k;
            s_k = k;
            write_k(k);
            w_cal_done = 1;
            set_calskip(0);
            if (have_pl) {
                set_plate_g(pl);
                write_plate(pl);
            }
        }
    } else if (strncmp(c, "calskip ", 8) == 0) {
        if (c[8] == '0' || c[8] == '1')
            set_calskip(c[8] == '1');
    } else if (strncmp(c, "heat ", 5) == 0) {
        sgheat_cmd(c + 5, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "heatboost ", 10) == 0) {
        sgheat_vboost_cmd(c + 10, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "tl ", 3) == 0) {
        sgtl_cmd(c + 3, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "mix ", 4) == 0) {
        sgheat_mix_cmd(c + 4, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "waitmin2 ", 9) == 0) {
        sgwait_min2_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "waitearly ", 10) == 0) {
        sgwait_early_cmd(c + 10, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "waitov ", 7) == 0) {
        sgwait_ov_cmd(c + 7, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "resin ", 6) == 0) {
        sgexpo_resin_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "zlift ", 6) == 0) {
        sgzl_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "cpl ", 4) == 0) {
        sgcpl_cmd(c + 4, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "zctrl ", 6) == 0) {
        sgzctrl_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "expo ", 5) == 0) {
        sgexpo_cmd(c + 5, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "wait ", 5) == 0) {
        sgwait_cmd(c + 5, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "tilt ", 5) == 0) {
        sgtilt_cmd(c + 5, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "settings ", 9) == 0) {
        sgset_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "slowset ", 8) == 0) {
        sgtilt_slow_cmd(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "gsync ", 6) == 0) {
        sgtilt_gsync_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "slowlayers ", 11) == 0) {
        sgtilt_slowen_cmd(c + 11, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "tilt2 ", 6) == 0) {
        sgtilt_fix_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "joblog ", 7) == 0) {
        if (c[7] == '0' || c[7] == '1')
            joblog_set(c[7] == '1');
    } else if (strncmp(c, "wtest ", 6) == 0) {
        sgwtest_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "xmove ", 6) == 0) {
        sgtilt_xmove_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "zmove ", 6) == 0) {
        sgheat_zmove_cmd(c + 6, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "zstop", 5) == 0) {
        sgheat_zstop_cmd(cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "zhome", 5) == 0) {
        sgheat_zhome_cmd(cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "vatcheck ", 9) == 0) {
        sgvat_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "vatguard ", 9) == 0) {
        sgvat_guard_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lvlprobe ", 9) == 0) {
        sglevel_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lvlblink ", 9) == 0) {
        sglevel_blink_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "sgzero", 6) == 0) {
        sgzchk_cmd(cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "quiettilt ", 10) == 0) {
        sgtilt_quiet_cmd(c + 10, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "tiltmode ", 9) == 0) {
        sgtilt_mode_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "dynlift ", 8) == 0) {
        sgtilt_dl_cmd(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "tiltreg ", 8) == 0) {
        sgtilt_reg_cmd(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "tiltdump", 8) == 0) {
        sgtilt_dump_cmd(cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "slowbeep ", 9) == 0) {
        sgtilt_beep_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "uisleep ", 8) == 0) {
        sgsys_ui_cmd(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "flex ", 5) == 0) {
        sgflex_cmd(c + 5, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "zmotion ", 8) == 0) {
        sgzmotion_cmd(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "mset ", 5) == 0) {
        sgmach_cmd(c + 5, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "fan ", 4) == 0) {
        sgfan_cmd(c + 4, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "peel ", 5) == 0) {
        sgtilt_peel_cmd(c + 5, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "tiltauto ", 9) == 0) {
        sgtilt_auto_cmd(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "manadv ", 7) == 0) {
        sgtilt_man_cmd(c + 7, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lcdshow ", 8) == 0) {
        sgdisp_cmd(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lcdswap ", 8) == 0) {
        sgdisp_swap(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lcdseq ", 7) == 0) {
        sgdisp_seq(c + 7, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lcdtest6", 8) == 0 && (c[8] == 0 || c[8] == ' ')) {
        sgdisp_test6(c + 8, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lcdclean ", 9) == 0) {
        sgdisp_clean(c + 9, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "mx ", 3) == 0) {
        sgmx_cmd(c + 3, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "dryrun ", 7) == 0) {
        sgmx_dry_cmd(c + 7, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "efc ", 4) == 0) {
        sgefc_cmd(c + 4, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "aw ", 3) == 0) {
        sgaw_cmd(c + 3, cmd_res, sizeof cmd_res);
    } else if (strncmp(c, "lcdoff", 6) == 0) {
        sglevel_blink_stop();
        sgdisp_cmd("off", cmd_res, sizeof cmd_res);
    } else if (strcmp(c, "bldump") == 0) {
        if (s_active)
            snprintf(cmd_res, sizeof cmd_res, "error: printer is printing");
        else
            bl_dump_start(cmd_res, sizeof cmd_res);
    } else {
        snprintf(cmd_res, sizeof cmd_res, "error: unknown command");
    }
}

/* commands in the order sgwebd wrote them (ids sort by time) */
static void poll_cmds(void)
{
    static char names[8][64];
    static char *ptr[8];
    DIR *d = opendir(sg_livedir);
    struct dirent *e;
    char path[256], buf[64];
    int n = 0;
    if (!d) {
        mkdir(sg_livedir, 0755);
        return;
    }
    while ((e = readdir(d)) && n < 8)
        if (strncmp(e->d_name, "cmd.", 4) == 0 && strlen(e->d_name) < sizeof names[0]) {
            snprintf(names[n], sizeof names[n], "%s", e->d_name);
            ptr[n] = names[n];
            n++;
        }
    closedir(d);
    qsort(ptr, (size_t)n, sizeof ptr[0], cmp_str);
    for (int i = 0; i < n; i++) {
        snprintf(path, sizeof path, "%s/%s", sg_livedir, ptr[i]);
        if (read_small(path, buf, sizeof buf) >= 0)
            run_cmd(ptr[i] + 4, buf);
        unlink(path);
    }
}

/* JSON string body: drop quotes, backslashes and control characters */
static void js(char *out, size_t len, const char *s)
{
    size_t i = 0;
    for (; *s && i + 1 < len; s++)
        if ((unsigned char)*s >= 0x20 && *s != '"' && *s != '\\')
            out[i++] = *s;
    out[i] = 0;
}

/* "alerts":[...] oldest first (see alert_add in sglog.c): n = running number of this boot, t = unix time, k = kind, m = text, d = the app's log line */
static int sgalerts_json(char *buf, size_t len)
{
    int n = snprintf(buf, len, ",\"alerts\":[");
    unsigned first = al_seq > AL_N ? al_seq - AL_N : 0, i;
    pthread_mutex_lock(&al_lock);
    for (i = first; i < al_seq && n < (int)len - 400; i++) {
        char k[24], m[200], d[220];
        unsigned x = i % AL_N;
        js(k, sizeof k, al_ring[x].kind);
        js(m, sizeof m, al_ring[x].msg);
        js(d, sizeof d, al_ring[x].raw);
        n += snprintf(buf + n, len - (size_t)n, "%s{\"n\":%u,\"t\":%ld,\"layer\":%d,\"k\":\"%s\",\"m\":\"%s\",\"d\":\"%s\"}",
                      i > first ? "," : "", al_ring[x].n, al_ring[x].t, al_ring[x].layer, k, m, d);
    }
    pthread_mutex_unlock(&al_lock);
    n += snprintf(buf + n, len - (size_t)n, "]");
    return n;
}

static void write_live(void)
{
    static char buf[24 * 1024];
    char path[160], tmp[168], csv[128], file[160];
    struct { unsigned seq; uint64_t ts; int32_t raw; uint8_t phase; int16_t layer; } r[LIVE_N];
    unsigned seq, frames, bad;
    int n = 0, len, have, fd;
    uint64_t now;
    double wall, ref = 0;
    const char *src = NULL;

    pthread_mutex_lock(&glock);
    seq = hpos;
    frames = g_frames;
    bad = g_crc_bad;
    have = g_have;
    for (unsigned i = 0; i < LIVE_N && i < hpos && i < HIST; i++) {
        unsigned k = hpos - 1 - i;
        if (i >= LIVE_MIN_N && r[0].ts - hist[k % HIST].ts >= 2000000u)
            break;
        r[n].seq = k + 1;
        r[n].ts = hist[k % HIST].ts;
        r[n].raw = hist[k % HIST].raw;
        r[n].phase = hist[k % HIST].phase;
        r[n].layer = hist[k % HIST].layer;
        n++;
    }
    now = now_us();
    wall = wall_now();
    snprintf(file, sizeof file, "%s", print_file);
    pthread_mutex_unlock(&glock);

    csv[0] = 0;
    if (txt_name[0]) {                            /* current / last CSV of this boot */
        const char *b = strrchr(txt_name, '/');
        js(csv, sizeof csv, b ? b + 1 : txt_name);
        if (has_suffix(csv, ".txt"))
            memcpy(csv + strlen(csv) - 4, ".csv", 4);
    }
    len = snprintf(buf, sizeof buf, "{\"v\":1,\"now\":%.3f,\"seq\":%u,\"boot\":\"%s\",\"have\":%d,\"frames\":%u,"
                   "\"crc_bad\":%u,\"k\":%.3f,\"k_def\":%.2f,\"cal\":{\"ready\":%d,\"done\":%d,\"skip\":%d,\"plate\":%.1f,\"pmin\":%.1f},\"r\":[",
                   wall, seq, w_boot, have, frames, bad, w_k, (double)SG_GAUGE_K_DEFAULT, w_cal_ready, w_cal_done, w_cal_skip, w_plate_g, sg_peel_peakmin());
    for (int i = n - 1; i >= 0; i--) {            /* oldest first: [seq, wall_s, raw, phase_code, layer] */
        double dt = now >= r[i].ts ? (double)(now - r[i].ts) / 1e6 : 0.0;
        len += snprintf(buf + len, sizeof buf - (size_t)len, "[%u,%.3f,%d,%u,%d]%s", r[i].seq,
                        wall - dt, (int)r[i].raw, (unsigned)r[i].phase,
                        (int)r[i].layer, i ? "," : "");
    }
    len += snprintf(buf + len, sizeof buf - (size_t)len, "],\"ref\":");
    if (cur_ref(&ref, &src))
        len += snprintf(buf + len, sizeof buf - (size_t)len,
                        "{\"raw\":%.1f,\"src\":\"%s\",\"t\":%ld,\"layer\":%d}", ref, src,
                        tare.have ? (long)tare.t : 0L, tare.have ? tare.layer : -1);
    else
        len += snprintf(buf + len, sizeof buf - (size_t)len, "null");
    js(file, sizeof file, file);
    {
        char ph_cur[16] = "";
        if (s_active)
            get_phase_copy(ph_cur, sizeof ph_cur);
        len += snprintf(buf + len, sizeof buf - (size_t)len,
                        ",\"auto\":{\"on\":%d,\"note\":\"%s\"},\"job\":{\"active\":%d,\"phase\":\"%s\","
                        "\"layer\":%d,\"csv\":\"%s\",\"file\":\"%s\",\"start\":%ld,\"log\":%d},"
                        "\"cmd\":{\"id\":\"%s\",\"res\":\"%s\"},\"cq\":%d",
                        w_auto, auto_note, s_active, ph_cur, s_active ? s_layer : -1,
                        csv, file, (long)s_start_wall, joblog_on(), cmd_id, cmd_res, cq_n);
    }
    {
        double ghz = 0.0, guhz = 0.0, gdt = 0.0, gsd = 0.0;
        double k_abs = w_k < 0.0 ? -w_k : w_k;
        sg_gauge_stats(&ghz, &guhz, &gdt, &gsd);
        if (k_abs >= 0.1)
            gsd /= k_abs;
        else
            gsd = 0.0;
        if (len < (int)sizeof buf)
            len += snprintf(buf + len, sizeof buf - (size_t)len,
                            ",\"gauge\":{\"hz\":%.1f,\"uhz\":%.1f,\"dt\":%.1f,\"sd\":%.2f,\"fix\":%d}",
                            ghz, guhz, gdt, gsd, cs1237_raw_mode);
    }
    if (len < (int)sizeof buf)
        len += bl_dump_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgalerts_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgheat_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgwait_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgtilt_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgexpo_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgzl_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgzmon_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgvat_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sglevel_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgzchk_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgwtest_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgsys_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgmach_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgfan_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgflex_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgspi_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgmx_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgefc_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sglumen_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sglayer_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgla_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgcpl_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += sgdisp_json(buf + len, sizeof buf - (size_t)len);
    if (len < (int)sizeof buf)
        len += snprintf(buf + len, sizeof buf - (size_t)len, "}\n");
    if (len >= (int)sizeof buf)
        return;
    snprintf(path, sizeof path, "%s/live.json", sg_livedir);
    snprintf(tmp, sizeof tmp, "%s/live.tmp", sg_livedir);
    fd = real_open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    if (real_write(fd, buf, (size_t)len) == len) {
        real_close(fd);
        rename(tmp, path);
    } else {
        real_close(fd);
    }
}

/* every 0.5 s from the writer thread, after the CSV row */
static void sgweb_tick(void)
{
    static unsigned ticks;
    if (!w_init)
        sgweb_init();
    if (!w_cal_ready || ticks % 20 == 0)
        load_settings();
    sgwait_tick(ticks % 20 == 0);
    sgtilt_tick(ticks++ % 20 == 0);
    sgsys_tick();
    sgfan_tick();
    bl_dump_tick();
    {
        double raw;
        int layer;
        if (sgwait_take_tare(&raw, &layer)) {   /* settled in the wait: new zero */
            tare.have = 1;
            tare.is_auto = 2;
            tare.layer = layer;
            tare.raw = raw;
            tare.t = time(NULL);
        }
        if (tare.have && tare.is_auto == 2 && !sgwait_wt())
            tare.have = 0;                        /* switched off: back to the job's zero */
    }
    poll_cmds();
    auto_tare();
    sgzchk_tick();
    write_live();
}

/* intermediate 0.25 s tick (4 Hz live.json + command poll; leaves all 0.5 s / 10 s timers untouched) */
static void sgweb_fast_tick(void)
{
    if (!w_init)
        return;
    poll_cmds();
    write_live();
}
