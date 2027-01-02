/*
 * sgwait.c - dynamic wait after retract + heating in the wait (steps 8.11, 8.12), #included
 * by sgtap.c after sgheat.c and before sgweb.c. See docs/dynamic_wait.txt.
 *
 * The app's wait after retract is a polled check (V1.5.9, print struct P = *(0x2eb6d8)):
 *   P+0x30b (u8) = 2 while waiting, P+0x318 (u64) = wait start (CLOCK_MONOTONIC_RAW ms),
 *   exposure when now - start > P+0x25c + P+0x250 (float ms). P+0x2ac = layer.
 * Dynamic wait: our thread (20 Hz) watches each wait and, once the force is settled
 * (force change over the last WIN s = least-squares slope of the readings * WIN, below GRAD g [user: was GRAD g/s], at least MIN s
 * after the start), writes P+0x25c = elapsed - P+0x250: the app's own next pass starts the
 * exposure. The wait can only get shorter than the slicer's (= the maximum). The original
 * value is put back when the wait is over. Bottom layers: dynamic too, unless DB = 0 (then the
 * slicer wait); their count comes from the print file's settings (CTB v5 "BottomLayerCount";
 * the app keeps the decrypted settings on its heap, found by their 0xCAFEBABE marker and checked
 * against the header the app itself uses, P+0x108), else W_BOTDEF.
 * Continuous print heating (wset.wh; needs "heating during print" and the heater ready; works
 * with or without the dynamic wait): keeps heater mode 2 (H_DEV+0x114) active across the entire
 * layer (peel, tilt, Z lift, Z retract, and waits) under our thermostat (off at target - 0.5 C,
 * 30 s thermal-inertia hold, on at <= target - 1.0 C, hard ceiling at tank_max - 1.0 C), and
 * switches it OFF cleanly before UV exposure (W_GAP_MS + W_POLL_MS before wait end, or on
 * Dynamic Wait settle with W_REL_MS release margin when actively heating) and keeps it OFF for
 * the entire UV exposure (HB(P + W_EXPO) != 0). Resumes immediately when UV turns off. Stock
 * print warm-up (mode 1) and pre-heat (mode 3) are untouched, and heater is always turned off on
 * pause/stop/finish.
 * Tare in the wait (WT): the first time a wait is settled (same test and settings), the live
 * zero (sgweb.c) moves to the mean of those readings; with or without the dynamic wait.
 * Settings: <csvdir>/WAIT "DW WH GRAD WIN MIN [DB [WT]]" (default: off; DB missing = 1, WT = 0).
 * Command (sgweb.c): "wait DW WH GRAD WIN MIN DB WT". Kill switch: /customer/mod/sgwait_disable.
 * Profiles: "settings save NAME" / "settings restore NAME" use <csvdir>/profiles/NAME.txt (same one-line format); without a name
 * the Standard snapshot SETTINGS as before; live.json wait "pf":1 tells the page the names are supported.
 * "settings save|restore|defaults": snapshot <csvdir>/SETTINGS "DW WH GRAD WIN MIN DB WT AUTO HP
 * TPRE TPRINT TIME [N A B C D E F S P R T X Y]" of the wait, tare, auto-tare, heating and tilt
 * settings (not k, not pre-heat now); the tilt part since build 27 (12-field files still load).
 * Restore / defaults also queue the tilt profile (defaults = stock, sgtilt.c). Build 29 adds the
 * slow set (6) and the UI loop sleep (2): "... TIME N A..Y SA SB SC SD SE SF UI_IDLE UI_PRINT"
 * (12-, 25- and 33-field files load). Build 34 adds the gauge sync (ON AUTO OFFSET_MS), the wait override and the beep option:
 * "... UI_IDLE UI_PRINT GS_ON GS_AUTO GS_OFF_MS WOV BEEP" (38 fields) and then "ZOPT TILT2 SLOWEN JOBLOG" (plate move option, two-stage
 * fix, slow layers on, job logging on: 42 fields) and "DL_ON DL_LIMIT DL_LOWER DL_SLOWER DL_FASTER" (Dynamic lift: 47 fields; the older
 * lengths still load).
 * Only with the V1.5.9 code below (and sgheat's check for the heater part).
 */

#define W_PPTR     SG_PPTR     /* -> print struct P */
#define W_HDR      SG_PO_HDR   /* P+W_HDR -> file header: +0x1004 res x, +0x1008 res y,
                                  +0x1010 layers, +0x1028 total height (float) */
#define W_BOTDEF   3           /* bottom layers when the print file does not tell */
#define W_STATE    SG_PO_STATE
#define W_EXPO     SG_PO_FLAG  /* 1 = exposing */
#define W_START    SG_PO_START
#define W_EXTRA    SG_PO_EXTRA
#define W_WAIT     SG_PO_WAIT
#define W_LAYER    SG_PO_LAYER
#define W_HEATMIN  3.0         /* s: heat in the wait only after a wait this long */
#define W_GAP_MS   1000.0      /* heater off at least this long before the UV */
#define W_POLL_MS  200.0       /* margin for our 20 Hz check when the end is the slicer wait */
#define W_REL_MS   1150.0      /* settled: UV this long after the heater-off request (the
                                  app's heater thread acts on it within 0.1 s) */
#define W_LAST     30          /* layers kept for the page's bar chart */

#define w_sig w_sig_target

/* Override of the slicer's wait after retract: with the dynamic wait active on a layer, the slicer's wait is ignored,
 * even when it is shorter than what the dynamic wait decides: the wait lasts until the resin has settled (its parameters). A too short
 * slicer wait would otherwise end the wait before. Safety ceiling = 15 min (was 10 min), so a force that
 * never settles cannot stall the printer for ever. <csvdir>/WAITOV "ON", command "waitov ON". The wait must still be running when our
 * thread sees it (20 Hz). */
#define WOV_FILE    "WAITOV"
#define WEARLY_FILE "WAITEARLY"
#define WOV_CEIL_DEF 45.0               /* default normal-layer max wait ceiling (s) */
static struct { int on; } wov = {1};
#define WMIN2_FILE "WAIT2"
static struct { double min2; int n; double grad2, win2; int ng; } wm2 = {1.0, 0, 2.5, 1.0, 0};
/* Variant B: optional override for early layers 1..n (n = 0 -> disabled, main wset applies to all layers) */
static struct { int n; double grad, min, maxw; } wearly = {20, 10.0, 2.0, 60.0};


static int w_ok;                       /* code verified */
static void sgexpo_step(uintptr_t P, uint64_t now_ms);   /* sgexpo.c */
static void sgexpo_idle(uint64_t now_ms);
static void sgexpo_init(void);
static void sgzl_step(uintptr_t P, uint64_t now_ms);     /* sgzlift.c */
static void sgzl_idle(uint64_t now_ms);
static void sgzl_init(void);
static void sgexpo_reload(void);
static void sgzmon_step(uintptr_t P, uint64_t now_ms);   /* sgzmon.c */
static void sgzmon_idle(uint64_t now_ms);
static void sgzmon_init(void);
static void sgvat_step(uintptr_t P, uint64_t now_ms);    /* sgvat.c */
static void sgvat_idle(uint64_t now_ms);
static int  sgvat_probe_active(void);
static void sgvat_init(void);
static void sglevel_init(void);                          /* sglevel.c */
static void sglevel_idle(uint64_t now_ms);
static int  sglevel_probe_active(void);
static void sglevel_step(void);
static void sgvat_get_cfg(int *on, int *det, int *beep);
static void sgvat_set_cfg(int on, int det, int beep);
static void sgmx_init(void);                             /* sgmx.c (stand-in in sgnoaa.c) */
static void sgefc_init(void);                            /* sgefc.c (stand-in in sgnoaa.c) */
static void sglumen_init(void);                          /* sglumen_rt.c (stand-in in sgnoaa.c) */
static int sgefc_busy_wait(void);
static int sgefc_need_prearm(int layer, int bot, int trans);
static int sglumen_busy_wait(void);
static int e_uv_sig_ok(void);                            /* sgexpo.c */
static volatile pid_t w_pid;           /* process running the wait thread */
static struct { int dw, wh, db, wt; double grad, win, min, maxw; } wset = {0, SG_HAS_HEATER, 1, 0, 9.0, 0.5, 0.5, WOV_CEIL_DEF};
static int wait_is_early(int layer0)
{
    return wearly.n > 0 && layer0 + 1 <= wearly.n;
}
static double wait_grad_for(int layer0)
{
    return wait_is_early(layer0) ? wearly.grad : wset.grad;
}
static double wait_win_for(int layer0)
{
    (void)layer0;
    return wset.win;
}
static double wait_min_for(int layer0)
{
    return wait_is_early(layer0) ? wearly.min : wset.min;
}
static double wait_max_for(int layer0)
{
    return wait_is_early(layer0) ? wearly.maxw : wset.maxw;
}
typedef struct { int have, dw, wh, db, wt, au, hp, tpre, tprint, tilt, slow, ui, ui_i, ui_p, ext, gs_on, gs_au, gs_off, ov, beep, ext2, zo, t2, sen, jl, ext3, dl[5], dl_as, dl_suc, ext4, tcon, has_fan, fan[7], has_peel, peel_snap, has_tauto, tauto[3], has_man, man[12], ext6, min2n, ng, has_maxw, ext7, en, ext8, vat_on, vat_det, vat_beep;
                double grad, win, min, maxw, tv[13], sv[6], peel[8], min2, grad2, win2, egrad, emin, emax; long t; } wsnap_t;
static wsnap_t wsaved;                 /* the Standard snapshot <csvdir>/SETTINGS (live.json "snap"); named profiles are read when used */

/* the wait in progress (wait thread only, except the copy in wstat) */
static double sgexpo_rp_wait_ms(uintptr_t P, int layer, int fallback_bottom);
static int sgexpo_rp_bot(uintptr_t P, int layer);
static void sgexpo_eff_layers(uintptr_t P, int *bot_out, int *trans_out);
static pthread_mutex_t wc_lock = PTHREAD_MUTEX_INITIALIZER; /* outermost lock guarding wc across wait_thread & CPL */
static struct {
    int active, layer, bottom, dyn, fixed, handsoff, heat, heating, released, settled;
    uint64_t t0;                       /* app wait start, ms */
    uint64_t us0;                      /* the same moment on our clock (now_us) */
    float orig, extra, written;
    double max_ms, settle_ms, target_ms, off_ms, slicer_ms;
    int ovd;                           /* the override was applied to this wait */
    int rp;                            /* 1 = wait ceiling came from active resin profile */
    int wrote;                         /* 1 = P+W_WAIT was overwritten with wc.written */
    int settle_hits, early, wt;
    uint64_t settle_sample_us, change_timeout_us;
    double win_s, grad_g, min_s;       /* one policy for the whole wait */
    int rate_mode, win_auto, area_scale; /* Manual v2 Dynamic Wait modes */
    int area_jump;                     /* 1 = major cross-section jump vs previous layer */
    int suction_guard;                 /* 1 = confirmed suction cup protection active on this layer */
    int have_sq_raw, have_sq_hold, have_settle_raw; /* squish peak, +0.5 s sustained hold, & end-of-wait baseline */
    uint64_t sq_peak_us;
    double sq_max_raw, sq_hold_raw, settle_mean_raw;
    double cm2;                        /* decoded layer exposed area, cm^2 (0 if unknown) */
    double max_isl;                    /* decoded largest single island area, cm^2 (0 if unknown) */
    double min_gw;                     /* lowest observed g * win_eff during this wait (-1 = none) */
} wc;
static uint64_t w_last_t0, w_last_end; /* app ms */
static int w_last_layer = -1;
static int w_bot = W_BOTDEF, w_bot_file;  /* bottom layers of this job, 1 = from the file */
static double w_prev_s = -1;           /* last wait (settle time if settled), s */
static double w_ema_s = -1;            /* 3-layer EMA of wait times (s), for Wait & heat */
static double w_prev_cm2 = -1;         /* previous layer area (cm^2), for area-jump guard */
static double w_prev_max_isl = -1;     /* previous largest island area (cm^2), for squish-jump guard */
static double w_last_squish_g = 0.0;     /* peak positive retract squish force (g) on last finished wait */
static double w_last_squish_hold_g = -1.0; /* sustained hydraulic squish +0.45..0.75 s after peak (g, <0 = not measured) */
static double w_last_used_s = 0.0;     /* last finished wait duration (s) */
static int w_last_wait_max = 0;        /* 1 = last finished wait hit max ceiling */
static int w_last_wait_peaks = 0;      /* hydraulic squish peak count (2+ = "M" double-peak wave) */
static int w_last_wait_bins[SGCURVE_WBINS]; /* 35-bin (100 ms/bin) Wait/Squish hydraulic waveform (g) */
static int w_last_wait_nbins = 0;
static int w_last_wave_valid;
static int w_last_squish_layer = -1;   /* 0-based layer index of last finished wait */
static uint32_t w_last_expo_ms = 0u;   /* actual UV exposure duration (ms) of last finished exposure */
static int w_last_expo_layer = -1;     /* 0-based layer index of w_last_expo_ms */
static struct {
    int active, layer;
    float orig, written;
} w_pre;                               /* pre-armed P+W_WAIT before W_STATE==2 for 0 s slicer waits */
static int w_done_layer = -1;          /* last layer whose wait started in this job (-1 when idle) */

/* shared with the writer thread (live.json, CSV): under wlock */
static pthread_mutex_t wlock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    int active, layer, bottom, fixed, heating, rpw, settled, rate_mode;
    double el, max, grad, diff, nfloor, tgt_g, tgt_w;/* s, s, g/s (grad < 0 = not known yet), diff (g), noise floor (g), active target */
    int n, ntot, ns, nm, nh;           /* dynamic layers, total layers, settled, reached max, heated (this job) */
    double saved;                      /* s */
    struct { int layer; float used; int end, heated; } last[W_LAST];
    int nlast;
    int csv_pending;                   /* one CSV row carries the finished wait */
    float csv_used;
    int csv_end, csv_heated;
    int heat_target;
    const char *heat_decision;
    int tare_pending, tare_layer;      /* tare in the wait: new zero for sgweb.c */
    double tare_raw;
} wstat;

static uint64_t mono_raw_ms(void)      /* the app's clock (0xd2db0) */
{
    return sg_raw_ms();
}

static int valid_wait(double grad, double win, double min)
{
    return grad >= 0.05 && grad <= 30.0 && win >= 0.3 && win <= 600.0 && min >= 0.3;
}

static int valid_maxw(double maxw)
{
    return maxw >= 2.0 && maxw <= 300.0;
}

/* up to max numbers separated by spaces, then the end of the line: count, -1 = junk */
static int parse_nums(const char *p, double *v, int max)
{
    int n = 0;
    for (; n < max; n++) {
        while (*p == ' ')
            p++;
        if ((*p < '0' || *p > '9') && *p != '.')
            break;
        v[n] = parse_k(p);
        while ((*p >= '0' && *p <= '9') || *p == '.')
            p++;
    }
    while (*p == ' ' || *p == '\n' || *p == '\r')
        p++;
    return *p ? -1 : n;
}

static int is01(double v)
{
    return v == 0 || v == 1;
}

/* "DW WH GRAD WIN MIN [DB [WT [MAXW]]]" (DB missing = 1, WT = 0, MAXW missing = -1 keep current): 1 = parsed and valid */
static int parse_wait(const char *p, int *dw, int *wh, int *db, int *wt, double *grad,
                      double *win, double *min, double *maxw)
{
    double v[8] = {0, 0, 0, 0, 0, 1, 0, -1.0};
    int n = parse_nums(p, v, 8);
    if (n < 5)
        return 0;
    *dw = (int)v[0];
    *wh = (int)v[1];
    *db = (int)v[5];
    *wt = (int)v[6];
    *grad = v[2];
    *win = v[3];
    *min = v[4];
    *maxw = n >= 8 ? v[7] : -1.0;
    return is01(v[0]) && is01(v[1]) && is01(v[5]) && is01(v[6]) &&
           valid_wait(*grad, *win, *min) && (n < 8 || valid_maxw(*maxw));
}

/* write a small file atomically (tmp + fsync + rename): 1 = ok */
static int write_small(const char *path, const char *line, int n)
{
    char tmp[176];
    int fd;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    mkdir(sg_csvdir, 0755);
    fd = real_open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        return 0;
    if (real_write(fd, line, (size_t)n) != n) {
        real_close(fd);
        return 0;
    }
    int synced = fsync(fd) == 0;
    real_close(fd);
    if (synced && rename(tmp, path) == 0)
        return 1;
    unlink(tmp);
    return 0;
}

/* up to max space-separated numbers on one line; extra trailing tokens are ignored (forward-compat), -1 on invalid token */
static int parse_nums_pfx(const char *p, double *v, int max)
{
    int n = 0;
    while (n < max) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p || *p == '\n' || *p == '\r')
            break;
        int neg = 0;
        if (*p == '-') {
            neg = 1;
            p++;
        }
        if ((*p < '0' || *p > '9') && *p != '.')
            return -1;
        double val = parse_k(p);
        v[n++] = neg ? -val : val;
        while ((*p >= '0' && *p <= '9') || *p == '.')
            p++;
        if (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
            return -1;
    }
    return n;
}

/* parse a v2 "#sgprof 2" key=value snapshot; unknown keys and extra trailing values are silently ignored */
static void load_snap_kv(char *buf, wsnap_t *o)
{
    int have_t = 0, have_wait = 0, have_auto = 0, have_heat = 0, has_gs = 0, has_ov = 0, has_beep = 0;
    int has_zo = 0, has_t2 = 0, has_sen = 0, has_jl = 0;
    char *p = buf;
    o->hp = 9;
    o->au = 1;
    while (*p) {
        char *eol = p;
        while (*eol && *eol != '\n' && *eol != '\r')
            eol++;
        char saved = *eol;
        *eol = 0;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p && *p != '#') {
            char *eq = strchr(p, '=');
            if (eq) {
                *eq = 0;
                const char *k = p, *val = eq + 1;
                double v[16];
                int n;
                if (strcmp(k, "t") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && v[0] > 0) {
                        o->t = (long)v[0];
                        have_t = 1;
                    }
                } else if (strcmp(k, "wait") == 0) {
                    n = parse_nums_pfx(val, v, 8);
                    if (n >= 7 && is01(v[0]) && is01(v[1]) && is01(v[5]) && is01(v[6]) && valid_wait(v[2], v[3], v[4])) {
                        o->dw = (int)v[0]; o->wh = (int)v[1]; o->grad = v[2]; o->win = v[3];
                        o->min = v[4]; o->db = (int)v[5]; o->wt = (int)v[6];
                        have_wait = 1;
                        if (n >= 8 && valid_maxw(v[7])) {
                            o->maxw = v[7];
                            o->has_maxw = 1;
                        }
                    }
                } else if (strcmp(k, "wearly") == 0) {
                    n = parse_nums_pfx(val, v, 4);
                    if (n >= 4 && v[0] >= 0 && v[0] <= 999 && v[0] == (double)(int)v[0] &&
                        v[1] >= 0.05 && v[1] <= 30.0 && v[2] >= 0.3 && v[2] <= 60.0 && valid_maxw(v[3])) {
                        o->en = (int)v[0]; o->egrad = v[1]; o->emin = v[2]; o->emax = v[3];
                        o->ext7 = 1;
                    }
                } else if (strcmp(k, "auto") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->au = (int)v[0];
                        have_auto = 1;
                    }
                } else if (strcmp(k, "heat") == 0) {
                    if (parse_nums_pfx(val, v, 3) >= 3) {
                        o->hp = (int)v[0]; o->tpre = (int)v[1]; o->tprint = (int)v[2];
                        have_heat = 1;
                    }
                } else if (strcmp(k, "tilt") == 0) {
                    if (parse_nums_pfx(val, v, 13) >= 13 && tp_valid(v)) {
                        o->tilt = 1;
                        memcpy(o->tv, v, sizeof o->tv);
                    }
                } else if (strcmp(k, "tcs") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->ext4 = 1;
                        o->tcon = (int)v[0];
                    }
                } else if (strcmp(k, "slow") == 0) {
                    if (parse_nums_pfx(val, v, 6) >= 6 && sl_valid(v)) {
                        o->slow = 1;
                        memcpy(o->sv, v, sizeof o->sv);
                    }
                } else if (strcmp(k, "sen") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->sen = (int)v[0];
                        has_sen = 1;
                    }
                } else if (strcmp(k, "ui") == 0) {
                    if (parse_nums_pfx(val, v, 2) >= 2 && u_valid(v[0], v[1])) {
                        o->ui = 1;
                        o->ui_i = (int)v[0]; o->ui_p = (int)v[1];
                    }
                } else if (strcmp(k, "gs") == 0) {
                    if (parse_nums_pfx(val, v, 3) >= 3 && is01(v[0]) && is01(v[1]) &&
                        v[2] >= 0 && v[2] < 1000 && v[2] == (int)v[2]) {
                        o->gs_on = (int)v[0]; o->gs_au = (int)v[1]; o->gs_off = (int)v[2];
                        has_gs = 1;
                    }
                } else if (strcmp(k, "ov") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->ov = (int)v[0];
                        has_ov = 1;
                    }
                } else if (strcmp(k, "beep") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->beep = (int)v[0];
                        has_beep = 1;
                    }
                } else if (strcmp(k, "zo") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->zo = (int)v[0];
                        has_zo = 1;
                    }
                } else if (strcmp(k, "t2") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->t2 = (int)v[0];
                        has_t2 = 1;
                    }
                } else if (strcmp(k, "jl") == 0) {
                    if (parse_nums_pfx(val, v, 1) == 1 && is01(v[0])) {
                        o->jl = (int)v[0];
                        has_jl = 1;
                    }
                } else if (strcmp(k, "dl") == 0) {
                    n = parse_nums_pfx(val, v, 7);
                    if (n >= 5 && dl_valid(v)) {
                        o->ext3 = 1;
                        for (int i = 0; i < 5; i++)
                            o->dl[i] = (int)v[i];
                        if (n >= 6 && is01(v[5]))
                            o->dl_as = (int)v[5];
                        if (n >= 7 && is01(v[6]))
                            o->dl_suc = (int)v[6];
                    }
                } else if (strcmp(k, "fan") == 0) {
                    if (parse_nums_pfx(val, v, 7) >= 7 && v[0] >= 0 && v[0] <= 2 && v[0] == (int)v[0]) {
                        o->has_fan = 1;
                        for (int i = 0; i < 7; i++)
                            o->fan[i] = (int)v[i];
                    }
                } else if (strcmp(k, "peel") == 0) {
                    n = parse_nums_pfx(val, v, 9);
                    if (n >= 8 && is01(v[0])) {
                        o->has_peel = 1;
                        for (int i = 0; i < 8; i++)
                            o->peel[i] = v[i];
                        if (n >= 9 && is01(v[8]))
                            o->peel_snap = (int)v[8];
                    }
                } else if (strcmp(k, "tauto") == 0) {
                    n = parse_nums_pfx(val, v, 3);
                    if (n >= 2 && is01(v[0]) && v[1] >= 0 && v[1] <= 2 && v[1] == (int)v[1]) {
                        o->has_tauto = 1;
                        o->tauto[0] = (int)v[0];
                        o->tauto[1] = (int)v[1];
                        if (n >= 3 && !sgtilt_stress_valid(v[2]))
                            return; /* reject invalid snapshot instead of silently restoring a preset */
                        o->tauto[2] = n >= 3 ? (int)v[2] : 0;
                    }
                } else if (strcmp(k, "manadv") == 0) {
                    n = parse_nums_pfx(val, v, 12);
                    if (n == 12 && is01(v[0]) && v[1] >= 0 && v[1] <= 10 && is01(v[2]) && is01(v[3]) &&
                        is01(v[4]) && (v[5] == 0 || (v[5] >= 1500 && v[5] <= 6000)) && is01(v[6]) &&
                        v[7] >= 80 && v[7] <= 700 && is01(v[8]) && is01(v[9]) &&
                        v[10] >= 10 && v[10] <= 40 && v[11] >= 4 && v[11] <= 15) {
                        o->has_man = 1;
                        for (int i = 0; i < 12; i++)
                            o->man[i] = (int)v[i];
                    }
                } else if (strcmp(k, "vat") == 0) {
                    n = parse_nums_pfx(val, v, 3);
                    if (n >= 2 && is01(v[0]) && (v[1] == 0.0 || v[1] == 1.0 || v[1] == 2.0)) {
                        o->ext8 = 1;
                        o->vat_on = (int)v[0];
                        o->vat_det = (int)v[1];
                        o->vat_beep = (n >= 3 && is01(v[2])) ? (int)v[2] : -1;
                    }
                }
            }
        }
        if (!saved)
            break;
        p = eol + 1;
        while (*p == '\n' || *p == '\r')
            p++;
    }
    (void)have_auto; (void)have_heat;
    o->ext = has_gs && has_ov && has_beep;
    o->ext2 = has_zo && has_t2 && has_sen && has_jl;
    o->have = have_wait && have_t;
}

/* a snapshot file (v2 "#sgprof 2" key=value OR legacy one-line 12-71 numbers) into *o; o->have = 0 if missing or invalid */
static void load_snap(const char *path, wsnap_t *o)
{
    char buf[2048];
    double v[71];
    int n;
    memset(o, 0, sizeof *o);
    o->dl_as = -1;
    o->dl_suc = -1;
    o->peel_snap = -1;
    if (read_small(path, buf, sizeof buf) <= 0)
        return;
    if (strncmp(buf, "#sgprof", 7) == 0) {
        load_snap_kv(buf, o);
        return;
    }
    if (((n = parse_nums(buf, v, 71)) != 12 && n != 25 && n != 33 && n != 38 && n != 42 && n != 47 && n != 48 && n != 63 && n != 68 && n != 69 && n != 71) ||
        !is01(v[0]) || !is01(v[1]) || !is01(v[5]) || !is01(v[6]) || !is01(v[7]) ||
        !valid_wait(v[2], v[3], v[4]))
        return;
    o->dw = (int)v[0];
    o->wh = (int)v[1];
    o->grad = v[2];
    o->win = v[3];
    o->min = v[4];
    o->db = (int)v[5];
    o->wt = (int)v[6];
    o->au = (int)v[7];
    o->hp = (int)v[8];             /* 9 = heating not available when saved */
    o->tpre = (int)v[9];
    o->tprint = (int)v[10];
    o->t = (long)v[11];
    o->tilt = n >= 25 && tp_valid(v + 12);   /* + tilt N, A..Y */
    if (o->tilt)
        memcpy(o->tv, v + 12, sizeof o->tv);
    o->slow = n >= 33 && sl_valid(v + 25);    /* + slow set A..F, UI sleep */
    if (o->slow)
        memcpy(o->sv, v + 25, sizeof o->sv);
    o->ui = n >= 33 && u_valid(v[31], v[32]);
    o->ui_i = (int)v[31];
    o->ui_p = (int)v[32];
    o->ext = n >= 38 && is01(v[33]) && is01(v[34]) && v[35] >= 0 && v[35] < 1000 && v[35] == (int)v[35] &&
                 is01(v[36]) && is01(v[37]);   /* + gauge sync ON AUTO OFFSET, wait override, beep */
    if (o->ext) {
        o->gs_on = (int)v[33];
        o->gs_au = (int)v[34];
        o->gs_off = (int)v[35];
        o->ov = (int)v[36];
        o->beep = (int)v[37];
    }
    o->ext2 = o->ext && n >= 42 && is01(v[38]) && is01(v[39]) && is01(v[40]) && is01(v[41]);   /* + plate move, two-stage fix, slow layers on, job log on */
    if (o->ext2) {
        o->zo = (int)v[38];
        o->t2 = (int)v[39];
        o->sen = (int)v[40];
        o->jl = (int)v[41];
    }
    o->ext3 = o->ext2 && n >= 47 && dl_valid(v + 42);   /* + Dynamic lift ON LIMIT LOWER SLOWER FASTER */
    if (o->ext3)
        for (int i = 0; i < 5; i++)
            o->dl[i] = (int)v[42 + i];
    o->ext4 = o->ext3 && n >= 48 && is01(v[47]);       /* + custom tilt speeds switch (the tilt values are the custom profile) */
    o->tcon = o->ext4 ? (int)v[47] : 0;
    int ext5 = o->ext4 && n >= 63 && (v[48] == 0 || v[48] == 1 || v[48] == 2) && is01(v[55]);  /* + Smart UV Fan (7) + Dynamic Tilt (8) */
    if (ext5) {
        o->has_fan = 1;
        o->has_peel = 1;
        for (int i = 0; i < 7; i++)
            o->fan[i] = (int)v[48 + i];
        for (int i = 0; i < 8; i++)
            o->peel[i] = v[55 + i];
    }
    o->ext6 = ext5 && n == 68 && v[63] >= 0.5 && v[64] >= 0 && v[64] <= 99999 && v[64] == (double)(int)v[64] &&
              v[65] >= 0.05 && v[65] <= 20.0 && v[66] >= 0.5 && v[66] <= 600.0 &&
              v[67] >= 0 && v[67] <= 99999 && v[67] == (double)(int)v[67];
    if (o->ext6) {
        o->min2 = v[63];
        o->min2n = (int)v[64];
        o->grad2 = v[65];
        o->win2 = v[66];
        o->ng = (int)v[67];
    }
    o->ext7 = ext5 && (n == 69 || n == 71) && valid_maxw(v[63]) && v[64] >= 0 && v[64] <= 999 && v[64] == (double)(int)v[64] &&
              v[65] >= 0.05 && v[65] <= 20.0 && v[66] >= 0.5 && v[66] <= 60.0 && valid_maxw(v[67]) && v[68] == 1.0;
    if (o->ext7) {
        o->maxw = v[63];
        o->has_maxw = 1;
        o->en = (int)v[64];
        o->egrad = v[65];
        o->emin = v[66];
        o->emax = v[67];
    }
    o->ext8 = o->ext7 && n == 71 && is01(v[69]) && (v[70] == 0.0 || v[70] == 1.0 || v[70] == 2.0);
    if (o->ext8) {
        o->vat_on = (int)v[69];
        o->vat_det = (int)v[70];
        o->vat_beep = -1;
    }
    o->have = 1;
}

static void load_saved(void)
{
    char path[160];
    snprintf(path, sizeof path, "%s/SETTINGS", sg_csvdir);
    load_snap(path, &wsaved);
}

static void sgwait_load(void)
{
    char path[160], buf[80];
    int dw, wh, db, wt, have_w = 0, have_maxw = 0;
    double g, w, m, maxw = WOV_CEIL_DEF;
    snprintf(path, sizeof path, "%s/WAIT", sg_csvdir);
    if (read_small(path, buf, sizeof buf) > 0 && parse_wait(buf, &dw, &wh, &db, &wt, &g, &w, &m, &maxw)) {
        have_w = 1;
        have_maxw = maxw > 0.0;
    }
    wov.on = 1;
    /* Migrate active values from legacy WAIT2 file if WAIT had < 8 fields (pre-Variant A) */
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, WMIN2_FILE);
    if (!have_maxw && read_small(path, buf, sizeof buf) > 0) {
        double v[5] = {1.0, 0, have_w ? g : wset.grad, have_w ? w : wset.win, 0};
        int c = parse_nums(buf, v, 5);
        if (c >= 2 && c <= 5 && v[0] >= 0.5 && v[2] >= 0.05 && v[2] <= 20.0 && v[3] >= 0.5 && v[3] <= 600.0) {
            if (have_w) {
                if ((int)v[1] == 0)
                    m = v[0];
                if ((c >= 5 ? (int)v[4] : (int)v[1]) == 0) {
                    g = v[2];
                    w = v[3];
                }
            }
            wm2.min2 = v[0];
            wm2.n = (int)v[1];
            wm2.grad2 = v[2];
            wm2.win2 = v[3];
            wm2.ng = c >= 5 ? (int)v[4] : (int)v[1];
        }
    }
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, WEARLY_FILE);
    int have_we = 0, en = 20;
    double eg = 7.0, em = 2.0, emx = 45.0;
    if (read_small(path, buf, sizeof buf) > 0) {
        double ev[4];
        if (parse_nums(buf, ev, 4) == 4 && ev[0] >= 0 && ev[0] <= 999 && ev[0] == (double)(int)ev[0] &&
            ev[1] >= 0.05 && ev[1] <= 20.0 && ev[2] >= 0.5 && ev[2] <= 60.0 && valid_maxw(ev[3])) {
            en = (int)ev[0];
            eg = ev[1];
            em = ev[2];
            emx = ev[3] >= em + 0.5 ? ev[3] : (em + 0.5 <= 300.0 ? em + 0.5 : 300.0);
            have_we = 1;
        }
    }
    if (have_w && w > 30.0)
        w = 30.0;
    if (have_w && m > 60.0)
        m = 60.0;
    pthread_mutex_lock(&wlock);
    if (have_w) {
        wset.dw = dw;
        wset.wh = wh;
        wset.db = db;
        wset.wt = 0; (void)wt;        /* tare-in-wait retired; kept 0 for file/snapshot format compatibility */
        wset.grad = g;
        wset.win = w;
        wset.min = m;
        if (have_maxw)
            wset.maxw = maxw;
    }
    if (have_we) {
        wearly.n = en;
        wearly.grad = eg;
        wearly.min = em;
        wearly.maxw = emx;
    }
    wm2.min2 = wset.min;
    wm2.n = 0;
    wm2.grad2 = wset.grad;
    wm2.win2 = wset.win;
    wm2.ng = 0;
    pthread_mutex_unlock(&wlock);
    load_saved();
}

/* "waitearly N EGRAD EMIN EMAX" (N = 0..999, 0 = disabled) */
static void sgwait_early_cmd(const char *c, char *res, size_t len)
{
    char path[160], line[64];
    double v[4], emx;
    int n;
    if (!w_ok) {
        snprintf(res, len, "error: dynamic wait not available (unknown app version or disabled)");
        return;
    }
    if (parse_nums(c, v, 4) != 4 || v[0] < 0 || v[0] > 999 || v[0] != (double)(int)v[0] ||
        v[1] < 0.05 || v[1] > 30.0 || v[2] < 0.3 || v[2] > 60.0 || !valid_maxw(v[3])) {
        snprintf(res, len, "error: bad waitearly command");
        return;
    }
    emx = v[3] >= v[2] + 0.5 ? v[3] : (v[2] + 0.5 <= 300.0 ? v[2] + 0.5 : 300.0);
    pthread_mutex_lock(&wlock);
    wearly.n = (int)v[0];
    wearly.grad = v[1];
    wearly.min = v[2];
    wearly.maxw = emx;
    n = snprintf(line, sizeof line, "%d %.2f %.1f %.1f\n", wearly.n, wearly.grad, wearly.min, wearly.maxw);
    pthread_mutex_unlock(&wlock);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, WEARLY_FILE);
    if (!write_small(path, line, n))
        snprintf(res, len, "error: set, but saving %s failed", path);
}

/* "waitmin2 MIN2 N [GRAD2 [WIN2 [NG]]]" (missing values stay as they are) */
static void sgwait_min2_cmd(const char *c, char *res, size_t len)
{
    char path[160], line[64];
    double v[5];
    int n, cnt;
    if (!w_ok) {
        snprintf(res, len, "error: dynamic wait not available (unknown app version or disabled)");
        return;
    }
    pthread_mutex_lock(&wlock);
    v[0] = 1;
    v[1] = 0;
    v[2] = wm2.grad2;
    v[3] = wm2.win2;
    v[4] = wm2.ng;
    pthread_mutex_unlock(&wlock);
    cnt = parse_nums(c, v, 5);
    if (cnt < 2 || cnt > 5 || v[0] < 0.5 || v[1] < 0 || v[1] > 99999 || v[1] != (double)(int)v[1] || v[2] < 0.05 || v[2] > 20.0 || v[3] < 0.5 || v[3] > 600.0 ||
        v[4] < 0 || v[4] > 99999 || v[4] != (double)(int)v[4]) {
        snprintf(res, len, "error: bad waitmin2 command");
        return;
    }
    pthread_mutex_lock(&wlock);
    wm2.min2 = v[0];
    wm2.n = (int)v[1];
    wm2.grad2 = v[2];
    wm2.win2 = v[3];
    wm2.ng = (int)v[4];
    n = snprintf(line, sizeof line, "%.2f %d %.2f %.2f %d\n", wm2.min2, wm2.n, wm2.grad2, wm2.win2, wm2.ng);
    pthread_mutex_unlock(&wlock);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, WMIN2_FILE);
    if (!write_small(path, line, n))
        snprintf(res, len, "error: set, but saving %s failed", path);
}

/* "waitov 0|1" */
static void sgwait_ov_cmd(const char *c, char *res, size_t len)
{
    char path[160], line[8];
    int on, n;
    if (!w_ok) {
        snprintf(res, len, "error: dynamic wait not available (unknown app version or disabled)");
        return;
    }
    if (!parse_int(&c, &on) || on > 1) {
        snprintf(res, len, "error: bad waitov command");
        return;
    }
    wov.on = 1;                        /* kept for old snapshots / pages: the value is ignored, the override is always on */
    (void)on;
    n = snprintf(line, sizeof line, "%d\n", on);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, WOV_FILE);
    if (!write_small(path, line, n))
        snprintf(res, len, "error: set, but saving %s failed", path);
}

/* set + save the wait settings: 1 = ok, else res = the error */
static int wait_apply(int dw, int wh, int db, int wt, double g, double w, double m, double maxw,
                      char *res, size_t len)
{
    char path[160], line[80];
    int n;
    double mw;
    if (wh && !h_heat) {
        snprintf(res, len, "error: heating not available");
        return 0;
    }
    if (w > 30.0)
        w = 30.0;
    if (m > 60.0)
        m = 60.0;
    pthread_mutex_lock(&wlock);
    mw = valid_maxw(maxw) ? maxw : wset.maxw;
    if (mw < m + 0.5)
        mw = m + 0.5 <= 300.0 ? m + 0.5 : 300.0;
    wset.dw = dw;                      /* the wait thread reads these at each wait start */
    wset.wh = wh;
    wset.db = db;
    wset.wt = 0; (void)wt;
    wset.grad = g;
    wset.win = w;
    wset.min = m;
    wset.maxw = mw;
    wm2.min2 = m;
    wm2.n = 0;
    wm2.grad2 = g;
    wm2.win2 = w;
    wm2.ng = 0;
    pthread_mutex_unlock(&wlock);
    n = snprintf(line, sizeof line, "%d %d %.2f %.2f %.2f %d 0 %.1f\n", dw, wh, g, w, m, db, mw);
    snprintf(path, sizeof path, "%s/WAIT", sg_csvdir);
    if (!write_small(path, line, n)) {
        snprintf(res, len, "error: set, but saving %s failed", path);
        return 0;
    }
    return 1;
}

static void sgwait_cmd(const char *c, char *res, size_t len)
{
    int dw, wh, db, wt;
    double g, w, m, maxw;
    if (!w_ok) {
        snprintf(res, len, "error: dynamic wait not available (unknown app version or disabled)");
        return;
    }
    if (!parse_wait(c, &dw, &wh, &db, &wt, &g, &w, &m, &maxw)) {
        snprintf(res, len, "error: bad wait command");
        return;
    }
    wait_apply(dw, wh, db, wt, g, w, m, maxw, res, len);
}

/* the profile name after "save" / "restore": 0 = none (the Standard snapshot SETTINGS), 1 = valid (name, file path), -1 = bad.
 * Letters, digits, space, - _ . ; 1-32 characters; first and last not a space; "Standard" is the unnamed one (page rule). */
static int prof_name(const char *p, char *name, size_t nlen, char *path, size_t plen)
{
    size_t i = 0;
    while (*p == ' ')
        p++;
    for (; *p && *p != '\n' && *p != '\r'; p++) {
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == ' ' || *p == '-' || *p == '_' || *p == '.') ||
            i + 1 >= nlen || i >= 32)
            return -1;
        name[i++] = *p;
    }
    while (i && name[i - 1] == ' ')
        i--;
    name[i] = 0;
    if (!i)
        return 0;
    if (name[0] == '.')
        return -1;
    snprintf(path, plen, "%s/profiles/%s.txt", sg_csvdir, name);
    return 1;
}

/* "save [NAME]" | "restore [NAME]" | "defaults": key=value v2 snapshots; NAME = a profile in <csvdir>/profiles */
static void sgset_cmd(const char *c, char *res, size_t len)
{
    char line[2048], path[200], h[48], pname[40];
    int named;
    wsnap_t ws;
    int n, dw, wh, db, wt, au, hp, tpre, tprint, tilt, slow, ui, ui_i, ui_p;
    int ext, gs_on = 0, gs_au = 1, gs_off = 0, ov, beep, ext2, zo = 0, t2 = 0, sen = 1, jl = 1, ext3 = 0, dlv[7] = {0, 4000, 1500, 20, 5, 0, 1}, dl_as = -1, dl_suc = -1, tcon = 0, ext4_defaults = 0;
    int has_fan = 0, has_peel = 0, peel_snap = -1, has_tauto = 0, tautov[3] = {0, 1, 0}, has_man = 0, manv[12] = {1, 4, 1, 1, 1, 3500, 1, 400, 1, 1, 10, 8}, fanv[7] = {0, 60, 100, 30, 40, 40, 1}, ext6 = 0, min2n = 0, ng = 20, has_maxw = 0, ext7 = 0, en = 20, ext8 = 0, vat_on = 1, vat_det = 1, vat_beep = 0;
    double g, w, m, maxw = WOV_CEIL_DEF, tv[13], sv[6], peelv[9] = {0, 45, 140, 20, 11.0, 35.0, 0.0, 1, 0}, min2 = 0.5, grad2 = 5.0;
    double egrad = 10.0, emin = 0.5, emax = 60.0;
    if (!w_ok) {
        snprintf(res, len, "error: settings not available (unknown app version or disabled)");
        return;
    }
    snprintf(path, sizeof path, "%s/SETTINGS", sg_csvdir);
    named = 0;
    pname[0] = 0;
    if (strncmp(c, "save", 4) == 0 || strncmp(c, "restore", 7) == 0) {
        named = prof_name(c + (c[0] == 's' ? 4 : 7), pname, sizeof pname, path, sizeof path);
        if (named < 0) {
            snprintf(res, len, "error: bad profile name");
            return;
        }
        if (named) {
            char dir[176];
            snprintf(dir, sizeof dir, "%s/profiles", sg_csvdir);
            mkdir(dir, 0755);
        }
    }
    if (strncmp(c, "save", 4) == 0) {
        pthread_mutex_lock(&wlock);
        maxw = wset.maxw; en = wearly.n; egrad = wearly.grad; emin = wearly.min; emax = wearly.maxw;
        pthread_mutex_unlock(&wlock);
        n = snprintf(line, sizeof line,
                     "#sgprof 2\n"
                     "t=%ld\n"
                     "wait=%d %d %.2f %.2f %.2f %d %d %.1f\n"
                     "wearly=%d %.2f %.1f %.1f\n"
                     "auto=%d\n"
                     "heat=%d %d %d\n",
                     (long)time(NULL),
                     wset.dw, wset.wh, wset.grad, wset.win, wset.min, wset.db, wset.wt, maxw,
                     en, egrad, emin, emax,
                     w_auto,
                     h_heat ? HB(H_UI + 0x14) : 9, h_heat ? (int)HI(H_MACH + SG_MACH_TANK_PRE) : 0,
                     h_heat ? sg_tprint_real() : 0);
        if (sgtilt_tc_get(tv, &tcon) && tp_valid(tv) && n < (int)sizeof line - 96) {
            n += snprintf(line + n, sizeof line - (size_t)n, "tilt=");
            for (int i = 0; i < 13 && n < (int)sizeof line - 8; i++)
                n += snprintf(line + n, sizeof line - (size_t)n, "%s%d", i ? " " : "", (int)tv[i]);
            n += snprintf(line + n, sizeof line - (size_t)n, "\ntcs=%d\n", tcon);
        }
        sgtilt_slow_get(sv);
        if (n < (int)sizeof line - 64) {
            n += snprintf(line + n, sizeof line - (size_t)n, "slow=%d %d %d %d %d %d\nsen=%d\nui=%d %d\n",
                          (int)sv[0], (int)sv[1], (int)sv[2], (int)sv[3], (int)sv[4], (int)sv[5],
                          sl_enabled(), u_idle, u_print);
        }
        sgtilt_gsync_get(&gs_on, &gs_au, &gs_off);
        if (n < (int)sizeof line - 96) {
            n += snprintf(line + n, sizeof line - (size_t)n,
                          "gs=%d %d %d\nov=%d\nbeep=%d\nzo=%d\nt2=%d\njl=%d\n",
                          gs_on, gs_au, gs_off, wov.on, sgtilt_beep_get(),
                          h_ok ? z_opt : 0, sgtilt_fix_get(), joblog_on());
        }
        sgtilt_dl_get(dlv);
        sgfan_get(fanv);
        sgtilt_peel_get(peelv);
        sgtilt_auto_get(tautov);
        sgtilt_man_get(manv);
        sgvat_get_cfg(&vat_on, &vat_det, &vat_beep);
        if (n < (int)sizeof line - 230) {
            n += snprintf(line + n, sizeof line - (size_t)n,
                          "dl=%d %d %d %d %d %d %d\n"
                          "fan=%d %d %d %d %d %d %d\n"
                          "peel=%d %d %d %d %.1f %.1f %.1f %d %d\n"
                          "tauto=%d %d %d\n"
                          "manadv=%d %d %d %d %d %d %d %d %d %d %d %d\n"
                          "vat=%d %d %d\n",
                          dlv[0], dlv[1], dlv[2], dlv[3], dlv[4], dlv[5], dlv[6],
                          fanv[0], fanv[1], fanv[2], fanv[3], fanv[4], fanv[5], fanv[6],
                          (int)peelv[0], (int)peelv[1], (int)peelv[2], (int)peelv[3],
                          peelv[4], peelv[5], peelv[6], (int)peelv[7], (int)peelv[8],
                          tautov[0], tautov[1], tautov[2],
                          manv[0], manv[1], manv[2], manv[3], manv[4], manv[5],
                          manv[6], manv[7], manv[8], manv[9], manv[10], manv[11],
                          vat_on, vat_det, vat_beep);
        }
        if (n >= (int)sizeof line)
            n = (int)sizeof line - 1;
        if (!write_small(path, line, n))
            snprintf(res, len, "error: saving %s failed", path);
        if (!named)
            load_saved();
        return;
    }
    if (strncmp(c, "restore", 7) == 0) {
        if (named) {
            load_snap(path, &ws);
        } else {
            load_saved();
            ws = wsaved;
        }
        if (!ws.have) {
            if (named)
                snprintf(res, len, "error: profile '%s' not found or not valid", pname);
            else
                snprintf(res, len, "error: no saved settings on the printer");
            return;
        }
        dw = ws.dw; wh = ws.wh; db = ws.db; wt = ws.wt; au = ws.au;
        g = ws.grad; w = ws.win; m = ws.min;
        hp = ws.hp; tpre = ws.tpre; tprint = ws.tprint;
        tilt = ws.tilt;
        memcpy(tv, ws.tv, sizeof tv);
        slow = ws.slow;
        memcpy(sv, ws.sv, sizeof sv);
        ui = ws.ui; ui_i = ws.ui_i; ui_p = ws.ui_p;
        ext = ws.ext; gs_on = ws.gs_on; gs_au = ws.gs_au; gs_off = ws.gs_off; ov = ws.ov; beep = ws.beep;
        ext2 = ws.ext2; zo = ws.zo; t2 = ws.t2; sen = ws.sen; jl = ws.jl;
        ext3 = ws.ext3;
        for (int i = 0; i < 5; i++)
            dlv[i] = ws.dl[i];
        dl_as = ws.dl_as;
        dl_suc = ws.dl_suc;
        tcon = ws.tcon;
        has_fan = ws.has_fan;
        if (has_fan)
            memcpy(fanv, ws.fan, sizeof fanv);
        has_peel = ws.has_peel;
        if (has_peel) {
            memcpy(peelv, ws.peel, sizeof ws.peel);
            peel_snap = ws.peel_snap;
        }
        has_tauto = ws.has_tauto;
        if (has_tauto)
            memcpy(tautov, ws.tauto, sizeof tautov);
        has_man = ws.has_man;
        if (has_man)
            memcpy(manv, ws.man, sizeof manv);
        ext6 = ws.ext6;
        if (ext6) {
            min2 = ws.min2; min2n = ws.min2n; grad2 = ws.grad2; ng = ws.ng;
        }
        has_maxw = ws.has_maxw;
        if (has_maxw)
            maxw = ws.maxw;
        ext7 = ws.ext7;
        if (ext7) {
            en = ws.en; egrad = ws.egrad; emin = ws.emin; emax = ws.emax;
        }
        ext8 = ws.ext8;
        if (ext8) {
            vat_on = ws.vat_on; vat_det = ws.vat_det; vat_beep = ws.vat_beep;
        }
        if (!ws.ext4 && ws.tilt) {          /* an older snapshot: custom speeds on when the saved profile is not the stock one */
            double st[13];
            sgtilt_stock(st);
            tcon = 0;
            for (int i = 0; i < 13; i++)
                if (tv[i] != st[i])
                    tcon = 1;
        }
    } else if (strncmp(c, "defaults", 8) == 0) {
        dw = 0; wh = h_heat ? 1 : 0; db = 1; wt = 0; au = 1;
        g = 5.0; w = 0.5; m = 0.5;
        hp = 1; tpre = 30; tprint = 40;
        tilt = 0;                      /* the stored custom values stay: only the switch goes off (below) */
        sgtilt_stock(tv);
        slow = 1;
        memcpy(sv, sl_def, sizeof sv);
        ui = 1; ui_i = 50; ui_p = 200;
        ext = 1; gs_on = 1; gs_au = 1; gs_off = 0; ov = 0; beep = 0;
        ext2 = 1; zo = 0; t2 = 0; sen = 1; jl = 1;
        ext3 = 1; dl_as = 1; dl_suc = 1;
        tcon = 0;
        ext4_defaults = 1;
        has_fan = 1; has_peel = 1; peel_snap = 0; has_tauto = 1; has_man = 1;
        ext6 = 0;
        has_maxw = 1;
        ext7 = 1;
        ext8 = 1; vat_on = 1; vat_det = 1; vat_beep = 0;
    } else {
        snprintf(res, len, "error: bad settings command");
        return;
    }
    if (wh && !h_heat)
        wh = 0;
    if (!wait_apply(dw, wh, db, wt, g, w, m, (has_maxw || strncmp(c, "defaults", 8) == 0) ? maxw : -1.0, res, len))
        return;
    set_auto(au);
    if (h_heat && (hp == 0 || hp == 1)) {      /* pre-heat now: left as it is */
        if (tpre < H_TMIN) tpre = H_TMIN;
        if (tpre > H_TPREMAX) tpre = H_TPREMAX;
        if (tprint < H_TMIN) tprint = H_TMIN;
        if (tprint > H_TPRTMAX) tprint = H_TPRTMAX;
        if (ext2)                      /* the 5th number = the plate move option; the pre-heat state is unchanged: no plate move */
            snprintf(h, sizeof h, "%d %d %d %d %d", HB(H_UI + 0x15), tpre, hp, tprint, zo);
        else
            snprintf(h, sizeof h, "%d %d %d %d", HB(H_UI + 0x15), tpre, hp, tprint);
        z_quiet = 1;                   /* a restore never moves the plate */
        sgheat_cmd(h, res, len);
        z_quiet = 0;
    }
    if (ext2 && t2)                    /* the fix first: stage angles and the sync need it */
        sgtilt_fix_cmd("1", res, len);
    if (tilt && tp_ok)                 /* the custom profile + switch; applied at the next safe moment (sgtilt.c) */
        sgtilt_tc_set(tv, tcon);
    else if (!tilt && ext4_defaults)   /* defaults: custom speeds off, the stored values stay */
        sgtilt_mode_cmd("0", res, len);
    if (slow && tp_ok) {
        double s2[6];
        memcpy(s2, sv, sizeof s2);
        if (!sl_apply_set(s2, res, len)) {     /* stage angles need the fix: then one stage */
            s2[4] = s2[5] = 0;
            sl_apply_set(s2, res, len);
        }
    }
    if (ui && u_ok)
        u_apply(ui_i, ui_p, res, len);
    if (ext) {                         /* build 34: wait override, gauge sync, beep (an error only for what is not available) */
        char b[32];
        snprintf(b, sizeof b, "%d", ov);
        sgwait_ov_cmd(b, res, len);
        snprintf(b, sizeof b, "%d %d %d", gs_on, gs_au, gs_off);
        sgtilt_gsync_cmd(b, res, len);
        snprintf(b, sizeof b, "%d", beep);
        sgtilt_beep_cmd(b, res, len);
    }
    if (ext2) {                        /* build 34: slow layers, job log, then the fix off (refused while a stage angle is live) */
        sgtilt_slowen_cmd(sen ? "1" : "0", res, len);
        joblog_set(jl);
    }
    if (ext3) {                        /* Dynamic lift (independent of ext2 in v2) */
        char b[48];
        if (dl_as >= 0)
            snprintf(b, sizeof b, "%d %d %d", dlv[0], dlv[1], dl_as);
        else
            snprintf(b, sizeof b, "%d %d %d %d %d", dlv[0], dlv[1], dlv[2], dlv[3], dlv[4]);
        sgtilt_dl_cmd(b, res, len);
        if (dl_suc >= 0) {
            snprintf(b, sizeof b, "suction %d", dl_suc);
            sgtilt_dl_cmd(b, res, len);
        }
    }
    if (has_fan) {                     /* Smart UV Fan */
        char b[96], tmpres[96];
        snprintf(b, sizeof b, "set %d %d %d %d %d %d %d",
                 fanv[0], fanv[1], fanv[2], fanv[3], fanv[4], fanv[5], fanv[6]);
        sgfan_cmd(b, tmpres, sizeof tmpres);
    }
    if (has_peel) {                    /* Dynamic Tilt */
        char b[96], tmpres[96];
        if (peel_snap >= 0)
            snprintf(b, sizeof b, "set %d %d %d %.1f %.1f %d %d",
                     (int)peelv[0], (int)peelv[1], (int)peelv[3],
                     peelv[4], peelv[5], (int)peelv[7], peel_snap);
        else
            snprintf(b, sizeof b, "set %d %d %d %d %.1f %.1f %.1f %d",
                     (int)peelv[0], (int)peelv[1], (int)peelv[2], (int)peelv[3],
                     peelv[4], peelv[5], peelv[6], (int)peelv[7]);
        sgtilt_peel_cmd(b, tmpres, sizeof tmpres);
    }
    if (ext7) {                        /* Variant B early layers (WAITEARLY) */
        char b[64], tmpres[96];
        snprintf(b, sizeof b, "%d %.2f %.1f %.1f", en, egrad, emin, emax);
        sgwait_early_cmd(b, tmpres, sizeof tmpres);
    } else if (ext6) {                 /* legacy WAIT2 snapshot migration */
        char b[64], tmpres[96];
        int leg_n = ng > 0 ? ng : min2n;
        snprintf(b, sizeof b, "%d %.2f %.1f %.1f", leg_n, ng > 0 ? g : grad2, min2n > 0 ? m : min2, 20.0);
        sgwait_early_cmd(b, tmpres, sizeof tmpres);
    }
    if (has_tauto) {                   /* Full Auto Tilt Control */
        char b[32], tmpres[96];
        snprintf(b, sizeof b, "%d %d %d", tautov[0], tautov[1], tautov[2]);
        sgtilt_auto_cmd(b, tmpres, sizeof tmpres);
        if (strncmp(tmpres, "error:", 6) == 0) {
            snprintf(res, len, "%s", tmpres);
            return;
        }
    }
    if (has_man) {                     /* Manual v2 advanced settings */
        char b[64], tmpres[96];
        snprintf(b, sizeof b, "%d %d %d %d %d %d %d %d %d %d %d %d",
                 manv[0], manv[1], manv[2], manv[3], manv[4], manv[5],
                 manv[6], manv[7], manv[8], manv[9], manv[10], manv[11]);
        sgtilt_man_cmd(b, tmpres, sizeof tmpres);
    }
    if (ext8)
        sgvat_set_cfg(vat_on, vat_det, vat_beep);
}

/* wait thread -> sgweb.c: a new zero from the tare in the wait (1 = take it) */
static int sgwait_take_tare(double *raw, int *layer)
{
    int r;
    pthread_mutex_lock(&wlock);
    r = wstat.tare_pending;
    *raw = wstat.tare_raw;
    *layer = wstat.tare_layer;
    wstat.tare_pending = 0;
    pthread_mutex_unlock(&wlock);
    return r;
}

static int sgwait_wt(void)
{
    return w_ok && wset.wt;
}

static double sgwait_last_squish_g(void)
{
    double v;
    pthread_mutex_lock(&wlock);
    v = w_last_squish_g;
    pthread_mutex_unlock(&wlock);
    return v;
}

static int sgwait_wh_get(void)
{
    int v;
    pthread_mutex_lock(&wlock);
    v = wset.wh;
    pthread_mutex_unlock(&wlock);
    return v;
}

static uint64_t read_u64(uintptr_t a)  /* the app writes it as two words: read until stable */
{
    uint64_t v, w;
    do {
        v = HW(a) | (uint64_t)HW(a + 4) << 32;
        w = HW(a) | (uint64_t)HW(a + 4) << 32;
    } while (v != w);
    return v;
}

/* the app's heap ranges ([heap] lines of /proc/self/maps) */
static int heap_ranges(uintptr_t lo[], uintptr_t hi[], int max)
{
    char buf[4096], *l, *e;
    int n = 0, len = read_small("/proc/self/maps", buf, sizeof buf);
    for (l = buf; len > 0 && n < max && (e = strchr(l, '\n')); l = e + 1) {
        uintptr_t a = 0, b = 0;
        const char *p = l;
        *e = 0;
        if (!strstr(l, "[heap]"))
            continue;
        for (; *p && *p != '-'; p++)
            a = a * 16 + (uintptr_t)(*p <= '9' ? *p - '0' : (*p | 0x20) - 'a' + 10);
        for (p++; *p && *p != ' '; p++)
            b = b * 16 + (uintptr_t)(*p <= '9' ? *p - '0' : (*p | 0x20) - 'a' + 10);
        if (a && b > a) {
            lo[n] = a;
            hi[n++] = b;
        }
    }
    return n;
}

/* the print file's bottom layer count: every CTB settings block on the heap that matches the
 * app's own header (resolution, layer count, height); all matches must agree. 1 = found */
static int find_bottom(uintptr_t P, int *count)
{
    uintptr_t lo[4], hi[4], H = HW(P + W_HDR);
    int n, found = -1;
    if (!H || (H & 3))
        return 0;
    n = heap_ranges(lo, hi, 4);
    if (!n || H < lo[0])
        return 0;
    for (int r = 0; r < n; r++)
        for (uintptr_t c = lo[r]; c + 0x44 <= hi[r]; c += 4) {
            int b;
            if (HW(c) != 0xcafebabeu || HW(c + 4) != 0 || HW(c + 0x38) != HW(H + 0x1004) ||
                HW(c + 0x3c) != HW(H + 0x1008) || HW(c + 0x40) != HW(H + 0x1010) ||
                HW(c + 0x20) != HW(H + 0x1028))
                continue;
            b = HI(c + 0x34);
            if (b < 0 || b > 1000 || (found >= 0 && b != found))
                return 0;
            found = b;
        }
    if (found < 0)
        return 0;
    *count = found;
    return 1;
}

static int heater_on(void)
{
    if (h_heat && HW(H_DEV + 0x114) == 0) {
        HW(H_DEV + 0x114) = 2;         /* = set_heater_state(2), the app's print pulse */
        return 1;
    }
    return 0;
}

/* THERMOSTAT of a heated wait (during the wait test the vat kept rising above the target): Rev B mode 2 has its own
 * hysteresis (docs/tank_heating.txt), so a pulse request does not guarantee output. While a wait is heated we hold the "heating during print" target (live +0x198):
 * the heater goes OFF (mode 0) at TARGET - 0.5 C; for the next 30 s it stays off (the heat still flowing in lifts the vat by about 0.9 C after the
 * switch-off); after that it goes ON again (mode 2) as soon as the vat is at or below TARGET - 1.0 C. Called at 20 Hz while the wait is heated;
 * *off_t = the time (us) WE switched it off, 0 = we did not. A stop of the wait (heater_off / wt_heater_off) still sets mode 0 only if it is 2. */
#define W_GOV_OFF_BELOW 0.5          /* off at target - this */
#define W_GOV_ON_BELOW  1.0          /* on again at target - this or lower ... */
#define W_GOV_HOLD_US   30000000ull  /* ... but not before this long after the switch-off */
/* PRE-HEAT during a heated wait (wait test with the dashboard Pre-heat on: the app's own pre-heat thermostat (mode 3, its target = pre-heat
 * target live +0x1a0, band +/- I7 R / T) kept cycling the heater through the waits, the vat rose to 42.2 C with a 40 C target and the gauge drifted 1-2 g per
 * 30 s, so the settle rule never passed). A wait that starts while the heater mode is 3 is governed like a pulse wait: gov_mode = 3, the same thermostat
 * (off at the pre-heat target - 0.5, 30 s hold, back to mode 3 at - 1.0, where the app's own thermostat takes over again), and at the end of the wait
 * heat_release puts mode 3 back. gov_mode is 2 for the print's pulse. */
static int gov_mode = 2;
static void heat_govern(uint64_t *off_t)
{
    double c;
    int tgt = h_heat ? HI(H_MACH + (gov_mode == 3 ? SG_MACH_TANK_PRE : SG_MACH_TANK_PRINT)) : 0;
    if (!h_heat || tgt < 20 || tgt > 60 || !sgheat_temp(&c))
        return;
    if (!*off_t && c >= (double)tgt - W_GOV_OFF_BELOW && (int)HW(H_DEV + 0x114) == gov_mode) {
        HW(H_DEV + 0x114) = 0;
        *off_t = now_us();
    } else if (*off_t && now_us() - *off_t >= W_GOV_HOLD_US && c <= (double)tgt - W_GOV_ON_BELOW && HW(H_DEV + 0x114) == 0) {
        HW(H_DEV + 0x114) = (unsigned)gov_mode;
        *off_t = 0;
    }
}

/* the end of a governed wait: the pre-heat the thermostat switched off goes back on (the app's own pre-heat control continues); the print pulse just ends */
static void heat_release(void)
{
    if (gov_mode == 3 && h_heat && HW(H_DEV + 0x114) == 0 && HB(H_UI + 0x15))
        HW(H_DEV + 0x114) = 3;
    gov_mode = 2;
}

/* Used by Wait Times Testing (sgwtest.c) when starting a heated test wait */
static int heat_start(uint64_t *off_t)
{
    double c;
    int tgt;
    *off_t = 0;
    gov_mode = 2;
    if (!h_heat)
        return 0;
    tgt = HI(H_MACH + SG_MACH_TANK_PRINT);
    if (HW(H_DEV + 0x114) == 3 && HB(H_UI + 0x15)) {      /* the app's pre-heat is on: the thermostat takes it over for this wait */
        gov_mode = 3;
        return 1;
    }
    if (HW(H_DEV + 0x114) == 0 && tgt >= 20 && tgt <= 60 && sgheat_temp(&c) && c > (double)tgt - W_GOV_ON_BELOW) {
        *off_t = now_us() - W_GOV_HOLD_US - 1;
        return 1;
    }
    return heater_on();
}

static struct pheat_ctl pheat = { .last_layer = -1, .seen_layer = -1 };
static struct wup_ctl wup;
static struct vboost_ctl vboost = { .last_layer = -1 };

static void print_heat_off(void)
{
    if (pheat.ours && h_heat && !SG_READONLY && HW(H_DEV + 0x114) == 2)
        HW(H_DEV + 0x114) = 0;
    sg_print_range(0);
    sg_tprint_restore();
    wup_reset(&wup);
    vboost_reset(&vboost);
    pheat_reset(&pheat);
    pthread_mutex_lock(&zlim_lock);
    h_vboost_c = 0;
    h_vboost_eff_t = 0;
    h_vboost_reset_req = 0;
    pthread_mutex_unlock(&zlim_lock);
    pthread_mutex_lock(&wlock);
    wstat.heating = 0;
    wstat.heat_target = 0;
    wstat.heat_decision = NULL;
    pthread_mutex_unlock(&wlock);
}

static int print_heat_block_uv(uint64_t now_ms, double el)
{
    int was_on = pheat_block_uv(&pheat, now_ms) || wc.heating;
    if (h_heat && !SG_READONLY && HW(H_DEV + 0x114) == 2)
        HW(H_DEV + 0x114) = 0;
    sg_print_range(0);
    if (wc.heating) {
        wc.heating = 0;
        wc.off_ms = el;
    }
    return was_on;
}

static void print_heat_step(uintptr_t P, uint64_t now_ms)
{
    struct pheat_in in;
    struct wup_in win;
    enum pheat_act act;
    enum wup_act wact;
    uint8_t ph, hp;
    if (!h_heat || SG_READONLY)
        return;
    memset(&win, 0, sizeof win);
    win.now_ms = now_ms;
    win.p_valid = (P != 0 && !(P & 3));
    hp = HB(H_UI + 0x14);
    win.enabled = (hp && HW(H_DEV) && HB(H_DEV + 0x118));
    win.in_warmup = (HW(H_DEV + 0x114) == 1u);
    win.temp_ok = sgheat_temp(&win.temp_c);
    win.target_c = sg_tprint_real();
    win.once_lim_min = (int)HI(H_MACH + SG_MACH_TANK_ONCE);
    wact = wup_step(&wup, &win);
    if (wact == WUP_ACT_RELEASE) {
        char amsg[112], araw[96];
        sg_tprint_spoof(0);
        if (wup.alert_why == WUP_WHY_NOHEAT) {
            snprintf(amsg, sizeof amsg,
                     "Vat heater did not warm resin (%.1f C after 8 min) — print started; check vat heater",
                     wup.alert_temp_c);
            snprintf(araw, sizeof araw, "wup_noheat %.1f C (target %d C)", wup.alert_temp_c, wup.alert_target_c);
        } else if (wup.alert_why == WUP_WHY_TIMEOUT) {
            snprintf(amsg, sizeof amsg,
                     "Warm-up reached pre-timeout limit (%.1f C vs %d C target) — print started automatically",
                     wup.alert_temp_c, wup.alert_target_c);
            snprintf(araw, sizeof araw, "wup_timeout %.1f C (target %d C)", wup.alert_temp_c, wup.alert_target_c);
        } else {
            snprintf(amsg, sizeof amsg,
                     "Vat reached thermal ceiling (%.1f C vs %d C target) — print started automatically",
                     wup.alert_temp_c, wup.alert_target_c);
            snprintf(araw, sizeof araw, "wup_plateau %.1f C (target %d C)", wup.alert_temp_c, wup.alert_target_c);
        }
        wup.alert_why = WUP_WHY_NONE;
        alert_add(9, "heat", amsg, araw);
    } else if (wact == WUP_ACT_RESTORE) {
        sg_tprint_restore();
    }
    memset(&in, 0, sizeof in);
    in.now_ms = now_ms;
    in.now_us = now_us();
    in.p_valid = win.p_valid;
    in.enabled = win.enabled;
    in.last_or_done = (lg_last_layer || lg_print_done);
    in.log_paused_or_idle = (lg_print_paused || lg_print_idle);
    ph = s_phase_code;
    in.pre_print_phase = (ph == 7 || ph == 8 || ph == 9 || ph == 10 || ph == 11);
    in.peel_phase = (ph == 1);
    in.peel_speed_ds = in.peel_phase ? sgtilt_peel_speed_ds() : 0.0;
    if (sgcpl_z_motion_active()) {
        in.peel_phase = 1;
        in.peel_speed_ds = 0.0;
    }
    in.hw_mode = HW(H_DEV + 0x114);
    if (in.p_valid) {
        in.exposing = (HB(P + W_EXPO) != 0);
        if (in.enabled && !in.exposing && e_uv_sig_ok())
            in.uv_pwm_on = (((int (*)(int))(uintptr_t)SG_DSP_PWM_GET)(SG_PWM_UV_CH) > 0);
        in.layer = HI(P + W_LAYER);
        in.wait_t0 = read_u64(P + W_START);
    }
    in.wait_active = wc.active;
    in.wait_settled = wc.settled;
    in.wait_el_ms = (wc.active && now_ms > wc.t0) ? (double)(now_ms - wc.t0) : 0.0;
    in.wait_max_ms = wc.max_ms;
    in.temp_ok = win.temp_ok;
    in.temp_c = win.temp_c;
    in.max_c = (int)HI(H_MACH + SG_MACH_TANK_MAX);
    {
        struct vboost_in vbin;
        int vb_en, vb_rst, base_t = sg_tprint_real(), add_c = 0;
        memset(&vbin, 0, sizeof vbin);
        pthread_mutex_lock(&zlim_lock);
        vb_en = h_vboost;
        vb_rst = h_vboost_reset_req;
        h_vboost_reset_req = 0;
        pthread_mutex_unlock(&zlim_lock);
        if (vb_rst)
            vboost_reset(&vboost);
        vbin.now_ms = now_ms;
        vbin.enabled = vb_en;
        vbin.heat_armed = (in.enabled && pheat.armed && !in.last_or_done && !in.log_paused_or_idle && !in.pre_print_phase);
        vbin.p_valid = in.p_valid;
        vbin.temp_ok = in.temp_ok;
        vbin.temp_c = in.temp_c;
        vbin.base_target_c = base_t;
        vbin.max_c = in.max_c;
        vbin.layer = in.layer;
        sgtilt_visc_info(&vbin.visc_idx, &vbin.visc_n, &vbin.visc_cls, &vbin.visc_thick_run);
        add_c = vboost_step(&vboost, &vbin);
        in.target_c = base_t + add_c;
        pthread_mutex_lock(&zlim_lock);
        h_vboost_c = add_c;
        h_vboost_eff_t = in.target_c;
        pthread_mutex_unlock(&zlim_lock);
        if (vboost.stepped) {
            char amsg[112], araw[80];
            snprintf(amsg, sizeof amsg,
                     "Viscosity Auto-Heat Boost: raised target to %d C (+%d C, resin %.2fx)",
                     vboost.alert_eff_c, add_c, vboost.alert_visc);
            snprintf(araw, sizeof araw, "vboost +%d C -> %d C (visc %.2fx)",
                     add_c, vboost.alert_eff_c, vboost.alert_visc);
            alert_add(9, "heat", amsg, araw);
        }
    }
    act = pheat_step(&pheat, &in);
    if (act == PHEAT_ACT_OFF) {
        if (HW(H_DEV + 0x114) == 2)
            HW(H_DEV + 0x114) = 0;
        if (wc.active)
            wc.heating = 0;
    }
    sg_print_range(act == PHEAT_ACT_ON);
    if (act == PHEAT_ACT_ON) {
        if (HW(H_DEV + 0x114) == 0)
            HW(H_DEV + 0x114) = 2;
        if (wc.active) {
            wc.heating = 1;
            wc.heat = 1;
        }
    }
    if (pheat.runaway_alert) {
        pheat.runaway_alert = 0;
        alert_add(8, "heat",
                  "Vat heater stopped: temperature did not rise — check vat sensor",
                  "pheat thermal runaway guard");
    }
    pthread_mutex_lock(&wlock);
    wstat.heating = pheat.ours;
    wstat.heat_target = in.target_c;
    wstat.heat_decision = !hp ? "disabled" :
                          !win.enabled ? "not_ready" : pheat.decision;
    pthread_mutex_unlock(&wlock);
}

static double wait_sqrt(double x)
{
    double r;
    if (x <= 0.0)
        return 0.0;
    r = x > 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 14; i++)
        r = 0.5 * (r + x / r);
    return r;
}

/* Effective instability rate (g/s) over the last win s inside the wait:
 * combines linear OLS drift |slope| with a 3-subwindow drift+curvature check (splits [0, win] into thirds A, B, C
 * so white noise averages down as 1/sqrt(N) while a squeeze-peak apex or wave is still caught sharply).
 * Falls back to trimmed RMS residual (dropping the single largest outlier for n >= 6) when a third has < 2 samples.
 * Returns -1 when fewer than max(3, 3*win) readings or elapsed time has not reached win. */
static double settle_grad(double win, double *mean_raw, uint64_t *change_us)
{
    uint64_t now = now_us(), from, win_us;
    double st = 0, sv = 0, stt = 0, stv = 0, svv = 0, sr = 0;
    double sa = 0, sb = 0, sc = 0;
    double k = w_k < 0 ? -w_k : w_k, raw0 = 0;
    double dt2, dtv, dv2, slope, slope_abs, mean_t, mean_v, intercept, max_r2 = 0, sum_r2 = 0, resid2, rate;
    double t1 = win / 3.0, t2 = (2.0 * win) / 3.0;
    int n = 0, na = 0, nb = 0, nc = 0, need = (int)(3.0 * win);
    if (need < 3)
        need = 3;
    if (win <= 0.1 || k <= 0.0)
        return -1;
    win_us = (uint64_t)(win * 1e6);
    if (now < win_us || now <= wc.us0 + win_us)
        return -1;
    from = now - win_us;
    int changes = 0;
    *change_us = 0;
    pthread_mutex_lock(&glock);
    for (unsigned i = 0; i < HIST && i < hpos; i++) {
        unsigned j = (hpos - 1 - i) % HIST;
        double t, v;
        if (hist[j].ts < from)
            break;
        if (hist[j].uniq && changes++ == 0)
            *change_us = hist[j].ts;
        if (n == 0)
            raw0 = (double)hist[j].raw;
        t = (double)(hist[j].ts - from) / 1e6;
        v = ((double)hist[j].raw - raw0) / k; /* shift by raw0 to eliminate floating-point cancellation */
        st += t;
        sv += v;
        stt += t * t;
        stv += t * v;
        svv += v * v;
        sr += (double)hist[j].raw;
        if (t < t1) { sa += v; na++; }
        else if (t < t2) { sb += v; nb++; }
        else { sc += v; nc++; }
        n++;
    }
    if (n >= need && changes >= 2 && now >= *change_us && now - *change_us <= wc.change_timeout_us) {
        dt2 = stt - (st * st) / (double)n;
        if (dt2 > 1e-9) {
            dtv = stv - (st * sv) / (double)n;
            dv2 = svv - (sv * sv) / (double)n;
            slope = dtv / dt2;
            slope_abs = slope < 0.0 ? -slope : slope;
            if (na >= 2 && nb >= 2 && nc >= 2) {
                double ma = sa / (double)na, mb = sb / (double)nb, mc = sc / (double)nc;
                double d_ca = mc - ma;
                double d_curv = mb - 0.5 * (ma + mc);
                double drift3 = (d_ca < 0.0 ? -d_ca : d_ca) / ((2.0 * win) / 3.0);
                double curv3 = (2.25 * (d_curv < 0.0 ? -d_curv : d_curv)) / win; /* 9/4 * (4/9 H) = 1.0 * H for a parabolic apex */
                pthread_mutex_unlock(&glock);
                *mean_raw = sr / (double)n;
                rate = slope_abs;
                if (drift3 > rate) rate = drift3;
                if (curv3 > rate) rate = curv3;
                return rate;
            }
            if (n >= 6) {
                mean_t = st / (double)n;
                mean_v = sv / (double)n;
                intercept = mean_v - slope * mean_t;
                for (int i = 0; i < n; i++) {
                    unsigned j = (hpos - 1 - (unsigned)i) % HIST;
                    double t = (double)(hist[j].ts - from) / 1e6;
                    double v = ((double)hist[j].raw - raw0) / k;
                    double r = v - (intercept + slope * t);
                    double r2 = r * r;
                    sum_r2 += r2;
                    if (r2 > max_r2)
                        max_r2 = r2;
                }
                resid2 = (sum_r2 - max_r2) / (double)(n - 1);
            } else {
                resid2 = (dv2 - slope * dtv) / (double)n;
            }
            pthread_mutex_unlock(&glock);
            *mean_raw = sr / (double)n;
            rate = (2.0 * wait_sqrt(resid2 > 0.0 ? resid2 : 0.0)) / win;
            return rate > slope_abs ? rate : slope_abs;
        }
    }
    pthread_mutex_unlock(&glock);
    return -1;
}

/* the MEASURED difference in g between the mean of the last win s and the mean of the win s before (the number the wait test logs as diff_g); -1 = the two windows
 * do not fit into the wait yet or hold too few readings. Display only: the rule above still uses the slope of the last window. */
static double settle_diff(double win)
{
    uint64_t now = now_us(), win_us, b1, b0;
    double s1 = 0, s0 = 0, k = w_k < 0 ? -w_k : w_k, d;
    int n1 = 0, n0 = 0, need = (int)(3.0 * win);
    if (win <= 0.1 || k <= 0)
        return -1;
    win_us = (uint64_t)(win * 1e6);
    if (now < 2u * win_us)
        return -1;
    b1 = now - win_us;
    b0 = now - 2u * win_us;
    if (b0 < wc.us0)
        return -1;
    pthread_mutex_lock(&glock);
    for (unsigned i = 0; i < HIST && i < hpos; i++) {
        unsigned j = (hpos - 1 - i) % HIST;
        if (hist[j].ts < b0)
            break;
        if (hist[j].ts >= b1) { s1 += hist[j].raw; n1++; }
        else { s0 += hist[j].raw; n0++; }
    }
    pthread_mutex_unlock(&glock);
    if (n1 < (need > 3 ? need : 3) || n0 < (need > 3 ? need : 3))
        return -1;
    d = (s1 / n1 - s0 / n0) / k;
    return d < 0 ? -d : d;
}

static void sgtilt_note_wait_start(uint64_t t0_ms);

static void begin_wait(uintptr_t P, uint64_t t0, uint64_t now_ms)
{
    int layer = HI(P + W_LAYER);
    int dw, db, bot_known;
    double min_s, maxw_s;
    struct lp_geom lg;
    /* a new job: the layer went down, or no wait for 10 min -> fresh statistics */
    if (layer < w_last_layer - 1 || !w_last_end || now_ms - w_last_end > 600000) {
        pthread_mutex_lock(&wlock);
        wstat.n = wstat.ntot = wstat.ns = wstat.nm = wstat.nh = wstat.nlast = 0;
        wstat.saved = 0;
        wstat.nfloor = -1;
        w_prev_s = -1;
        w_ema_s = -1;
        w_prev_cm2 = -1;
        w_prev_max_isl = -1;
        w_last_squish_g = 0.0;
        w_last_squish_hold_g = -1.0;
        w_last_used_s = 0.0;
        w_last_wait_max = 0;
        w_last_wait_peaks = 0;
        w_last_wait_nbins = 0;
        w_last_wave_valid = 0;
        w_last_squish_layer = -1;
        w_last_expo_ms = 0u;
        w_last_expo_layer = -1;
        w_bot_file = 0;
        pthread_mutex_unlock(&wlock);
    }
    pthread_mutex_lock(&wlock);
    bot_known = w_bot_file;
    pthread_mutex_unlock(&wlock);
    if (!bot_known) {                  /* until found: each wait tries again */
        int bot = W_BOTDEF, from_file = find_bottom(P, &bot);
        if (!from_file) {              /* .goo files have no CTB heap block; read directly from P */
            int b = HI(P + SG_PO_BOT);
            if (b >= 0 && b <= 1000) {
                bot = b;
                from_file = 1;
            }
        }
        pthread_mutex_lock(&wlock);
        w_bot = bot;
        w_bot_file = from_file;
        pthread_mutex_unlock(&wlock);
    }
    w_last_layer = layer;
    w_done_layer = layer;
    sgtilt_slow_wait(layer);           /* slow layers (8.20): before this layer's tilt moves */
    sgtilt_note_wait_start(t0);        /* layer time breakdown: close return timer */
    memset(&wc, 0, sizeof wc);
    wc.active = 1;
    wc.min_gw = -1.0;
    wc.t0 = t0;
    wc.us0 = now_us() - (now_ms > t0 ? (now_ms - t0) * 1000u : 0);
    wc.layer = layer;
    wc.change_timeout_us = sg_change_timeout_us(sg_gauge_hz());
    int rp_bot = sgexpo_rp_bot(P, layer);
    double ag = 0, aw = 0, am = 0, amx = 0;
    int auto_raft = 0;
    int auto_dw = sgtilt_auto_wait(wc.layer, &ag, &aw, &am, &amx, &auto_raft);
    int man_raft = 0, man_rate = 0, man_wauto = 0, man_area = 0, use_man_raft = 0;
    if (!auto_dw)
        use_man_raft = sgtilt_man_wait(wc.layer, &man_raft, &man_rate, &man_wauto, &man_area);
    int ghz = sg_gauge_hz();
    pthread_mutex_lock(&wlock);
    wc.bottom = wc.layer < (rp_bot > 0 ? rp_bot : w_bot);
    dw = auto_dw ? 1 : wset.dw;
    db = auto_dw ? 1 : wset.db;
    wc.early = auto_dw ? auto_raft : (use_man_raft ? man_raft : wait_is_early(wc.layer));
    wc.rate_mode = auto_dw ? 0 : man_rate;
    wc.win_auto = auto_dw ? 0 : man_wauto;
    wc.area_scale = auto_dw ? 0 : man_area;
    wc.wt = wset.wt;
    wc.win_s = auto_dw ? aw : (man_wauto ? ((ghz > 0 && ghz < 15) ? 1.0 : 0.5) : wait_win_for(wc.layer));
    if (!auto_dw && ghz > 0 && ghz < 15 && wc.win_s < 1.0)
        wc.win_s = 1.0;
    wc.grad_g = auto_dw ? ag : wait_grad_for(wc.layer);
    wc.min_s = min_s = auto_dw ? am : wait_min_for(wc.layer);
    maxw_s = auto_dw ? amx : wait_max_for(wc.layer);
    pthread_mutex_unlock(&wlock);
    if ((sgla_geom_for_layer(wc.layer, &lg) || sglayer_geom(&lg)) && lg.cm2 > 0.05) {
        wc.cm2 = lg.cm2;
        wc.max_isl = lg.max_isl_cm2;
        if (!auto_dw && wc.area_scale) {
            double add = 0.0;
            if (wc.early) {
                if (lg.cm2 > 10.0) {
                    add = (lg.cm2 - 10.0) * 0.10;
                    if (add > 6.0) add = 6.0;
                }
            } else if (lg.cm2 > 3.0) {
                add = (lg.cm2 - 3.0) * 0.20;
                if (add > 3.0) add = 3.0;
            }
            wc.grad_g += wc.rate_mode ? add : (add * wc.win_s);
        }
        if (!wc.bottom) {
            if (lg.max_isl_cm2 > 0.0) {
                /* Squeeze-flow settling scales with single-island radius (R^4):
                 * ignore pure support forests (max_isl < 2 cm^2), trigger on real solid-island jumps. */
                int isl_jump = (w_prev_max_isl > 0.0 && lg.max_isl_cm2 >= 8.0 &&
                                lg.max_isl_cm2 >= w_prev_max_isl * 2.5 &&
                                (lg.max_isl_cm2 - w_prev_max_isl) >= 6.0);
                int tot_jump = (w_prev_cm2 > 0.0 && lg.cm2 >= 15.0 && lg.cm2 >= w_prev_cm2 * 2.5 &&
                                (lg.cm2 - w_prev_cm2) >= 10.0 && lg.max_isl_cm2 >= 4.0);
                if (isl_jump || tot_jump)
                    wc.area_jump = 1;
            } else if (w_prev_cm2 > 0.0 && lg.cm2 >= 15.0 && lg.cm2 >= w_prev_cm2 * 2.5 && (lg.cm2 - w_prev_cm2) >= 10.0) {
                wc.area_jump = 1;      /* legacy fallback when island metrics unavailable */
            }
            if ((lg.max_cav_cm2 >= 0.5 || lg.tot_cav_cm2 >= 0.8) && sgtilt_suction_protect_active())
                wc.suction_guard = 1;
            else if (sgtilt_suction_protect_active()) {
                unsigned la_fl = 0u;
                if (sgla_window_for_layer(wc.layer, &la_fl, NULL) && (la_fl & 8u)) /* SGLA_F_CAV_PERSIST */
                    wc.suction_guard = 1;
            }
        }
    }
    int off = 0;
    wc.orig = HF(P + W_WAIT);
    wc.extra = HF(P + W_EXTRA);
    if (w_pre.active && w_pre.layer == layer && wc.orig == w_pre.written) {
        wc.orig = w_pre.orig;          /* recover true slicer value from pre-arm */
        wc.written = w_pre.written;
        wc.wrote = 1;
    }
    w_pre.active = 0;
    wc.max_ms = (double)wc.orig + wc.extra;
    /* sanity: a plausible wait (< 1 h) and the layer the app log shows */
    if (!(wc.orig >= 0 && wc.orig < 3.6e6f && wc.extra >= 0 && wc.extra < 3.6e6f) ||
        (s_active && s_layer >= 0 && (wc.layer < s_layer - 1 || wc.layer > s_layer + 1)))
        off = 1, wc.max_ms = 0;                    /* hands off this wait */
    wc.slicer_ms = (double)wc.orig + wc.extra;
    if (!off && wov.on && dw && (!wc.bottom || db)) {
        double ceil_ms = (valid_maxw(maxw_s) ? maxw_s : WOV_CEIL_DEF) * 1000.0;
        float v = (float)(ceil_ms > wc.extra ? ceil_ms - wc.extra : 0.0);
        if (!SG_READONLY && !sgcpl_is_active()) {
            HF(P + W_WAIT) = v; /* Dynamic Wait takes full control over slicer & resin-profile wait */
            wc.written = v;     /* finish_wait puts the slicer value back */
            wc.wrote = 1;
        }
        wc.max_ms = ceil_ms;
        wc.ovd = 1;
    } else if (!off) {
        double rp_w = sgexpo_rp_wait_ms(P, layer, wc.bottom);
        if (rp_w > 0) {
            float v = (float)(rp_w - wc.extra);
            if (v < 0)
                v = 0;
            if (!SG_READONLY && !sgcpl_is_active()) {
                HF(P + W_WAIT) = v; /* resin profile fixed wait when Dynamic Wait is off */
                wc.written = v;
                wc.wrote = 1;
            }
            wc.max_ms = rp_w;
            wc.slicer_ms = rp_w;
            wc.rp = 1;
        } else if (wc.wrote) {
            if (!SG_READONLY) HF(P + W_WAIT) = wc.orig; /* pre-arm no longer wanted (e.g. DW turned off) */
            wc.wrote = 0;
        }
    } else if (wc.wrote) {
        if (!SG_READONLY) HF(P + W_WAIT) = wc.orig;
        wc.wrote = 0;
    }
    wc.handsoff = off;
    wc.dyn = !off && dw && (!wc.bottom || db) && wc.max_ms > min_s * 1000;
    wc.fixed = !wc.dyn;                /* the app's own wait (or resin profile fixed wait) runs to its end */
    if (pheat.ours) {
        double prev_s;
        pthread_mutex_lock(&wlock);
        prev_s = w_prev_s;
        pthread_mutex_unlock(&wlock);
        if (wc.max_ms <= PHEAT_SHORT_WAIT_MS ||
            (wc.dyn && !wc.area_jump && prev_s >= 0.0 && prev_s < PHEAT_SHORT_WAIT_MS / 1000.0)) {
            print_heat_block_uv(now_ms, 0.0);
        } else {
            wc.heating = 1;
            wc.heat = 1;
        }
    }
    if (pheat.layer_heated)
        wc.heat = 1;
    pthread_mutex_lock(&wlock);
    wstat.active = 1;
    wstat.settled = 0;
    wstat.layer = wc.layer;
    wstat.bottom = wc.bottom;
    wstat.fixed = wc.fixed;
    wstat.heating = pheat.ours || wc.heating;
    wstat.rpw = wc.rp;
    wstat.el = 0;
    wstat.max = wc.max_ms / 1000.0;    /* actual ceiling in force (Resin Profile wait, explicit Max wait, or slicer wait) */
    wstat.tgt_g = wc.grad_g;
    wstat.tgt_w = wc.win_s;
    wstat.rate_mode = wc.rate_mode;
    wstat.grad = -1;
    wstat.diff = -1;
    pthread_mutex_unlock(&wlock);
}

static void step_wait(uintptr_t P, uint64_t now_ms)
{
    double el = now_ms > wc.t0 ? (double)(now_ms - wc.t0) : 0, g = -1, mean = 0;
    double win_eff = wc.win_s, grad_eff = wc.grad_g, min_eff = wc.min_s;
    int wt_on = wc.wt, is_early = wc.early, watch;
    watch = wc.dyn || (wt_on && !wc.handsoff);  /* the settle test is needed */
    if (wc.area_jump || wc.suction_guard) {
        double boost = win_eff + (wc.suction_guard ? 1.5 : 1.0);
        if (boost < 2.5)
            boost = 2.5;
        if (boost > wc.max_ms / 1000.0 - 0.5)
            boost = wc.max_ms / 1000.0 - 0.5;
        if (boost > min_eff)
            min_eff = boost;           /* wide base after supports or confirmed suction cup: guard settle */
    } else if (!wc.bottom && !is_early && min_eff > win_eff) {
        struct lp_geom lg;
        if ((sgla_geom_for_layer(wc.layer, &lg) || sglayer_geom(&lg)) && lg.cm2 > 0.05) {
            int thin_supports = (lg.max_isl_cm2 > 0.0)
                ? (lg.max_isl_cm2 < 1.0 && lg.cm2 < 25.0)
                : (lg.cm2 < 12.0 && lg.chord_mm > 0.0 && lg.mono < 0.15);
            if (thin_supports)
                min_eff = win_eff;     /* thin support islands have near-zero squish: settle as soon as window confirms */
        }
    }
    if (watch && !wc.settled) {
        double dm = settle_diff(win_eff);
        pthread_mutex_lock(&wlock);
        wstat.diff = dm;
        pthread_mutex_unlock(&wlock);
    }
    if (el <= 3200.0 && w_k != 0.0) {
        int pos_dir = w_k >= 0.0 ? 1 : -1;
        /* Start 250 ms before wait entry so 20 Hz polling never misses the retract hydraulic apex */
        uint64_t sq_from = wc.us0 > 250000u ? wc.us0 - 250000u : 0u;
        pthread_mutex_lock(&glock);
        if (el <= 1200.0) {
            for (unsigned i = 0; i < HIST && i < hpos; i++) {
                unsigned j = (hpos - 1 - i) % HIST;
                double r;
                if (hist[j].ts < sq_from)
                    break;
                r = (double)hist[j].raw;
                if (!wc.have_sq_raw || (pos_dir > 0 ? r > wc.sq_max_raw : r < wc.sq_max_raw)) {
                    wc.sq_max_raw = r;
                    wc.sq_peak_us = hist[j].ts;
                    wc.have_sq_raw = 1;
                    wc.have_sq_hold = 0;
                }
            }
        }
        /* Measure sustained hydraulic squish +450..750 ms AFTER the peak: filters out the brief
         * <250 ms bare-plate return splash at low Z while staying independent of min_wait / Dynamic Wait. */
        if (wc.have_sq_raw) {
            uint64_t h_lo = wc.sq_peak_us + 450000u;
            uint64_t h_hi = wc.sq_peak_us + 750000u;
            double h_sum = 0.0;
            int h_n = 0;
            for (unsigned i = 0; i < HIST && i < hpos; i++) {
                unsigned j = (hpos - 1 - i) % HIST;
                if (hist[j].ts < h_lo)
                    break;
                if (hist[j].ts <= h_hi) {
                    h_sum += (double)hist[j].raw;
                    h_n++;
                }
            }
            if (h_n > 0 && now_us() >= h_hi) {
                wc.sq_hold_raw = h_sum / (double)h_n;
                wc.have_sq_hold = 1;
            }
        }
        pthread_mutex_unlock(&glock);
    }
    if (watch && !wc.settled && el >= win_eff * 1000) {
        uint64_t changed = 0;
        g = settle_grad(win_eff, &mean, &changed);
        if (g >= 0) {
            double gw = wc.rate_mode ? g : (g * win_eff);
            wc.settle_mean_raw = mean;
            wc.have_settle_raw = 1;
            if (wc.min_gw < 0.0 || gw < wc.min_gw)
                wc.min_gw = gw;
            if (gw < grad_eff && el >= min_eff * 1000) {   /* force change over the window (g) = rate * window */
                if (changed != wc.settle_sample_us) {
                    wc.settle_sample_us = changed;
                    wc.settle_hits++;
                }
                if (wc.settle_hits >= 2) {  /* two windows with distinct new conversions */
                    wc.settled = 1;
                    wc.settle_ms = el;
                    if (wt_on) {            /* tare in the wait: new zero at the settled level */
                        pthread_mutex_lock(&wlock);
                        wstat.tare_pending = 1;
                        wstat.tare_raw = mean;
                        wstat.tare_layer = wc.layer;
                        pthread_mutex_unlock(&wlock);
                    }
                    if (wc.dyn) {
                        int was_heating = print_heat_block_uv(now_ms, el);
                        wc.target_ms = el;
                        if (was_heating && wc.target_ms < wc.off_ms + PHEAT_REL_MS)
                            wc.target_ms = wc.off_ms + PHEAT_REL_MS;  /* UV >= 350 ms after heater off */
                    }
                }
            } else {
                wc.settle_hits = 0;
            }
        } else if (changed != wc.settle_sample_us || !changed ||
                   now_us() > changed + wc.change_timeout_us) {
            /* At 5 Hz the same sample can span several 20 Hz ticks. */
            wc.settle_hits = 0;
        }
    }
    if (wc.dyn && wc.settled && !wc.released && !sgcpl_is_active() && !sgefc_busy_wait() && !sglumen_busy_wait() && wc.target_ms < wc.max_ms) {
        float v = (float)(wc.target_ms - wc.extra);
        if (v < 0)
            v = 0;
        if (v < (wc.wrote ? wc.written : wc.orig)) {   /* shorter than what is in force (slicer, resin profile, or override) */
            if (!SG_READONLY) HF(P + W_WAIT) = v; /* aligned float store: the app's next pass sees it */
            wc.written = v;
            wc.wrote = 1;
        }
        wc.released = 1;
    }
    pthread_mutex_lock(&wlock);
    wstat.el = el / 1000;
    wstat.heating = pheat.ours || wc.heating;
    wstat.settled = wc.settled;
    if (g >= 0)
        wstat.grad = g;
    pthread_mutex_unlock(&wlock);
}

static void finish_wait(uintptr_t P, uint64_t now_ms)
{
    double used = now_ms > wc.t0 ? (now_ms - wc.t0) / 1000.0 : 0;
    int end = !wc.dyn ? 2 : wc.settled ? 0 : 1, heated = wc.heat || pheat.layer_heated;
    double base_ms = (wc.ovd && wc.slicer_ms > 0) ? wc.slicer_ms : wc.max_ms;
    double squish_g = 0.0, squish_hold_g = -1.0;
    int wait_peaks = 0, wnbins = 0, wave_changes = 0;
    int wbins[SGCURVE_WBINS];
    memset(wbins, 0, sizeof wbins);
    pheat.layer_heated = 0;
    if (pheat.ours || wc.heating)
        print_heat_block_uv(now_ms, used * 1000);
    if (wc.have_sq_raw && w_k != 0.0 && sg_hist_changing(wc.change_timeout_us)) {
        double base_raw = 0.0;
        int have_base = 0;
        if (wc.have_settle_raw) {
            base_raw = wc.settle_mean_raw;
            have_base = 1;
        } else if (sg_hist_mean(sg_gauge_hz() >= 20 ? 6 : 3, &base_raw)) {
            have_base = 1;
        }
        if (have_base) {
            double dg = (wc.sq_max_raw - base_raw) / w_k;
            if (dg > 0.0)
                squish_g = dg;
            if (wc.have_sq_hold) {
                double dh = (wc.sq_hold_raw - base_raw) / w_k;
                squish_hold_g = dh > 0.0 ? dh : 0.0;
            }
            {
                double wg[180];
                int wdt[180];
                int wn = 0;
                uint64_t t_lo = wc.us0 > (uint64_t)SGCURVE_WPRE_MS * 1000u
                              ? wc.us0 - (uint64_t)SGCURVE_WPRE_MS * 1000u : 0u;
                uint64_t t_hi = wc.us0 + (uint64_t)((used < 3.2 ? used : 3.2) * 1e6);
                pthread_mutex_lock(&glock);
                for (unsigned i = 0; i < HIST && i < hpos && wn < 180; i++) {
                    unsigned j = (hpos - 1 - i) % HIST;
                    if (hist[j].ts < t_lo)
                        break;
                    if (hist[j].ts < t_hi) {
                        if (hist[j].uniq)
                            wave_changes++;
                        wg[wn] = ((double)hist[j].raw - base_raw) / w_k;
                        wdt[wn] = (int)((hist[j].ts - t_lo) / 1000u);
                        wn++;
                    }
                }
                pthread_mutex_unlock(&glock);
                for (int l = 0, r = wn - 1; l < r; l++, r--) {
                    double tmp = wg[l];
                    int tdt = wdt[l];
                    wg[l] = wg[r];
                    wg[r] = tmp;
                    wdt[l] = wdt[r];
                    wdt[r] = tdt;
                }
                if (wave_changes >= 3) /* two peaks require at least a high, a low and another high */
                    wait_peaks = sgcurve_count_wait_peaks(wg, wn);
                sgcurve_bin_wait(wg, wdt, wn, (int)((t_hi - t_lo) / 1000u),
                                 wbins, &wnbins);
            }
        }
    }
    if (P && wc.wrote && HF(P + W_WAIT) == wc.written)
        if (!SG_READONLY) HF(P + W_WAIT) = wc.orig; /* the slicer value back for the rest of the app */
    if (wc.cm2 > 0.05)
        w_prev_cm2 = wc.cm2;
    if (wc.max_isl > 0.0)
        w_prev_max_isl = wc.max_isl;
    pthread_mutex_lock(&wlock);
    w_last_squish_g = squish_g;
    w_last_squish_hold_g = squish_hold_g;
    w_last_used_s = used;
    w_last_wait_max = (end == 1) ? 1 : 0;
    w_last_wait_peaks = wait_peaks;
    w_last_wait_nbins = wnbins;
    w_last_wave_valid = wave_changes >= 3 && wnbins > 0;
    if (wnbins > 0)
        memcpy(w_last_wait_bins, wbins, (size_t)wnbins * sizeof(int));
    w_last_squish_layer = wc.layer;
    if (wc.max_ms > 0) {
        double cur_s = wc.dyn && wc.settled ? wc.settle_ms / 1000 : used;
        w_prev_s = cur_s;
        w_ema_s = w_ema_s < 0 ? cur_s : (0.5 * w_ema_s + 0.5 * cur_s);
    }
    if (wc.min_gw >= 0.0)
        wstat.nfloor = wstat.nfloor < 0.0 ? wc.min_gw : (0.7 * wstat.nfloor + 0.3 * wc.min_gw);
    wstat.active = 0;
    wstat.settled = 0;
    wstat.heating = 0;
    if (wc.dyn) {
        wstat.n++;
        wstat.ns += end == 0;
        wstat.nm += end == 1;
        if (wc.ovd && wc.slicer_ms > 0)
            wstat.saved += base_ms / 1000.0 - used;      /* net delta vs slicer (+ saved, - extended for safety) */
        else if (base_ms / 1000.0 > used)
            wstat.saved += base_ms / 1000.0 - used;
    }
    wstat.ntot++;
    wstat.nh += heated;
    if (wstat.nlast == W_LAST) {
        memmove(wstat.last, wstat.last + 1, sizeof wstat.last[0] * (W_LAST - 1));
        wstat.nlast--;
    }
    wstat.last[wstat.nlast].layer = wc.layer;
    wstat.last[wstat.nlast].used = (float)used;
    wstat.last[wstat.nlast].end = end;
    wstat.last[wstat.nlast].heated = heated;
    wstat.nlast++;
    wstat.csv_pending = 1;
    wstat.csv_used = (float)used;
    wstat.csv_end = end;
    wstat.csv_heated = heated;
    pthread_mutex_unlock(&wlock);
    w_last_end = now_ms;
    wc.active = 0;
}

/* Expose latest wait squish peak, +0.5 s sustained hold & duration for sgtilt.c suction & detachment checks */
static int sgwait_last_result(int layer1, double *squish, double *hold, double *wait_s,
                              double *ema, int *hit_max, int *peaks, int *bins, int *wave_valid)
{
    int n = 0;
    *wave_valid = 0;
    pthread_mutex_lock(&wlock);
    if (layer1 > 0 && w_last_squish_layer == layer1 - 1) {
        *squish = w_last_squish_g;
        *hold = w_last_squish_hold_g;
        *wait_s = w_last_used_s;
        *ema = w_ema_s > 0.0 ? w_ema_s : 0.0;
        *hit_max = w_last_wait_max;
        *peaks = w_last_wait_peaks;
        *wave_valid = w_last_wave_valid;
        n = w_last_wait_nbins;
        memcpy(bins, w_last_wait_bins, (size_t)n * sizeof(int));
    }
    pthread_mutex_unlock(&wlock);
    return n;
}

static void sgwait_note_expo_ms(int layer0, uint32_t ms)
{
    if (ms > 600000u)
        return;
    pthread_mutex_lock(&wlock);
    w_last_expo_ms = ms;
    w_last_expo_layer = layer0;
    pthread_mutex_unlock(&wlock);
}

static uint32_t sgwait_last_expo_ms(int layer1)
{
    uint32_t ms = 0u;
    pthread_mutex_lock(&wlock);
    if (layer1 > 0 && w_last_expo_layer == layer1 - 1)
        ms = w_last_expo_ms;
    pthread_mutex_unlock(&wlock);
    return ms;
}

static double sgwait_nfloor_g(void)
{
    double nf;
    pthread_mutex_lock(&wlock);
    nf = wstat.nfloor;
    pthread_mutex_unlock(&wlock);
    return nf;
}

static int sgwait_bot_layers(void)
{
    int b;
    pthread_mutex_lock(&wlock);
    b = w_bot;
    pthread_mutex_unlock(&wlock);
    return b;
}

/* ---- TIMELAPSE trigger: in each wait the app starts (plate at rest after the retract) one datagram "T <layer> <job base>" goes to
 * sgcam (127.0.0.1:8092), which takes one camera picture in a low-priority child process. Nothing here waits for it: a non-blocking sendto.
 * The switch (file <csvdir>/TIMELAPSE, command "tl on|off") is read once at the start of a job (the first wait with a new job log). Pictures only while
 * the plate is above TL_MIN_Z (machine coordinate: the user wants the timelapse to start from Z > 40 mm). */
#define TL_FLAG  "TIMELAPSE"
#define TL_MIN_Z 40.0
#define TL_PORT  8092
static double zm_now_mm(int *ok);
static char tl_job[256];
static int tl_on, tl_sock = -1;
static double tl_minz = TL_MIN_Z;
/* WHEN the trigger goes out (the picture was not synchronised with the end of the retract). The camera needs about TL_LAG_MS from the
 * trigger to a picture (RTSP session + the encoder's next key frame, measured 2.26 s after PLAY), so a trigger sent when the wait starts gives a picture
 * from the exposure. The time from the END OF THE EXPOSURE to the start of the next wait (lift + peel + retract) is mechanical and repeats from layer to
 * layer: it is measured every cycle and the next trigger is sent (that time + TL_AFTER_MS - lag) after the next exposure end, so the key frame lands
 * TL_AFTER_MS after the wait started. The first cycle of a job has no measurement: its trigger goes out when the wait starts (late, as before).
 * <csvdir>/TLLAG = lag in ms (tuning without a rebuild, read at job start). */
#define TL_LAG_MS   2300
#define TL_AFTER_MS 400
static long tl_lag = TL_LAG_MS;
static uint64_t tl_ee;            /* app ms of the last exposure end (0 = none) */
static long tl_D = -1;            /* ms from an exposure end to the next wait start, measured in the last cycle (-1 = unknown) */
static uint64_t tl_fire;          /* app ms the scheduled trigger goes out (0 = none) */
static uint64_t tl_ideal;         /* app ms the picture should show */
static int tl_fire_layer, tl_sent, tl_ex_prev;
/* Z anchor (Z moves once per layer, about one layer thickness, whatever the tilt speeds): the first tick the Z position differs from the
 * exposure's Z is "Z step seen". The time from there to the next wait start is measured too; when it is long enough for the camera lag the trigger is
 * scheduled from the Z step (the release tilt, the part dynamic lift changes, is then not in the interval), else from the exposure end. Both intervals
 * go to /tmp/sgtl.log, one line per wait. */
static double tl_zrest;
static int tl_zok, tl_use_z;
static long tl_Dz = -1;
static uint64_t tl_zs;

static void sgtl_trigger(int layer, long lead_ms)
{
    char flag[160], msg[300];
    const char *b;
    size_t bl;
    int ok = 0, n;
    double z;
    if (!s_active || !txt_name[0])
        return;
    if (strcmp(tl_job, txt_name) != 0) {
        snprintf(tl_job, sizeof tl_job, "%s", txt_name);
        snprintf(flag, sizeof flag, "%s/%s", sg_csvdir, TL_FLAG);
        tl_on = access(flag, F_OK) == 0;
        /* optional <csvdir>/TLMINZ = whole mm (e.g. -1000 = from layer 0, for tests); no file = TL_MIN_Z */
        tl_minz = TL_MIN_Z;
        snprintf(flag, sizeof flag, "%s/TLMINZ", sg_csvdir);
        {
            int fd = real_open(flag, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                char buf[16];
                ssize_t r = read(fd, buf, sizeof buf - 1);
                real_close(fd);
                if (r > 0) {
                    int i = 0, neg = 0, v = 0, dig = 0;
                    buf[r] = 0;
                    if (buf[i] == '-') { neg = 1; i++; }
                    for (; buf[i] >= '0' && buf[i] <= '9'; i++) { v = v * 10 + (buf[i] - '0'); dig++; }
                    if (dig)
                        tl_minz = neg ? -v : v;
                }
            }
            tl_lag = TL_LAG_MS;
            snprintf(flag, sizeof flag, "%s/TLLAG", sg_csvdir);
            fd = real_open(flag, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                char buf[16];
                ssize_t r = read(fd, buf, sizeof buf - 1);
                real_close(fd);
                if (r > 0) {
                    int i = 0, v = 0, dig = 0;
                    buf[r] = 0;
                    for (; buf[i] >= '0' && buf[i] <= '9'; i++) { v = v * 10 + (buf[i] - '0'); dig++; }
                    if (dig && dig <= 6)
                        tl_lag = v;
                }
            }
        }
    }
    if (!tl_on)
        return;
    z = zm_now_mm(&ok);
    if (!ok || z <= tl_minz)
        return;
    b = strrchr(txt_name, '/');
    b = b ? b + 1 : txt_name;
    bl = strlen(b);
    if (bl > 4 && strcmp(b + bl - 4, ".txt") == 0)
        bl -= 4;
    n = snprintf(msg, sizeof msg, "T %d %ld %.*s", layer, lead_ms > 0 ? lead_ms : 0, (int)bl, b);
    if (tl_sock < 0)
        tl_sock = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (tl_sock >= 0) {
        struct sockaddr_in a;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(TL_PORT);
        a.sin_addr.s_addr = htonl(0x7f000001u);
        (void)sendto(tl_sock, msg, (size_t)n, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a);
    }
}

/* "tl on|off" */
static void sgtl_cmd(const char *c, char *res, size_t len)
{
    char path[160];
    int fd;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, TL_FLAG);
    if (strncmp(c, "on", 2) == 0) {
        if ((fd = real_open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0)
            real_close(fd);
        else
            snprintf(res, len, "error: timelapse flag not written");
    } else if (strncmp(c, "off", 3) == 0) {
        unlink(path);
    } else {
        snprintf(res, len, "error: bad tl command");
    }
}

static void sgwtest_poll(void);

/* Pre-arm P+W_WAIT while chitu is loading/retracting a new layer (st != 2, !exposing) whenever the
 * print file has a very short (< 1 s, e.g. 0.0 s) rest_time_after_drop. Without pre-arming, chitu
 * exits W_STATE==2 in < 5 ms (between 20 Hz ticks), causing Dynamic Wait Override and Resin Profile
 * exposure overrides to miss layers. Safe because chitu loads P+0x220..0x25f before Z retract
 * (~350-550 ms before W_STATE==2) and only consumes P+W_WAIT inside W_STATE==2. */
static void prearm_wait(uintptr_t P)
{
    int layer = HI(P + W_LAYER);
    int dw, db, is_bot, rp_bot;
    double maxw_s, rp_w, want_ms = 0.0;
    float orig, extra, expo, v;

    if (layer < 0 || layer == w_done_layer)
        return;
    if (s_active && s_layer >= 0 && (layer < s_layer - 1 || layer > s_layer + 1))
        return;
    expo = HF(P + SG_PO_EXPO);
    orig = HF(P + W_WAIT);
    extra = HF(P + W_EXTRA);
    if (!(expo > 0.0f && expo < 3.6e6f && orig >= 0.0f && orig < 3.6e6f && extra >= 0.0f && extra < 3.6e6f))
        return;
    if (w_pre.active && w_pre.layer == layer && orig == w_pre.written)
        return;
    if ((double)orig + (double)extra >= 1000.0) {
        if (w_pre.active && w_pre.layer == layer)
            w_pre.active = 0;
        return;
    }

    rp_bot = sgexpo_rp_bot(P, layer);
    {
        double ag = 0, aw = 0, am = 0, amx = 0;
        int auto_dw = sgtilt_auto_wait(layer, &ag, &aw, &am, &amx, NULL);
        pthread_mutex_lock(&wlock);
        is_bot = layer < (rp_bot > 0 ? rp_bot : w_bot);
        dw = auto_dw ? 1 : wset.dw;
        db = auto_dw ? 1 : wset.db;
        maxw_s = auto_dw ? amx : wait_max_for(layer);
        pthread_mutex_unlock(&wlock);
    }

    if (wov.on && dw && (!is_bot || db)) {
        want_ms = (valid_maxw(maxw_s) ? maxw_s : WOV_CEIL_DEF) * 1000.0;
    } else {
        rp_w = sgexpo_rp_wait_ms(P, layer, is_bot);
        if (rp_w >= 500.0)
            want_ms = rp_w;
    }
    if (want_ms < 500.0) {
        int eff_bot = 0, eff_trans = 0;
        sgexpo_eff_layers(P, &eff_bot, &eff_trans);
        if (sgefc_need_prearm(layer, eff_bot, eff_trans))
            want_ms = 500.0;
    }
    {
        double eff_ms = want_ms > (double)orig + (double)extra ? want_ms : (double)orig + (double)extra;
        if (h_heat && !SG_READONLY && pheat.ours && eff_ms < PHEAT_GAP_MS + PHEAT_POLL_MS) {
            pheat_block_uv(&pheat, mono_raw_ms());
            if (HW(H_DEV + 0x114) == 2)
                HW(H_DEV + 0x114) = 0;
            sg_print_range(0);
        }
    }
    if (want_ms < 500.0 || want_ms <= (double)orig + (double)extra)
        return;

    v = (float)(want_ms > (double)extra ? want_ms - (double)extra : 0.0);
    if (!SG_READONLY)
        HF(P + W_WAIT) = v;
    w_pre.active = 1;
    w_pre.layer = layer;
    w_pre.orig = orig;
    w_pre.written = v;
}

static void wait_tl_on_start(uint64_t t0)
{
    if (tl_ee && t0 > tl_ee && t0 - tl_ee < 120000)
        tl_D = (long)(t0 - tl_ee);                   /* this cycle's exposure end -> wait start, used for the next trigger */
    else
        tl_D = -1;
    tl_Dz = (tl_zs && t0 > tl_zs && t0 - tl_zs < 120000) ? (long)(t0 - tl_zs) : -1;
    {
        char ln[160];
        int fd, n = snprintf(ln, sizeof ln, "layer %d exp_end->wait %ld  exp_end->Zstep %ld  Zstep->wait %ld  anchor %s  trigger %s\n", s_layer,
                             tl_D, tl_zs && tl_ee ? (long)(tl_zs - tl_ee) : -1L, tl_Dz, tl_use_z ? "Z" : "exp_end", tl_sent ? "early" : "late");
        if (tl_on && (fd = real_open("/tmp/sgtl.log", O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644)) >= 0) {
            (void)!write(fd, ln, (size_t)n);
            real_close(fd);
        }
    }
    tl_ee = 0;
    tl_zs = 0;
    if (!tl_sent)                                    /* nothing was scheduled (first cycle, or no measurement yet): late, at the wait start */
        sgtl_trigger(s_layer, 0);
    tl_sent = 0;
    tl_fire = 0;
}

#if SG_HAS_CPL
/* Direct 40+ Hz Dynamic Wait hooks called from CPL STAGE2 (zero 20 Hz lag, zero P+W_WAIT writes). */
static void sgwait_cpl_begin(uintptr_t P, uint64_t t0, uint64_t now_ms,
                             uint32_t *out_min_ms, uint32_t *out_max_ms)
{
    if (!w_ok || !P || (P & 3u))
        return;
    pthread_mutex_lock(&wc_lock);
    if (wc.active)
        finish_wait(P, now_ms);
    w_last_t0 = t0;
    begin_wait(P, t0, now_ms);
    if (out_min_ms)
        *out_min_ms = wc.dyn ? (uint32_t)(wc.min_s * 1000.0 + 0.5) : (uint32_t)(wc.max_ms + 0.5);
    if (out_max_ms)
        *out_max_ms = (uint32_t)(wc.max_ms + 0.5);
    pthread_mutex_unlock(&wc_lock);
    wait_tl_on_start(t0);
}

static int sgwait_cpl_step(uintptr_t P, uint64_t now_ms)
{
    double el;
    int done;
    if (!w_ok)
        return 1;
    pthread_mutex_lock(&wc_lock);
    if (!wc.active) {
        pthread_mutex_unlock(&wc_lock);
        return 1;
    }
    step_wait(P, now_ms);
    el = now_ms > wc.t0 ? (double)(now_ms - wc.t0) : 0.0;
    if (wc.dyn && wc.settled && el >= wc.target_ms)
        done = 1;
    else
        done = (el >= wc.max_ms);
    pthread_mutex_unlock(&wc_lock);
    return done;
}

static void sgwait_cpl_finish(uintptr_t P, uint64_t now_ms)
{
    if (!w_ok)
        return;
    pthread_mutex_lock(&wc_lock);
    if (wc.active)
        finish_wait(P, now_ms);
    pthread_mutex_unlock(&wc_lock);
}
#endif

static void *wait_thread(void *arg)
{
    struct timespec next;
    int fast_probe = 0;
    (void)arg;
    clock_gettime(CLOCK_MONOTONIC, &next);
    for (;;) {
        unsigned seen_pos = sg_hist_pos();
        unsigned wake_seq = sg_sample_wake_seq();
        uintptr_t P = HW(W_PPTR);
        uint64_t now_ms = mono_raw_ms();
        if (!P || (P & 3)) {
            tl_ee = tl_fire = tl_zs = 0;
            tl_D = tl_Dz = -1;
            w_pre.active = 0;
            w_done_layer = -1;
            pthread_mutex_lock(&wc_lock);
            if (wc.active)
                finish_wait(0, now_ms);
            pthread_mutex_unlock(&wc_lock);
            print_heat_off();
            sgexpo_idle(now_ms);
            sgzl_idle(now_ms);
            sgzmon_idle(now_ms);
            sgvat_idle(now_ms);
            sglevel_idle(now_ms);
            sgheat_mix_guard_step();
        } else {
            int st = HB(P + W_STATE);
            uint64_t t0 = read_u64(P + W_START);
            int cpl_owns = sgcpl_is_active();
            if (!cpl_owns) {
                pthread_mutex_lock(&wc_lock);
                if (wc.active && (st != 2 || t0 != wc.t0))
                    finish_wait(P, now_ms);
                if (!wc.active && st != 2 && HB(P + W_EXPO) == 0)
                    prearm_wait(P);
                pthread_mutex_unlock(&wc_lock);
            }
            /* only a wait the app has just started (we look 20 times a second) */
            {
                int ex = HB(P + W_EXPO);                         /* end of an exposure: schedule the next timelapse trigger */
                if (tl_ex_prev == 1 && ex == 0) {
                    if (!cpl_owns) {
                        uint64_t x0 = read_u64(P + SG_PO_XSTART);
                        if (x0 > 0u && now_ms >= x0 && now_ms - x0 < 600000u)
                            sgwait_note_expo_ms(HI(P + W_LAYER), (uint32_t)(now_ms - x0));
                    }
                    tl_ee = now_ms;
                    tl_fire = 0;
                    tl_sent = 0;
                    tl_zs = 0;
                    {
                        int zk = 0;
                        tl_zrest = zm_now_mm(&zk);
                        tl_zok = zk;
                    }
                    tl_use_z = tl_on && tl_zok && tl_Dz > 0 && tl_Dz + TL_AFTER_MS >= tl_lag;
                    if (tl_on && !tl_use_z && tl_D > 0) {
                        long lead = tl_D + TL_AFTER_MS;          /* ms from the exposure end to the moment the picture should show */
                        tl_ideal = now_ms + (uint64_t)lead;
                        tl_fire = tl_ideal > (uint64_t)tl_lag + now_ms ? tl_ideal - (uint64_t)tl_lag : now_ms;
                        tl_fire_layer = s_layer >= 0 ? s_layer + 1 : 0;
                        tl_sent = 0;
                    }
                }
                tl_ex_prev = ex;
                if (tl_ee && !tl_zs && tl_zok) {                 /* Z step seen */
                    int zk = 0;
                    double z = zm_now_mm(&zk);
                    if (zk && (z > tl_zrest + 0.003 || z < tl_zrest - 0.003)) {
                        tl_zs = now_ms;
                        if (tl_use_z) {
                            tl_ideal = now_ms + (uint64_t)(tl_Dz + TL_AFTER_MS);
                            tl_fire = tl_ideal > (uint64_t)tl_lag + now_ms ? tl_ideal - (uint64_t)tl_lag : now_ms;
                            tl_fire_layer = s_layer >= 0 ? s_layer + 1 : 0;
                        }
                    }
                }
                if (tl_fire && now_ms >= tl_fire) {
                    tl_fire = 0;
                    tl_sent = 1;
                    sgtl_trigger(tl_fire_layer, tl_ideal > now_ms ? (long)(tl_ideal - now_ms) : 0);
                }
            }
            if (!cpl_owns) {
                int started = 0;
                pthread_mutex_lock(&wc_lock);
                if (!wc.active && st == 2 && t0 != w_last_t0 && t0 <= now_ms && now_ms - t0 < 3000) {
                    w_last_t0 = t0;
                    begin_wait(P, t0, now_ms);
                    started = 1;
                }
                pthread_mutex_unlock(&wc_lock);
                if (started)
                    wait_tl_on_start(t0);
                pthread_mutex_lock(&wc_lock);
                if (wc.active)
                    step_wait(P, now_ms);
                pthread_mutex_unlock(&wc_lock);
            }
            print_heat_step(P, now_ms);
            sgexpo_step(P, now_ms);
            sgzl_step(P, now_ms);
            sgzmon_step(P, now_ms);
            sgvat_step(P, now_ms);
            sglevel_step();
        }
        sgwtest_poll();                           /* Wait Times Testing sequencer (sgwtest.c), 20 Hz */
        if (sg_gauge_hz() >= 20 && (sgvat_probe_active() || sglevel_probe_active())) {
            /* 40 Hz event-driven probing for Vat Debris Guard & Guided Bed Leveling */
            (void)sg_wait_sample(seen_pos, wake_seq, 30);
            fast_probe = 1;
            continue;
        }
        if (fast_probe) {
            fast_probe = 0;
            clock_gettime(CLOCK_MONOTONIC, &next);
        }
        next.tv_nsec += 50000000;                 /* 20 Hz */
        if (next.tv_nsec >= 1000000000) {
            next.tv_nsec -= 1000000000;
            next.tv_sec++;
        }
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR)
            ;
    }
    return NULL;
}

static void sgwait_init(void)
{
    if (!in_chitu || access("/customer/mod/sgwait_disable", F_OK) == 0)
        return;
    for (unsigned i = 0; i < sizeof w_sig / sizeof w_sig[0]; i++)
        if (HW(w_sig[i].a) != w_sig[i].w)
            return;
    w_ok = 1;
    wstat.nfloor = -1.0;
    sgexpo_init();
    sgzl_init();
    sgzmon_init();
    sgvat_init();
    sglevel_init();
    sgmx_init();
    sgefc_init();
    sglumen_init();
}

/* writer thread, every 0.5 s: settings + the wait thread (once per process) */
static void sgwait_tick(int reload)
{
    pid_t me = getpid();
    if (!w_ok)
        return;
    if (reload) {
        sgwait_load();
        sgexpo_reload();
    }
    if (w_pid != me) {
        pthread_t th;
        pthread_attr_t at;
        w_pid = me;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 64 * 1024);
        if (pthread_create(&th, &at, wait_thread, NULL) != 0)
            w_ok = 0;
        pthread_attr_destroy(&at);
    }
}

/* ",wait_s,wait_end,heat_w" for the CSV row: filled once per finished wait */
static void sgwait_csv(char *buf, size_t len, char *heat_diag, size_t diag_len)
{
    static const char *const ends[] = {"settled", "max", "off"};
    pthread_mutex_lock(&wlock);
    if (wstat.csv_pending)
        snprintf(buf, len, ",%.2f,%s,%d", wstat.csv_used, ends[wstat.csv_end], wstat.csv_heated);
    else
        snprintf(buf, len, ",,,");
    wstat.csv_pending = 0;
    if (h_heat && wstat.heat_decision)
        snprintf(heat_diag, diag_len, ",%d,%s,%u", wstat.heat_target,
                 wstat.heat_decision, (unsigned)HW(H_DEV + 0x114));
    else
        snprintf(heat_diag, diag_len, ",,,");
    pthread_mutex_unlock(&wlock);
}

/* "wait":{...} or "wait":null for live.json */
static int sgwait_json(char *buf, size_t len)
{
    int n;
    if (!w_ok)
        return snprintf(buf, len, ",\"wait\":null");
    pthread_mutex_lock(&wlock);
    n = snprintf(buf, len, ",\"wait\":{\"dw\":%d,\"wh\":%d,\"grad\":%.2f,\"win\":%.2f,\"min\":%.2f,\"maxw\":%.1f,"
                 "\"en\":%d,\"egrad\":%.2f,\"emin\":%.1f,\"emax\":%.1f,"
                 "\"min2\":%.2f,\"min2n\":%d,\"grad2\":%.2f,\"win2\":%.2f,\"ng\":%d,"
                 "\"db\":%d,\"wt\":%d,\"ov\":%d,\"pf\":1,\"heat_ok\":%d,\"botn\":%d,\"botf\":%d,\"active\":%d,\"settled\":%d,\"layer\":%d,\"bottom\":%d,\"fixed\":%d,\"heating\":%d,\"rpw\":%d,"
                 "\"el\":%.2f,\"max\":%.2f,\"tg\":%.2f,\"tw\":%.2f,\"rm\":%d,\"g\":%.2f,\"d\":%.2f,\"nf\":%.2f,\"prev\":%.2f,\"n\":%d,\"ntot\":%d,\"ns\":%d,\"nm\":%d,"
                 "\"nh\":%d,\"saved\":%.1f,\"last\":[",
                 wset.dw, wset.wh, wset.grad, wset.win, wset.min, wset.maxw,
                 wearly.n, wearly.grad, wearly.min, wearly.maxw,
                 wm2.min2, wm2.n, wm2.grad2, wm2.win2, wm2.ng, wset.db, wset.wt, wov.on, h_heat, w_bot, w_bot_file, wstat.active, wstat.settled,
                 wstat.layer, wstat.bottom, wstat.fixed, wstat.heating, wstat.rpw, wstat.el, wstat.max, wstat.tgt_g, wstat.tgt_w, wstat.rate_mode, wstat.grad, wstat.diff, wstat.nfloor,
                 w_prev_s, wstat.n, wstat.ntot, wstat.ns, wstat.nm, wstat.nh, wstat.saved);
    for (int i = 0; i < wstat.nlast && n < (int)len; i++)
        n += snprintf(buf + n, len - (size_t)n, "[%d,%.2f,%d,%d]%s", wstat.last[i].layer,
                      wstat.last[i].used, wstat.last[i].end, wstat.last[i].heated,
                      i + 1 < wstat.nlast ? "," : "");
    if (n < (int)len - 200) {
        n += snprintf(buf + n, len - (size_t)n, "],\"wbl\":%d,\"wbu\":%.2f,\"wbins\":[",
                      w_last_squish_layer, w_last_used_s);
        for (int i = 0; i < w_last_wait_nbins && i < SGCURVE_WBINS && n < (int)len - 24; i++)
            n += snprintf(buf + n, len - (size_t)n, "%s%d", i ? "," : "", w_last_wait_bins[i]);
    }
    pthread_mutex_unlock(&wlock);
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "]");
    if (n < (int)len && wsaved.have) {
        n += snprintf(buf + n, len - (size_t)n, ",\"snap\":{\"t\":%ld,\"dw\":%d,\"wh\":%d,"
                      "\"grad\":%.2f,\"win\":%.2f,\"min\":%.2f,\"db\":%d,\"wt\":%d,\"auto\":%d,"
                      "\"hp\":%d,\"tpre\":%d,\"tprint\":%d", wsaved.t, wsaved.dw, wsaved.wh,
                      wsaved.grad, wsaved.win, wsaved.min, wsaved.db, wsaved.wt, wsaved.au,
                      wsaved.hp, wsaved.tpre, wsaved.tprint);
        if (wsaved.tilt)               /* "tilt":[N, A..Y] */
            for (int i = 0; i < 13 && n < (int)len; i++)
                n += snprintf(buf + n, len - (size_t)n, "%s%d", i ? "," : ",\"tilt\":[",
                              (int)wsaved.tv[i]);
        if (n < (int)len && wsaved.tilt)
            n += snprintf(buf + n, len - (size_t)n, "]");
        if (n < (int)len && wsaved.slow)
            n += snprintf(buf + n, len - (size_t)n, ",\"slow\":[%d,%d,%d,%d,%d,%d]", (int)wsaved.sv[0],
                          (int)wsaved.sv[1], (int)wsaved.sv[2], (int)wsaved.sv[3], (int)wsaved.sv[4],
                          (int)wsaved.sv[5]);
        if (n < (int)len && wsaved.ui)
            n += snprintf(buf + n, len - (size_t)n, ",\"ui\":[%d,%d]", wsaved.ui_i, wsaved.ui_p);
        if (n < (int)len && wsaved.ext)
            n += snprintf(buf + n, len - (size_t)n, ",\"gs\":[%d,%d,%d],\"ov\":%d,\"beep\":%d", wsaved.gs_on, wsaved.gs_au,
                          wsaved.gs_off, wsaved.ov, wsaved.beep);
        if (n < (int)len && wsaved.ext3) {
            if (wsaved.dl_as >= 0 && wsaved.dl_suc >= 0)
                n += snprintf(buf + n, len - (size_t)n, ",\"dl\":[%d,%d,%d,%d,%d,%d,%d]",
                              wsaved.dl[0], wsaved.dl[1], wsaved.dl[2], wsaved.dl[3], wsaved.dl[4], wsaved.dl_as, wsaved.dl_suc);
            else if (wsaved.dl_as >= 0)
                n += snprintf(buf + n, len - (size_t)n, ",\"dl\":[%d,%d,%d,%d,%d,%d]",
                              wsaved.dl[0], wsaved.dl[1], wsaved.dl[2], wsaved.dl[3], wsaved.dl[4], wsaved.dl_as);
            else
                n += snprintf(buf + n, len - (size_t)n, ",\"dl\":[%d,%d,%d,%d,%d]",
                              wsaved.dl[0], wsaved.dl[1], wsaved.dl[2], wsaved.dl[3], wsaved.dl[4]);
        }
        if (n < (int)len && wsaved.ext2)
            n += snprintf(buf + n, len - (size_t)n, ",\"zo\":%d,\"t2\":%d,\"sen\":%d,\"jl\":%d", wsaved.zo, wsaved.t2, wsaved.sen, wsaved.jl);
        if (n < (int)len && wsaved.ext4)
            n += snprintf(buf + n, len - (size_t)n, ",\"tcs\":%d", wsaved.tcon);
        if (n < (int)len && wsaved.has_fan)
            n += snprintf(buf + n, len - (size_t)n, ",\"fan\":[%d,%d,%d,%d,%d,%d,%d]",
                          wsaved.fan[0], wsaved.fan[1], wsaved.fan[2], wsaved.fan[3],
                          wsaved.fan[4], wsaved.fan[5], wsaved.fan[6]);
        if (n < (int)len && wsaved.has_peel) {
            if (wsaved.peel_snap >= 0)
                n += snprintf(buf + n, len - (size_t)n, ",\"peel\":[%d,%d,%d,%d,%.1f,%.1f,%.1f,%d,%d]",
                              (int)wsaved.peel[0], (int)wsaved.peel[1], (int)wsaved.peel[2], (int)wsaved.peel[3],
                              wsaved.peel[4], wsaved.peel[5], wsaved.peel[6], (int)wsaved.peel[7], wsaved.peel_snap);
            else
                n += snprintf(buf + n, len - (size_t)n, ",\"peel\":[%d,%d,%d,%d,%.1f,%.1f,%.1f,%d]",
                              (int)wsaved.peel[0], (int)wsaved.peel[1], (int)wsaved.peel[2], (int)wsaved.peel[3],
                              wsaved.peel[4], wsaved.peel[5], wsaved.peel[6], (int)wsaved.peel[7]);
        }
        if (n < (int)len && wsaved.has_maxw)
            n += snprintf(buf + n, len - (size_t)n, ",\"maxw\":%.1f", wsaved.maxw);
        if (n < (int)len && wsaved.ext7)
            n += snprintf(buf + n, len - (size_t)n, ",\"we\":[%d,%.2f,%.1f,%.1f]",
                          wsaved.en, wsaved.egrad, wsaved.emin, wsaved.emax);
        else if (n < (int)len && wsaved.ext6)
            n += snprintf(buf + n, len - (size_t)n, ",\"w2\":[%.2f,%d,%.2f,%.2f,%d]",
                          wsaved.min2, wsaved.min2n, wsaved.grad2, wsaved.win2, wsaved.ng);
        if (n < (int)len && wsaved.has_tauto)
            n += snprintf(buf + n, len - (size_t)n, ",\"tauto\":[%d,%d,%d]",
                          wsaved.tauto[0], wsaved.tauto[1], wsaved.tauto[2]);
        if (n < (int)len && wsaved.has_man)
            n += snprintf(buf + n, len - (size_t)n, ",\"man\":[%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d]",
                          wsaved.man[0], wsaved.man[1], wsaved.man[2], wsaved.man[3],
                          wsaved.man[4], wsaved.man[5], wsaved.man[6], wsaved.man[7],
                          wsaved.man[8], wsaved.man[9], wsaved.man[10], wsaved.man[11]);
        if (n < (int)len && wsaved.ext8) {
            if (wsaved.vat_beep >= 0)
                n += snprintf(buf + n, len - (size_t)n, ",\"vat\":[%d,%d,%d]", wsaved.vat_on, wsaved.vat_det, wsaved.vat_beep);
            else
                n += snprintf(buf + n, len - (size_t)n, ",\"vat\":[%d,%d]", wsaved.vat_on, wsaved.vat_det);
        }
        if (n < (int)len)
            n += snprintf(buf + n, len - (size_t)n, "}");
    } else if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, ",\"snap\":null");
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "}");
    return n;
}
