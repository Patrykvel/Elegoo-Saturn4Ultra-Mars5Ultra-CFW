/*
 * sgtilt.c - two-stage tilt (X) fix (step 8.16b), #included by sgtap.c after sgwait.c.
 *
 * Stock bug (V1.5.9 ): with a stage angle (I200 E/F,
 * X/Y) the app sends stage 1 (wait = 1) and stage 2 3 ms later. The tilt chip (fq6630, a
 * TMC5160-like ramp chip) gets XTARGET = XACTUAL + step, with stage 2's step computed from the
 * app's own position (= stage 1's target) while XACTUAL is still near the start: the release
 * ends ~80 deg instead of 140, the return ~60 deg past zero.
 * Fix: the tilt stepper's ops table (object *(0x2fed30+4), ops pointer at +0x18, rodata
 * 0x210108) is copied with our move op. Stage 1 runs as stock and we keep its target T1. The
 * move right after it (stage 2) gets XTARGET = T1 + step = the target the app believes in, at
 * once, still at stage 1's speed; our thread polls XACTUAL every T_POLL_US and writes only
 * VMAX = stage 2's speed when the stage angle is reached (minus the lead, sglog/TILT2). A late
 * or missing switch only leaves the rest of the move at stage 1's speed. Before the VMAX write
 * XTARGET is read back: any app stop / retarget in between (it writes XTARGET) cancels it.
 * Register access as the app's ops do: under its SPI mutex 0x3a15a8, write 0x84ad0(i, reg, v),
 * read 0x84be4(i, reg, &v) (XACTUAL is a single read there; RAMP_STAT is never read by us,
 * reading it clears its event bits).
 * Opt-in: <csvdir>/TILT2 ("[LEAD_DEG]", empty = 0) installs the fix (checked every 10 s; when
 * removed the move op passes through). <csvdir>/TILTDRV (with TILTTRACE): every ~20 ms during a move a row
 * 'D,<XACTUAL>,<DRV_STATUS>,<PWM_SCALE>' (driver status, see docs/tilt_motor.txt). <csvdir>/TILTTRACE: XACTUAL every T_POLL_US during each
 * tilt move -> <csvdir>/tilt_<YYYYmmdd_HHMMSS>.csv "ms,ev,x,a,b" (app clock ms). Kill switch
 * /customer/mod/sgtilt_disable. Only with the V1.5.9 code words below.
 *
 * Tilt profile (8.17, page Tilt card): command "tilt N A B C D E F S P R T X Y" | "tilt stock"
 * (sgweb.c run_cmd). The profile the stage code reads on every move is the live normal-mode
 * rotate_param T_PROF (floats A..Y = I200 of the machine file, +0x34 N); the S2 (fast) one is
 * not touched. Checked, then written by the writer thread when it is safe: not printing, or in
 * the wait after retract (no tilt move then), followed by the app's own machine-param saver
 * (machine_param_ref.bin, like a machine file). Speeds 10-144 even, angles 0 or 10-120 even
 * (0 = one stage), N 0-999; an angle > 0 only while the fix above is installed.
 *
 * Slow layers (8.20, page: Files card "Slow layers", Tilt card "Slow set"): a layer list per
 * print file, <csvdir>/layertilt/<print file name without extension>.txt (written by
 * sgwebd.tcl): layers 1-based as in Chitubox, "20-35", "120", separated by commas, spaces or
 * new lines, "#" to the end of the line = comment. One slow set for every listed layer,
 * <csvdir>/SLOWTILT "A B C D E F" (return stage 1/2 speed, release stage 1/2 speed, return /
 * release stage angle, the I200 meaning; default 18 18 18 18 0 0 = one stage at 18 deg/s),
 * command "slowset A B C D E F". The wait thread (sgwait.c begin_wait, 20 Hz, at the start of
 * each wait after retract = before that layer's exposure, release and return) writes the set
 * into both blocks (before / after N) of the profile the print uses (T_PROFPTR) when the
 * layer is listed, and puts the profile back (sl_base) at the first unlisted layer, when the
 * printer is no longer printing and before the app's saver runs (tp_apply_due): the slow
 * values are never saved. A stage angle without the fix installed is written as 0 (one stage).
 */

#define T_OBJS     SG_T_OBJS    /* stepper objects [3]; [1] = tilt */
#define T_OPS_ROM  SG_T_OPS_ROM /* fq6630 ops table, 15 words */
#define T_OPS_N    15
#define T_MUTEX    SG_T_MUTEX   /* the app's fq6630 SPI mutex */
#define T_WREG     SG_T_WREG    /* int wreg(int idx, int reg, int32_t val) */
#define T_RREG     SG_T_RREG    /* int rreg(int idx, int reg, int32_t *val) */
#define T_MOVE     SG_T_MOVE    /* ops+0x0c: move(idx, step, speed, wait) */
#define R_RAMPMODE 0x20        /* 0 = positioning, 1 = velocity (+), 2 = velocity (-), 3 = hold */
#define R_XACTUAL  0x21
#define R_VACTUAL  0x22
#define R_VMAX     0x27
#define R_TZEROW   0x2c
#define R_XTARGET  0x2d
#define R_DRVSTAT  0x6f        /* read once by the app's op (no verify loop) */
#define R_PWMSCALE 0x71        /* read twice + retried until equal: changes slowly */
#define T_DRV_EVERY 5          /* driver rows: every 5th poll (~20 ms) */
#define T_TZW_STOCK 0x1999     /* TZEROWAIT the stock move writes when wait = 0 */
#include "sgtiltpair.h"
#define T_IDX      1
#define T_DEG      0.00703125  /* deg per step (tilt distance_per_step) */
#define T_POLL_US  4000
#define T_SP_WAIT_MS 32        /* 40 Hz event-driven peel wait safety timeout (30..35 ms) */
#define T_ARM_MS   500         /* stage 2 must follow stage 1 within this */
#define T_TRACE_MAX_MS 12000
#define T_PROF     SG_T_PROF   /* live normal-mode rotate_param: 12 floats A..Y, +0x34 N (u32) */
#define T_PROFPTR  SG_T_PROFPTR /* -> the profile in use (set at print start: T_PROF or S2) */
#define T_NMAX     999

typedef int (*t_wreg_fn)(int, int, int32_t);
typedef int (*t_rreg_fn)(int, int, int32_t *);
typedef int (*t_move_fn)(int, int32_t, uint32_t, int);

#define t_sig  t_sig_target
#define tp_sig tp_sig_target
static int tp_ok;                      /* profile code verified (+ sgheat for state + saver) */
static const double tp_stock[13] = {50, 36, 36, 36, 36, 0, 0, 72, 72, 72, 72, 0, 0};
static const double tc_def[13]   = {20, 100, 30, 30, 90, 30, 50, 140, 50, 80, 136, 30, 50};
static struct {
    int pending, layer;                /* a profile waiting for a safe moment */
    double v[13];                      /* N, A..Y */
    char res[80];                      /* the last apply, for live.json */
} tp_req;                              /* under t_lock */

/* Beep before a slow layer (dev option, <csvdir>/SLOWBEEP). The printer's buzzer is PWM channel 1, driven by a thread
 * that reads messages {on_ms, off_ms, count, volume, frequency} from a queue; the app's beep (0x80a40) fills it
 * only when the beep switch of the touch screen is on. We send the same message ourselves (volume and frequency
 * from the machine settings), so the stock beeps can stay off. Nothing is written but the queue message. */
#define B_QUEUE    SG_B_QUEUE  /* *(u32*) = queue handle (byte +4 is 0 while idle: a beep in progress) */
#define B_QSEND    SG_B_QSEND  /* int queue_send(queue, msg, 1) */
#define B_FREQ     (SG_MACH + 0xd8)    /* beep_frequency (Hz) */
#define B_VOL      (SG_MACH + 0xec)    /* beep_volume (%) */
#define B_FILE     "SLOWBEEP"

static int sgbeep(int on_ms, int off_ms, int count)
{
    int32_t vol = (int32_t)HI(B_VOL);
    int32_t freq = (int32_t)HI(B_FREQ);
    int32_t msg[5];
    int (*send)(uint32_t, void *, int) = (int (*)(uint32_t, void *, int))(uintptr_t)B_QSEND;
    if (!tp_ok || !HW(B_QUEUE))
        return 0;
    if (vol <= 0 || vol > 100)
        vol = 100;
    if (freq < 200 || freq > 10000)
        freq = 3000;
    msg[0] = on_ms;
    msg[1] = off_ms;
    msg[2] = count;
    msg[3] = vol;
    msg[4] = freq;
    send(HW(B_QUEUE), msg, 1);
    return 1;
}

static int sb_enabled(void)
{
    char path[160];
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, B_FILE);
    return access(path, F_OK) == 0;
}

#define SL_MAXR    512         /* ranges per layer list */
#define SL_MAXF    8192        /* bytes per layer list file */
static const double sl_def[6] = {18, 18, 18, 18, 0, 0};   /* also the Settings defaults */
static pthread_mutex_t sl_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    double set[6];                     /* A B C D E F */
    int nr, nl;                        /* ranges, layers in the list */
    int r[SL_MAXR][2];                 /* sorted, merged, 1-based */
    char stem[128], err[96];           /* list of this print file, its error */
    int active;                        /* slow values in the profile */
    uint32_t prof;                     /* the profile they are in */
    float base[12];                    /* its own values */
    int layer, next;                   /* last wait's layer (1-based), next listed one */
    int nslow;                         /* slow layers done this boot */
    int beeped;                        /* first layer of the last slow range announced by a beep */
} sl = {.set = {18, 18, 18, 18, 0, 0}};

static int t_ok;                       /* code verified */
/* tiltreg: the app's current ramp variables verified (0x817d8) */
#define tr_sig tr_sig_target
static int tr_ok;
static volatile int t_on;              /* TILT2 present: fix active */
static volatile int t_tracing;         /* TILTTRACE present */
static volatile int t_drv;             /* TILTDRV present (and TILTTRACE): driver status rows 'D' in the trace */
static volatile int t_installed;
static int t_fail;                     /* tilt thread did not start: stays off */
static volatile pid_t t_pid;           /* process running the tilt thread */
static uint32_t t_ops[T_OPS_N];        /* our copy of the ops table */
static double t_lead_deg;

/* stage state: written by the move wrapper (app's axis thread) under T_MUTEX */
static volatile uint32_t t_gen;        /* bumped on every tilt move */
static struct {
    int armed;                         /* last move was a stage 1 */
    int32_t t1, x0, return_stroke;
    uint32_t v1;
    uint64_t ms;
} t_st1;
static struct {
    int pending;                       /* VMAX switch to do */
    uint32_t gen, v2;
    int32_t t1, t2, lead;
    int dir;
    uint64_t deadline_us;
} t_sw;
static struct {
    int active;
    int32_t target;
    uint64_t t0_us;
    int still, ndrv;
    int32_t last_x;
} t_tr;

/* shared with live.json: under t_lock */
static pthread_mutex_t t_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t t_cond = PTHREAD_COND_INITIALIZER;
static int t_kick;                     /* a move came: poll (under t_lock) */
static struct {
    int n2, nsw, ngive, ncancel;       /* stage-2 moves fixed, switched, gave up, cancelled */
    double last_sw_deg, last_late_ms;  /* last switch: position, delay after T1 */
} t_stat;

static char t_tbuf[32768];             /* trace rows not written yet (under T_MUTEX) */
static int t_tlen, t_tfd = -1;

static uint64_t raw_us(void)           /* the app's clock (0xd2db0), in us */
{
    return sg_raw_us();
}

static void t_lock_spi(void)   { pthread_mutex_lock((pthread_mutex_t *)(uintptr_t)T_MUTEX); }
static void t_unlock_spi(void) { pthread_mutex_unlock((pthread_mutex_t *)(uintptr_t)T_MUTEX); }

static int32_t t_read(int reg)
{
    int32_t v = 0;
    ((t_rreg_fn)(uintptr_t)T_RREG)(T_IDX, reg, &v);
    return v;
}

static void t_write(int reg, int32_t v)
{
    ((t_wreg_fn)(uintptr_t)T_WREG)(T_IDX, reg, v);
}

/* ---- gauge sync: the release starts at a fixed phase of the gauge poll clock ----
 * The app polls the gauge every ~197 ms; the layer period is ~68.1 polls, so the sample phase walks across the peel pulse
 * (0.27 s wide) and the logged peak beats (~every 10 layers). With the sync on, the first move of a release is held until
 * the next request of the poll clock + a phase offset (<= one poll, ~+0.1 s per layer), so every layer is read at the same
 * instants after the start of the release. Auto search (once per job, from release 3): 17 releases, even ones at the
 * reference offset, odd ones at 8 trial offsets (poll/8 apart); the trial whose logged peak is highest relative to the mean
 * of its two reference neighbours wins (> 3 %, else the reference stays). Settings <csvdir>/GSYNC "ON AUTO OFFSET_MS",
 * command "gsync ON AUTO OFF" / "gsync search". Needs the two-stage fix installed (our move wrapper). */
static struct dl_cfg dl_cfg = {0, 4000, 1, 1};   /* Dynamic lift settings (stress-budget Balanced default, auto_slow & suction ON); the auto search pauses while it is on */
static struct sp_cfg sp_cfg;                  /* defined below in Smart Peel section */
static struct sp_suc sp_suc;                  /* hybrid suction cup state, under t_lock */
static struct sp_det_fail sp_df;              /* on-printer detachment guard state, under t_lock */
static struct sgcurve_state sp_curve;         /* Force waveform scanner live state, under t_lock */
#define TA_FILE "TILTAUTO"
#define TA_DIS  "/customer/mod/sgauto_disable"
#define MAN_FILE "MANUAL_ADV"
struct sgman_cfg {
    int raft_auto;   /* 0 = Fixed N, 1 = Auto-N raft detector */
    int raft_ramp;   /* 0..10 post-raft Return S2 ramp layers */
    int dw_rate;     /* 0 = legacy g over window, 1 = physical g/s rate */
    int dw_win_auto; /* 0 = manual window, 1 = auto 0.5 s @ 40 Hz / 1.0 s @ 5 Hz */
    int dw_area;     /* 0 = fixed threshold, 1 = area-scaled threshold */
    int ret_squish;  /* 0 = off, else 1500..6000 g closed-loop Return S2 limit */
    int dl_smode;    /* 0 = fixed force (g), 1 = stress budget (g/cm^2) capped by dl_cfg.limit */
    int dl_stress;   /* 80..700 g/cm^2 (default 480 = Balanced) */
    int dl_neck;     /* 0|1 Support-Neck Guard in Manual */
    int dl_aw;       /* 0|1 Static-peel Anti-Windup in Manual */
    int dl_min;      /* 10..40 deg/s minimum peel start speed */
    int dl_ramp;     /* 4..15 % ramp-up per light layer */
};
static struct sgman_cfg man_cfg = {1, 4, 1, 1, 1, 3500, 1, 480, 1, 1, 10, 8}; /* Manual v2 settings (Balanced base defaults), under t_lock */
static struct sgauto_state man_st;                                         /* Manual v2 raft/neck live state, under t_lock */
static struct sgauto_cfg ta_cfg = {0, SGAUTO_PRESET_BALANCED, 0}; /* Full Auto Tilt Control overlay, under t_lock */
static struct sgauto_state ta_st;                                 /* Full Auto live state, under t_lock */
static int ta_dis;                                                /* cached kill-switch check */
#define GS_FILE  "GSYNC"
#define GS_NOFF  8
static struct {
    int on, autos, off_ms;             /* switch, auto search, offset in use (manual or found) */
    int state;                         /* 0 idle, 1 searching, 2 found, 3 manual */
    int pos, search_req, nrel, ref_off_ms, job;
    double peak[2 * GS_NOFF + 1], ratio[GS_NOFF];
    double delay_ms, delay_sum;
    int delay_n;
    uint64_t rel_us;                   /* start of the release in progress, 0 = none */
    unsigned lift2_seen;
} gs = {.on = 1, .autos = 1};      /* on by default (a GSYNC file overrides) */

static int gs_off_now_ms(void)
{
    double dt = gp_dt_us / 1000.0;
    if (gs.state == 1)
        return (gs.pos & 1) ? (int)((gs.pos / 2) * dt / GS_NOFF + 0.5) : gs.ref_off_ms;
    return gs.off_ms;
}

/* the move op, before the real call: hold the start of a release for the poll clock */
static void gs_release_delay(void)
{
    uint64_t now, last, tgt;
    double dt, need, k, off;
    struct timespec ts;
    if (!gs.on || HW(H_PSTATE) != 10 || sg_gauge_hz() >= 20)
        return;
    if (!s_active || s_layer < 0 || (strcmp(s_phase, "rest") != 0 && strcmp(s_phase, "exposure") != 0))
        return;                        /* only the release of a layer: not the start-up moves (probe, level, homing) */
    last = gp_last_us;
    dt = gp_dt_us;
    now = now_us();
    if (!last || now - last > 2000000u || dt < 100000)
        return;                        /* no poll clock: no delay */
    off = (double)gs_off_now_ms() * 1000.0;
    need = (double)(now + 3000) - ((double)last + off);
    k = (double)(uint64_t)(need / dt);
    if (k * dt < need)
        k += 1;
    tgt = last + (uint64_t)(off + k * dt);
    if (tgt <= now || tgt - now > (uint64_t)(2 * dt))
        return;
    ts.tv_sec = (time_t)(tgt / 1000000u);
    ts.tv_nsec = (long)(tgt % 1000000u) * 1000;
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
    gs.delay_ms = (double)(tgt - now) / 1000.0;
    gs.delay_sum += gs.delay_ms;
    gs.delay_n++;
    gs.rel_us = now_us();
}

static void gs_save(void)
{
    char path[160], line[48];
    int fd, n;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, GS_FILE);
    n = snprintf(line, sizeof line, "%d %d %d\n", gs.on, gs.autos, gs.off_ms);
    if ((fd = real_open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644)) >= 0) {
        if (real_write(fd, line, (size_t)n) < 0)
            n = 0;
        real_close(fd);
    }
}

/* peel peak (g, positive) of the release that started at rel_us: baseline = mean of the readings 1.2 .. 0.2 s before */
static double gs_peak(uint64_t rel)
{
    double base = 0, ext = 0;
    double k_abs = w_k < 0.0 ? -w_k : w_k;
    int nb = 0, nm = 0;
    pthread_mutex_lock(&glock);
    for (unsigned i = 0; i < HIST && i < hpos; i++) {
        unsigned k = (hpos - 1 - i) % HIST;
        uint64_t ts = hist[k].ts;
        if (ts + 1200000u >= rel && ts + 200000u <= rel) {
            base += hist[k].raw;
            nb++;
        } else if (ts >= rel) {
            if (w_k >= 0.0) {
                if (!nm || hist[k].raw < ext)
                    ext = hist[k].raw;
            } else {
                if (!nm || hist[k].raw > ext)
                    ext = hist[k].raw;
            }
            nm++;
        }
    }
    pthread_mutex_unlock(&glock);
    if (nb < 2 || nm < 2 || k_abs < 0.1)
        return 0;
    base /= nb;
    double pk = (base - ext) / w_k;
    return pk > 0.0 ? pk : 0.0;
}

static void gs_finish_scan(void)
{
    int best = -1;
    double bv = 0, dt = gp_dt_us / 1000.0;
    for (int i = 0; i < GS_NOFF; i++) {
        double ref = (gs.peak[2 * i] + gs.peak[2 * i + 2]) / 2;
        gs.ratio[i] = ref > 30 ? gs.peak[2 * i + 1] / ref : 0;
        if (gs.ratio[i] > bv) {
            bv = gs.ratio[i];
            best = i;
        }
    }
    gs.off_ms = (best >= 0 && bv > 1.03) ? (int)(best * dt / GS_NOFF + 0.5) : gs.ref_off_ms;
    gs.state = 2;
    gs_save();
}

static int ta_active(void);

/* writer thread, every 0.5 s */
static void gs_tick(void)
{
    int job = HW(H_PSTATE) == 10 || s_active;
    if (!job) {
        if (gs.job) {                  /* job over */
            gs.job = 0;
            gs.nrel = gs.pos = 0;
            gs.rel_us = 0;
            gs.state = 0;
        }
        gs.lift2_seen = lg_lift2;
        return;
    }
    gs.job = 1;
    if (!gs.on) {
        gs.state = 0;
        gs.rel_us = 0;
        gs.lift2_seen = lg_lift2;
        return;
    }
    int paused = gs.autos && (dl_cfg.on || ta_active());
    if (lg_lift2 != gs.lift2_seen) {   /* a release ended */
        gs.lift2_seen = lg_lift2;
        if (gs.rel_us) {
            double pk = gs_peak(gs.rel_us);
            gs.rel_us = 0;
            gs.nrel++;
            if (gs.state == 1 && !paused) {
                gs.peak[gs.pos++] = pk;
                if (gs.pos > 2 * GS_NOFF)
                    gs_finish_scan();
            }
        }
    }
    /* Dynamic lift changes the start speed from layer to layer: the search (it compares neighbouring layers) would be misled, so
     * it is paused while Dynamic lift is on; a running search is stopped and the offset it started from stays */
    if (paused && gs.state == 1)
        gs.off_ms = gs.ref_off_ms;
    if (!gs.autos || paused) {
        gs.state = 3;
    } else if (gs.state == 3) {
        gs.state = 0;
    }
    if (gs.autos && !paused && gs.state != 1 && (gs.state == 0 || gs.search_req) && gs.nrel >= 3 && t_on && t_installed) {
        gs.state = 1;
        gs.pos = 0;
        gs.search_req = 0;
        gs.ref_off_ms = gs.off_ms;
        memset(gs.peak, 0, sizeof gs.peak);
        memset(gs.ratio, 0, sizeof gs.ratio);
    }
}

static void gs_load(void)
{
    char path[160], buf[32];
    double v[3] = {0, 0, 0};
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, GS_FILE);
    if (read_small(path, buf, sizeof buf) >= 0 && parse_nums(buf, v, 3) == 3) {
        gs.on = v[0] > 0;
        gs.autos = v[1] > 0;
        gs.off_ms = (int)v[2] >= 0 && (int)v[2] < 1000 ? (int)v[2] : 0;
    }
}

/* "gsync ON AUTO OFFSET_MS" | "gsync search" */
static void sgtilt_gsync_cmd(const char *c, char *res, size_t len)
{
    int on, au, off;
    if (strncmp(c, "search", 6) == 0) {
        if (!gs.on || !gs.autos)
            snprintf(res, len, "error: switch the sync and the automatic search on first");
        else if (dl_cfg.on || ta_active())
            snprintf(res, len, "error: the search is paused while Dynamic lift is on");
        else
            gs.search_req = 1;
        return;
    }
    if (!parse_int(&c, &on) || !parse_int(&c, &au) || !parse_int(&c, &off) || on > 1 || au > 1 || off > 999) {
        snprintf(res, len, "error: bad gsync command");
        return;
    }
    if (on && !(t_on && t_installed)) {
        snprintf(res, len, "error: the gauge sync needs the two-stage fix (sglog/TILT2)");
        return;
    }
    gs.on = on;
    gs.autos = au;
    gs.off_ms = off;
    if (!au)
        gs.state = gs.on && gs.job ? 3 : 0;
    gs_save();
}

/* the gauge sync switch / auto search / offset in use, and the beep option, for the settings snapshot (sgwait.c) */
static void sgtilt_gsync_get(int *on, int *au, int *off)
{
    *on = gs.on;
    *au = gs.autos;
    *off = gs.off_ms;
}

static int sgtilt_fix_get(void)        /* the two-stage fix option (TILT2) */
{
    return t_on;
}

static int sgtilt_beep_get(void)
{
    char path[160];
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, B_FILE);
    return access(path, F_OK) == 0;
}

/* ---- Dynamic lift state (the logic below, after the move wrapper) ---- */
#define DL_FILE     "DYNLIFT"
#define DL_MACH     SG_MACH                 /* machine params: +0x58 = total release angle (deg) */
#define DL_W_PPTR   SG_PPTR                 /* -> the app's print struct (sgwait.c W_PPTR); +SG_PO_LAYER = layer (0-based) */
#define DL_W_LAYER  SG_PO_LAYER
static struct dl_ctl dl_ctl = {.f = 0.001}; /* under t_lock: starts at DL_MIN_DS (lowest safe speed) */
static volatile int dl_idle = 1;           /* the printer was not printing since the controller last started (set by sgtilt_tick) */
static struct { int layer, kind, lim; double peak, start, sep; } dl_hist[14];   /* newest last, under t_lock; kind 0 separation, 1 no peel, 2 no switch */
static int dl_nh;

/* ---- datalogger columns (sglog.c): the X tilt speeds of each release / return and the Dynamic lift separation angle ----
 * rel_v1,rel_v2,sep_deg,sep_kind,ret_v1,ret_v2,dl_peak_g,dl_f on the first CSV row after the move (planned deg/s; v2 empty when the
 * move has one stage). sep_deg / sep_kind (sep | nopeel | none) come from Dynamic lift (empty when it is off). Own lock, never
 * held together with another one. */
static pthread_mutex_t tcsv_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { int pend, dlwait, kind; double v1, v2, sep, peak, fac; uint64_t us; } tcsv_rel, tcsv_ret;

static void tcsv_note(int32_t step, uint32_t speed, uint32_t vfast, int wait, int seq_s2)
{
    uint64_t now = raw_us();
    double v = speed * T_DEG, vf = vfast ? vfast * T_DEG : -1;
    typeof(tcsv_rel) *r = step > 0 ? &tcsv_rel : &tcsv_ret;
    if (!s_active)
        return;
    pthread_mutex_lock(&tcsv_lock);
    if (!wait && r->pend && r->v2 < 0 && (seq_s2 || now - r->us < 300000u)) {
        r->v2 = vfast ? vf : v;                 /* stage 2 of the same move */
    } else if (step > 200 || step < -200) {
        memset(r, 0, sizeof *r);
        r->pend = 1;
        r->v1 = v;
        r->v2 = vf;
        r->kind = -1;
        r->us = now;
    }
    pthread_mutex_unlock(&tcsv_lock);
}

static void tcsv_dl(int armed, int kind, double sep, double peak, double fac)    /* armed 1 = the release is watched, 0 = Dynamic lift's result */
{
    pthread_mutex_lock(&tcsv_lock);
    if (armed) {
        tcsv_rel.dlwait = 1;
    } else {
        tcsv_rel.dlwait = 0;
        tcsv_rel.kind = kind;
        tcsv_rel.sep = sep;
        tcsv_rel.peak = peak;
        tcsv_rel.fac = fac;
    }
    pthread_mutex_unlock(&tcsv_lock);
}

static void tcsv_fmt(char *buf, size_t len, uint64_t now)
{
    char a[2][24] = {"", ""}, b[2][24] = {"", ""}, sp[24] = "", pk[24] = "", fc[24] = "";
    const char *kn[] = {"sep", "nopeel", "none"};
    const char *kind = "";
    pthread_mutex_lock(&tcsv_lock);
    if (tcsv_rel.pend && !tcsv_rel.dlwait && now - tcsv_rel.us > 300000u) {
        snprintf(a[0], sizeof a[0], "%.1f", tcsv_rel.v1);
        if (tcsv_rel.v2 >= 0)
            snprintf(a[1], sizeof a[1], "%.1f", tcsv_rel.v2);
        if (tcsv_rel.kind >= 0 && tcsv_rel.kind <= 2) {
            kind = kn[tcsv_rel.kind];
            if (tcsv_rel.kind < 2)
                snprintf(sp, sizeof sp, "%.1f", tcsv_rel.sep);
            snprintf(pk, sizeof pk, "%.0f", tcsv_rel.peak);
            snprintf(fc, sizeof fc, "%.3f", tcsv_rel.fac);
        }
        tcsv_rel.pend = 0;
    }
    if (tcsv_ret.pend && now - tcsv_ret.us > 300000u) {
        snprintf(b[0], sizeof b[0], "%.1f", tcsv_ret.v1);
        if (tcsv_ret.v2 >= 0)
            snprintf(b[1], sizeof b[1], "%.1f", tcsv_ret.v2);
        tcsv_ret.pend = 0;
    }
    pthread_mutex_unlock(&tcsv_lock);
    snprintf(buf, len, ",%s,%s,%s,%s,%s,%s,%s,%s", a[0], a[1], sp, kind, b[0], b[1], pk, fc);
}

/* sglog.c: ",rel_v1,rel_v2,sep_deg,sep_kind,ret_v1,ret_v2,dl_peak_g,dl_f" */
static void sgtilt_csv(char *buf, size_t len)
{
    tcsv_fmt(buf, len, raw_us());
}

/* sglog.c: compact session header tag for active tilt mode/preset */
static void sgtilt_mode_str(char *buf, size_t len)
{
    static const char *const presets[3] = {"Delicate", "Balanced", "Fast"};
    int auto_on, preset, stress, dl_on, sp_on;
    pthread_mutex_lock(&t_lock);
    auto_on = ta_cfg.on && !ta_dis && t_on && t_installed && tp_ok && h_ok && w_ok;
    preset = ta_cfg.preset;
    stress = ta_cfg.stress_g;
    dl_on = dl_cfg.on;
    sp_on = sp_cfg.on;
    pthread_mutex_unlock(&t_lock);
    if (auto_on) {
        const char *pn = (preset >= 0 && preset <= 2) ? presets[preset] : "Balanced";
        if (stress > 0)
            snprintf(buf, len, "auto:%s(%dg)", pn, stress);
        else
            snprintf(buf, len, "auto:%s", pn);
    } else if (dl_on && sp_on) {
        snprintf(buf, len, "manual:dl+dt");
    } else if (dl_on) {
        snprintf(buf, len, "manual:dl");
    } else if (sp_on) {
        snprintf(buf, len, "manual:dt");
    } else {
        snprintf(buf, len, "stock");
    }
}

/* One-shot per-layer peel + geometry summary for sglog.c session CSV (48 peel_* columns).
 * Populated once per layer from sp_finish(); intermediate 0.5 s rows emit 48 empty commas. */
#define TCSV_PEEL_COLS 48
static int tcsv_peel_pend;
static char tcsv_peel_buf[704];

static void sgpeel_csv_reset(void)
{
    pthread_mutex_lock(&tcsv_lock);
    tcsv_peel_pend = 0;
    tcsv_peel_buf[0] = '\0';
    pthread_mutex_unlock(&tcsv_lock);
}

static void sgpeel_csv(char *buf, size_t len)
{
    pthread_mutex_lock(&tcsv_lock);
    if (tcsv_peel_pend) {
        snprintf(buf, len, "%s", tcsv_peel_buf);
        tcsv_peel_pend = 0;
        pthread_mutex_unlock(&tcsv_lock);
        return;
    }
    pthread_mutex_unlock(&tcsv_lock);
    if (len > TCSV_PEEL_COLS) {
        memset(buf, ',', TCSV_PEEL_COLS);
        buf[TCSV_PEEL_COLS] = '\0';
    } else if (len > 0) {
        memset(buf, ',', len - 1);
        buf[len - 1] = '\0';
    }
}

/* ---- Dynamic lift: settings, command, snapshot access, live.json ---- */
static int dl_valid_pair(double on, double lim)
{
    return on == (int)on && lim == (int)lim && (on == 0 || on == 1) && lim >= 100 && lim <= 20000;
}

static int dl_valid(const double v[5])
{
    return dl_valid_pair(v[0], v[1]);
}

static void dl_save(void)
{
    char path[160], line[80];
    int low = dl_lower_g(dl_cfg.limit);
    /* Write 8-number format (first 7 keep downgrade/snapshot compatibility, 8th = suction protection) */
    int n = snprintf(line, sizeof line, "%d %d %d 20 5 1 %d %d\n",
                     dl_cfg.on, dl_cfg.limit, low, dl_cfg.auto_slow ? 1 : 0, dl_cfg.suction ? 1 : 0);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, DL_FILE);
    write_small(path, line, n);
}

static void dl_load(void)
{
    char path[160], buf[80];
    double v[8];
    int n;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, DL_FILE);
    if (read_small(path, buf, sizeof buf) > 0 && (n = parse_nums(buf, v, 8)) >= 2 && dl_valid_pair(v[0], v[1])) {
        dl_cfg.on = (int)v[0];
        dl_cfg.limit = (int)v[1];
        dl_cfg.auto_slow = n >= 7 ? (v[6] > 0 ? 1 : 0) : 1;
        dl_cfg.suction = n >= 8 ? (v[7] > 0 ? 1 : 0) : 1;
    }
}

static int sgtilt_suction_protect_active(void)
{
    int a;
    pthread_mutex_lock(&t_lock);
    a = ((dl_cfg.suction || (ta_cfg.on && !ta_dis)) && sp_suc.state == 2) ? 1 : 0;
    pthread_mutex_unlock(&t_lock);
    return a;
}

static void tc_reconcile(void);

/* "dynlift ON LIMIT [AUTOSLOW]" | "dynlift autoslow 0|1" | "dynlift suction 0|1" | legacy 5/6-arg | "dynlift reset" */
static void sgtilt_dl_cmd(const char *c, char *res, size_t len)
{
    double v[8];
    int n;
    if (!tp_ok || !h_ok) {
        snprintf(res, len, "error: Dynamic lift not available (unknown app version or disabled)");
        return;
    }
    if (strncmp(c, "reset", 5) == 0) {
        pthread_mutex_lock(&t_lock);
        dl_ctl_reset(&dl_ctl);
        pthread_mutex_unlock(&t_lock);
        return;
    }
    if (strncmp(c, "autoslow ", 9) == 0) {
        int as = c[9] == '1' ? 1 : c[9] == '0' ? 0 : -1;
        if (as < 0 || (c[10] && c[10] != ' ' && c[10] != '\n' && c[10] != '\r')) {
            snprintf(res, len, "error: bad autoslow value (0|1)");
            return;
        }
        pthread_mutex_lock(&t_lock);
        dl_cfg.auto_slow = as;
        if (!as) {
            dl_ctl.as_rem = 0;
            dl_ctl.as_saved_f = 0.0;
            if (dl_ctl.mode == 3)
                dl_ctl.mode = 0;
        }
        pthread_mutex_unlock(&t_lock);
        dl_save();
        return;
    }
    if (strncmp(c, "suction ", 8) == 0) {
        int suc = c[8] == '1' ? 1 : c[8] == '0' ? 0 : -1;
        if (suc < 0 || (c[9] && c[9] != ' ' && c[9] != '\n' && c[9] != '\r')) {
            snprintf(res, len, "error: bad suction value (0|1)");
            return;
        }
        pthread_mutex_lock(&t_lock);
        dl_cfg.suction = suc;
        pthread_mutex_unlock(&t_lock);
        dl_save();
        return;
    }
    n = parse_nums(c, v, 8);
    if ((n != 2 && n != 3 && n != 4 && n != 5 && n != 6 && n != 7 && n != 8) || !dl_valid_pair(v[0], v[1]) ||
        (n == 3 && !is01(v[2])) || (n == 4 && (!is01(v[2]) || !is01(v[3]))) ||
        (n == 7 && !is01(v[6])) || (n == 8 && (!is01(v[6]) || !is01(v[7])))) {
        snprintf(res, len, "error: bad values (on 0|1, max peel force 100-20000 g)");
        return;
    }
    if (v[0] > 0 && !(t_on && t_installed)) {
        snprintf(res, len, "error: Dynamic lift needs the two-stage fix (sglog/TILT2)");
        return;
    }
    pthread_mutex_lock(&t_lock);
    dl_cfg.on = (int)v[0];
    dl_cfg.limit = (int)v[1];
    if (n == 3 || n == 4) {
        dl_cfg.auto_slow = (int)v[2];
        if (n == 4)
            dl_cfg.suction = (int)v[3];
    } else if (n == 7 || n == 8) {
        dl_cfg.auto_slow = (int)v[6];
        if (n == 8)
            dl_cfg.suction = (int)v[7];
    }
    pthread_mutex_unlock(&t_lock);
    dl_save();
    tc_reconcile();                    /* Dynamic lift works on the custom speeds: they apply while it is on */
}

static void sgtilt_dl_get(int v[7])      /* for the settings snapshot */
{
    pthread_mutex_lock(&t_lock);
    v[0] = dl_cfg.on;
    v[1] = dl_cfg.limit;
    v[2] = dl_lower_g(dl_cfg.limit);
    v[3] = 20;
    v[4] = 6;
    v[5] = dl_cfg.auto_slow ? 1 : 0;
    v[6] = dl_cfg.suction ? 1 : 0;
    pthread_mutex_unlock(&t_lock);
}

static int sgtilt_dl_json(char *buf, size_t len)
{
    int n, low, lim_now, on_now, as_now, suc_now;
    pthread_mutex_lock(&t_lock);
    on_now = dl_cfg.on;
    lim_now = dl_cfg.limit;
    as_now = dl_cfg.auto_slow;
    suc_now = dl_cfg.suction;
    low = dl_lower_g(lim_now);
    n = snprintf(buf, len, ",\"dl\":{\"on\":%d,\"fix\":%d,\"lim\":%d,\"low\":%d,\"as\":%d,\"suc\":%d,\"sucst\":%d,\"asrem\":%d,\"f\":%.3f,\"mode\":%d,\"h\":[",
                 on_now, t_on && t_installed, lim_now, low, as_now, suc_now, sp_suc.state, dl_ctl.as_rem, dl_ctl.f, dl_ctl.mode);
    for (int i = 0; i < dl_nh && n < (int)len; i++)
        n += snprintf(buf + n, len - (size_t)n, "%s[%d,%.0f,%.1f,%.1f,%d,%d]", i ? "," : "", dl_hist[i].layer, dl_hist[i].peak,
                      dl_hist[i].start, dl_hist[i].sep, dl_hist[i].kind, dl_hist[i].lim);
    pthread_mutex_unlock(&t_lock);
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "]}");
    return n;
}

static int sgtilt_gsync_json(char *buf, size_t len)
{
    int n = snprintf(buf, len, ",\"gsync\":{\"on\":%d,\"auto\":%d,\"off\":%d,\"state\":%d,\"pos\":%d,\"fix\":%d,\"paused\":%d,"
                     "\"poll\":%.1f,\"delay\":%.0f,\"avg\":%.0f,\"n\":%d,\"ratio\":[",
                     gs.on, gs.autos, gs.off_ms, gs.state, gs.pos, t_on && t_installed, gs.autos && (dl_cfg.on || ta_active()), gp_dt_us / 1000.0, gs.delay_ms,
                     gs.delay_n ? gs.delay_sum / gs.delay_n : 0.0, gs.nrel);
    for (int i = 0; i < GS_NOFF && n < (int)len; i++)
        n += snprintf(buf + n, len - (size_t)n, "%.2f%s", gs.ratio[i], i < GS_NOFF - 1 ? "," : "");
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "]}");
    return n;
}

/* trace row: callers hold T_MUTEX (the wrapper and t_poll), t_flush takes it too */
static void t_row(const char *ev, int32_t x, long a, long b)
{
    if (!t_tracing || t_tlen > (int)sizeof t_tbuf - 64)
        return;
    t_tlen += snprintf(t_tbuf + t_tlen, sizeof t_tbuf - (size_t)t_tlen, "%.1f,%s,%ld,%ld,%ld\n",
                       raw_us() / 1000.0, ev, (long)x, a, b);
}

/* ---- Dynamic lift (sgdl.c + unified detector in sgpeel.c) ----
 * <csvdir>/DYNLIFT "ON LIMIT ...", command "dynlift ON LIMIT" | "dynlift reset".
 * While it is on and a print runs (and the layer is not on a slow-layer list), the release starts at the adaptive start
 * speed (stage-1 speed set in the Tilt card x f, clamped to 10 deg/s .. stage-1 speed) and switches to stage-2 (vfast)
 * when the unified peel detector (sgpeel.c) confirms separation (unless Dynamic Tilt is about to brake within 22 deg). */
static volatile uint32_t t_tgen;           /* bumped on every move of the tilt axis */
static struct {                            /* the release being watched: under T_MUTEX */
    int armed, pair_ok, pair_obs, passive, switched, layer, lim_eff, no_baseline;
    uint32_t gen, vfast;
    int32_t x0, target;
    double base_ds, start_ds, base_raw;
    unsigned pos0;
} dl;
struct dl_fin {
    int on, kind, layer, passive, lim_eff, auto_flags;
    double peak, base, start, sep, pmin;
};

static int dl_app_layer(void)
{
    uint32_t P;
    if (!w_ok)
        return -1;
    P = HW(DL_W_PPTR);
    return P ? (int)HW(P + DL_W_LAYER) : -1;
}

static int ta_active_locked(void)          /* t_lock held */
{
    return ta_cfg.on && !ta_dis && t_on && t_installed && tp_ok && h_ok && w_ok;
}

static int ta_active(void)
{
    int a;
    pthread_mutex_lock(&t_lock);
    a = ta_active_locked();
    pthread_mutex_unlock(&t_lock);
    return a;
}

static void ta_prepare_layer(int layer1, int preview);
static int man_prepare_layer(int layer1, int preview);
static int man_geom_peek(int layer1, double *peak_band_out);

static int dl_ready(void)
{
    return (dl_cfg.on || ta_active()) && t_on && t_installed && tp_ok && h_ok && w_ok && HW(H_PSTATE) == 10 && !sl.active;
}

static void dl_job_check(void)             /* t_lock held */
{
    if (dl_idle) {
        dl_idle = 0;
        dl_ctl_reset(&dl_ctl);
        dl_nh = 0;
    }
}

/* the stage-1 speed (deg/s) of the block whose stage-2 speed is fast_ds (both blocks: by the layer), 0 = unknown */
static double dl_find_base(double fast_ds)
{
    uint32_t pr = HW(T_PROFPTR);
    int hit[2], b;
    if (pr != T_PROF && pr != T_PROF + 0x38)
        return 0;
    for (b = 0; b < 2; b++) {
        double d = (double)HF(pr + 0x0c + 0x18u * (unsigned)b) - fast_ds;
        hit[b] = d > -0.6 && d < 0.6;
    }
    if (hit[0] && hit[1])
        b = dl_app_layer() < (int)HW(pr + 0x34) ? 0 : 1;
    else if (hit[0])
        b = 0;
    else if (hit[1])
        b = 1;
    else
        return 0;
    return (double)HF(pr + 0x08 + 0x18u * (unsigned)b);
}

static int dl_watch_ok(void)
{
    return t_on && t_installed && tp_ok && h_ok && w_ok && HW(H_PSTATE) == 10;
}

static void sp_get_layer_geom(int layer1, double *cm2, double *chord, double *mono,
                              double *max_isl, int *isl_cnt, double *max_cav);

static int dl_observe(uint32_t speed)      /* the base values of a watched release; 0 = not possible */
{
    double raw, cm2 = 0, chord = 0, mono = 0, max_isl = 0, max_cav = 0, ds = speed * T_DEG;
    int isl_cnt = 0;
    unsigned pos = sg_hist_pos();
    int layer1 = dl_app_layer() + 1;
    if (ds <= 0)
        return 0;
    dl.no_baseline = !sg_hist_mean(sg_gauge_hz() >= 20 ? 6 : 3, &raw);
    if (dl.no_baseline)
        raw = 0.0;
    sp_get_layer_geom(layer1, &cm2, &chord, &mono, &max_isl, &isl_cnt, &max_cav);
    if (!ta_active() && !sl.active)
        man_prepare_layer(layer1, 0);
    pthread_mutex_lock(&t_lock);
    dl_job_check();
    if (cm2 > 0.05 && (layer1 <= 0 || layer1 != dl_ctl.prev_layer)) {
        double eff;
        if (max_isl > 0.0) {
            double mi = max_isl > cm2 ? cm2 : max_isl;
            eff = mi + 0.25 * (cm2 - mi);
        } else {
            eff = cm2 * (0.25 + 0.75 * (mono < 0.0 ? 0.0 : mono > 1.0 ? 1.0 : mono));
        }
        dl_ctl.prev_cm2 = cm2;
        dl_ctl.prev_eff = eff;
        dl_ctl.prev_chord = chord;
        dl_ctl.prev_cav = max_cav;
        if (layer1 > 0)
            dl_ctl.prev_layer = layer1;
    }
    pthread_mutex_unlock(&t_lock);
    dl.base_ds = dl.start_ds = ds;
    dl.base_raw = raw;
    dl.pos0 = pos;
    dl.passive = 1;
    return 1;
}

/* before a release move: kind 1 = stage 1 of a pair (speed = its speed), 2 = the single move (speed = the fast speed).
 * Changes *speed to the start speed; *vfast = the speed to switch to (steps/s), 0 = no switch. 0 = not handled */
static int dl_decide(int kind, uint32_t *speed, uint32_t *vfast)
{
    double base, start, cm2 = 0, chord = 0, mono = 0, max_isl = 0, max_cav = 0, fast_ds = *speed * T_DEG;
    int isl_cnt = 0, auto_on = ta_active(), lim_eff = 2000;
    double pmin_live = sg_peel_peakmin();
    unsigned pos = sg_hist_pos();
    double raw;
    int layer1 = dl_app_layer() + 1;
    int hz = sg_gauge_hz();
    {
        double k_eff = s_active ? s_k : w_k, ref_raw = 0.0;
        if (k_eff != 0.0 && cur_air_ref(&ref_raw) && sg_hist_mean(hz >= 20 ? 6 : 3, &raw))
            pmin_live = sp_peakmin_with_buoy(pmin_live, (raw - ref_raw) / k_eff);
    }
    dl.no_baseline = !sg_hist_mean(hz >= 20 ? 6 : 3, &raw) ||
                     !sg_hist_changing(sg_change_timeout_us(hz));
    if (dl.no_baseline) {
        /* Keep the observer armed for diagnostics. Never use a synthetic
         * zero to advance the controller, or a stale baseline to speed up. */
        start = fast_ds < DL_MIN_DS ? fast_ds : DL_MIN_DS;
        dl.base_ds = fast_ds;
        dl.start_ds = start;
        dl.base_raw = 0.0;
        dl.pos0 = pos;
        dl.lim_eff = 0;
        dl.passive = 0;
        *vfast = 0;
        *speed = (uint32_t)(start / T_DEG + 0.5);
        return 1;
    }
    sp_get_layer_geom(layer1, &cm2, &chord, &mono, &max_isl, &isl_cnt, &max_cav);
    if (auto_on)
        ta_prepare_layer(layer1, 0);
    else
        man_prepare_layer(layer1, 0);
    pthread_mutex_lock(&t_lock);
    dl_job_check();
    if (auto_on && ta_active_locked()) {
        struct dl_cfg eff_cfg = {1, ta_st.lim_eff, 1, 1};
        int eff_bl = (ta_st.flags & SGAUTO_F_RAFT) ? layer1 : 0;
        base = (double)ta_st.rel_s1_ds;
        fast_ds = (double)ta_st.rel_s2_ds;
        lim_eff = ta_st.lim_eff;
        /* Raft-exit jumpstart: smoothly scaled by cm^2 so beveled rafts don't spike, never fires on mid-print enable,
         * and is suppressed when the post-raft layer is still large (>= 25 cm^2) or the previous raft layer exceeded lim_eff. */
        {
            double prev_lim_k = (cm2 >= 12.0) ? 0.60 : 1.05;
            int prev_over = (dl_nh > 0 && dl_hist[dl_nh - 1].layer == layer1 - 1 &&
                             dl_hist[dl_nh - 1].peak > (double)ta_st.lim_eff * prev_lim_k);
            if (ta_st.raft_done && ta_st.raft_jump_layer == layer1 && layer1 > 1 &&
                dl_ctl.prev_layer == layer1 - 1 && dl_ctl.as_rem == 0 && sp_suc.state != 2 &&
                cm2 < 25.0 && !prev_over) {
                double post_hi = 0.70;
                double post_lo = 0.45;
                double u = cm2 > 0.05 ? sgauto_clampd((cm2 - 8.0) / 10.0, 0.0, 1.0) : 0.5;
                double post_f = post_hi + u * (post_lo - post_hi);
                if (cm2 >= 12.0 && base > 0.0) {
                    double prev_b = dl_ctl.prev_base_ds > 0.0 ? dl_ctl.prev_base_ds : base;
                    double max_f = (dl_start_ds(&dl_ctl, prev_b) * 1.8) / base;
                    if (post_f > max_f)
                        post_f = max_f;
                }
                if (dl_ctl.f < post_f)
                    dl_ctl.f = post_f;
                dl_ctl.as_rem = 0;
                dl_ctl.as_saved_f = 0.0;
                dl_ctl.prev_base_ds = base;
                dl_ctl.aw_ref_v1 = 0.0;
                dl_ctl.aw_ref_stress = 0.0;
            }
        }
        dl_ctl_geom_auto(&dl_ctl, &eff_cfg, base, layer1, eff_bl, cm2, chord, mono,
                         max_isl, isl_cnt, max_cav, sp_suc.state);
        /* New overhang / bridge pre-guard: gentle 1-layer probe slowdown with closed-loop early-exit */
        if ((ta_st.flags & SGAUTO_F_OVERHANG) && dl_ctl.as_rem == 0 && base > DL_MIN_DS) {
            double cur = dl_start_ds(&dl_ctl, base);
            double cur_f = cur / base;
            double tgt_ds = 22.0;
            double tgt_f;
            if (cur * 0.55 < tgt_ds) tgt_ds = cur * 0.55;
            if (tgt_ds < DL_MIN_DS) tgt_ds = DL_MIN_DS;
            tgt_f = tgt_ds / base;
            if (tgt_f < dl_ctl.f) {
                dl_ctl.as_saved_f = cur_f;
                dl_ctl.as_rem = 1;
                dl_ctl.f = tgt_f < 0.001 ? 0.001 : tgt_f;
                dl_ctl.mode = 3;
            }
        }
        start = dl_start_ds(&dl_ctl, base);
        double guarded = sgauto_guard_start(&ta_st, start);
        if (guarded < start) {
            start = guarded;
            dl_ctl.f = start / base;
        }
        pthread_mutex_unlock(&t_lock);
    } else {
        struct sgman_cfg mc;
        int m_raft, eff_bl;
        double man_eff_cm2 = 0.0;
        pthread_mutex_unlock(&t_lock);
        base = kind == 1 ? fast_ds : dl_find_base(fast_ds);
        if (base <= 0)
            return 0;
        pthread_mutex_lock(&t_lock);
        dl_job_check();
        mc = man_cfg;
        m_raft = mc.raft_auto ? ((man_st.flags & SGAUTO_F_RAFT) ? 1 : 0) : (layer1 <= sp_cfg.base_layers ? 1 : 0);
        eff_bl = mc.raft_auto ? (m_raft ? layer1 : 0) : sp_cfg.base_layers;
        if (mc.dl_smode == 1) {
            double man_pb = 0.0;
            int gok = man_geom_peek(layer1, &man_pb);
            lim_eff = sgauto_limit_g_ex((double)mc.dl_stress, (double)dl_cfg.limit, gok, cm2,
                                        man_pb, max_isl, pmin_live,
                                        (!m_raft && mc.dl_neck) ? man_st.f_neck : 1.0, &man_eff_cm2);
        } else {
            lim_eff = (!m_raft && mc.dl_neck) ? (int)((double)dl_cfg.limit * man_st.f_neck + 0.5) : dl_cfg.limit;
            if (lim_eff < 400 && dl_cfg.limit >= 400)
                lim_eff = 400;
            man_eff_cm2 = cm2 > 0.05 ? cm2 : 8.5;
        }
        man_st.lim_eff = lim_eff;
        man_st.eff_peel_cm2 = man_eff_cm2;
        {
            struct dl_cfg eff_cfg = dl_cfg;
            eff_cfg.limit = lim_eff;
            if (mc.dl_smode || mc.dl_aw)
                dl_ctl_geom_auto(&dl_ctl, &eff_cfg, base, layer1, eff_bl, cm2, chord, mono,
                                 max_isl, isl_cnt, max_cav, sp_suc.state);
            else
                dl_ctl_geom_cav(&dl_ctl, &eff_cfg, base, layer1, eff_bl, cm2, chord, mono,
                                max_isl, isl_cnt, max_cav, sp_suc.state);
        }
        start = dl_start_ds_min(&dl_ctl, base, (double)mc.dl_min);
        pthread_mutex_unlock(&t_lock);
    }
    dl.passive = 0;
    dl.base_ds = base;
    dl.start_ds = start;
    dl.base_raw = raw;
    dl.pos0 = pos;
    dl.lim_eff = lim_eff;
    *vfast = 0;
    if (kind == 1) {
        *speed = (uint32_t)(start / T_DEG + 0.5);
    } else if (start + 0.01 < fast_ds) {
        *vfast = (uint32_t)(fast_ds / T_DEG + 0.5);
        *speed = (uint32_t)(start / T_DEG + 0.5);
    } else if (auto_on) {
        *speed = (uint32_t)(start / T_DEG + 0.5);
    }
    return 1;
}

static void dl_arm(int32_t x0, int32_t target, uint32_t vfast)    /* T_MUTEX held */
{
    dl.armed = 1;
    dl.gen = t_tgen;
    dl.x0 = x0;
    dl.target = target;
    dl.vfast = vfast;
    dl.switched = 0;
    dl.layer = dl_app_layer() + 1;
    tcsv_dl(1, 0, 0, 0, 0);
}

static void dl_finish(const struct dl_fin *f)     /* no SPI lock held */
{
    if (f->kind < 0) {
        tcsv_dl(0, -1, 0, 0, 0);
        return;
    }
    tcsv_dl(0, f->kind, f->sep, f->peak, f->base > 0 ? f->start / f->base : 0);
    pthread_mutex_lock(&t_lock);
    dl_job_check();
    if (!f->passive) {
        struct dl_cfg eff_cfg = dl_cfg;
        if (ta_active_locked() && f->lim_eff >= 100) {
            eff_cfg.on = 1;
            eff_cfg.limit = f->lim_eff;
            eff_cfg.auto_slow = 1;
            eff_cfg.suction = 1;
        }
        if (ta_active_locked() && f->lim_eff >= 100 && !(f->auto_flags & SGAUTO_F_RAFT)) {
            double base_r1_preset = sgauto_base_r1_ds(ta_cfg.preset);
            double static_floor = base_r1_preset * 0.40;
            double band_lo_hi = sgauto_dl_band_lo(ta_cfg.preset);
            double step_up = sgauto_dl_step_up(ta_cfg.preset);
            int clean_aw;
            if (static_floor < 22.0)
                static_floor = 22.0;
            clean_aw = !(f->auto_flags & SGAUTO_F_OVERHANG) && sp_suc.state < 2 &&
                       ta_st.wave_chat_lvl == 0 &&
                       !(sp_curve.flags & (SGCURVE_F_WORK_DROP | SGCURVE_F_SHAPE_SHIFT | SGCURVE_F_CHATTER)) &&
                       ta_st.eff_peel_cm2 >= 0.5;
            dl_ctl_update_auto_ex2(&dl_ctl, &eff_cfg, f->base, f->peak, f->kind == 1,
                                   f->pmin, ta_st.eff_peel_cm2, static_floor, clean_aw,
                                   DL_MIN_DS, step_up, band_lo_hi);
        } else {
            double min_ds = (double)man_cfg.dl_min;
            double step_up = 1.0 + (double)man_cfg.dl_ramp / 100.0;
            if (f->lim_eff >= 100)
                eff_cfg.limit = f->lim_eff;
            if (!ta_active_locked() && man_cfg.dl_aw && !(f->auto_flags & SGAUTO_F_RAFT)) {
                double static_floor = f->base * 0.40;
                int clean_aw;
                if (static_floor < 22.0)
                    static_floor = 22.0;
                clean_aw = sp_suc.state < 2 &&
                           !(sp_curve.flags & (SGCURVE_F_WORK_DROP | SGCURVE_F_SHAPE_SHIFT | SGCURVE_F_CHATTER)) &&
                           man_st.eff_peel_cm2 >= 0.5;
                dl_ctl_update_auto_ex(&dl_ctl, &eff_cfg, f->base, f->peak, f->kind == 1,
                                      f->pmin, man_st.eff_peel_cm2, static_floor, clean_aw, min_ds, step_up);
            } else {
                dl_ctl_update_ex(&dl_ctl, &eff_cfg, f->base, f->peak, f->kind == 1, min_ds, step_up);
            }
        }
    }
    if (dl_nh == 14) {
        memmove(dl_hist, dl_hist + 1, 13 * sizeof dl_hist[0]);
        dl_nh = 13;
    }
    dl_hist[dl_nh].layer = f->layer;
    dl_hist[dl_nh].kind = f->kind;
    dl_hist[dl_nh].lim = f->lim_eff > 0 ? f->lim_eff : dl_cfg.limit;
    dl_hist[dl_nh].peak = f->peak;
    dl_hist[dl_nh].start = f->start;
    dl_hist[dl_nh].sep = f->sep;
    dl_nh++;
    pthread_mutex_unlock(&t_lock);
}

/* ---- Smart Peel (Vision + Force dynamic tilt angle, sgpeel.c) ---- */
#define SP_FILE "SMARTPEEL"
#define SP_AUTO_FILE "TILTANGLE"   /* "0" = plain minimum angle, "1" or no file = minimum follows the part size */
#define SP_DIS  "/customer/mod/sgpeel_disable"
#define DET_DIS "/customer/mod/sgdet_disable"
#define SP_HIST 14

static uint32_t xm_axis(double *dps);
static struct sp_cfg sp_cfg = {0, 45, 140, 20, 11.0, 35.0, 0.0, 1, 100, 0, 1};
static struct sp_geom sp_cur_geom;
static double sp_cur_peak_band, sp_cur_new_area;
static unsigned sp_geom_seq;
static int sp_geom_layer;
static volatile int sp_short_pend;
static volatile int sp_short_s2_skip;
static volatile int32_t sp_short_steps;
static volatile int sp_live_ds10; /* live active peel speed in 0.1 deg/s, 0 when not in peel */
static double sp_deff = SP_BRAKE_DEFF_INIT; /* calibrated TMC5130 decel (deg/s^2), under t_lock */

static double sgtilt_peel_speed_ds(void)
{
    int v = sp_live_ds10;
    return v > 0 ? (double)v * 0.1 : 0.0;
}

static struct {
    int armed, active, braking, brake_still, layer, new_job, sensor_lost, await_s2, gauge_fast;
    uint32_t gen, vmax_restore;
    int32_t x0, target, brake_x, s1_steps;
    uint64_t brake_t0, deadline_us, t0_us, job_t0_us, last_sample_us;
    unsigned pos0;
    struct sp_det det;
    struct sp_geom geom;
    struct sp_cfg cfg;
    struct sgcurve_acc cacc;
    double peak_band_cm2, new_area_cm2;
    double cur_vmax_ds, brake_v_ds;
    int32_t vel_x;
    uint64_t vel_us;
    double vel_ds;
    int lim_eff, auto_flags;
    unsigned geom_seq;                 /* newest layer picture already used for the gate */
} sp;

struct sp_fin {
    const char *tilt_reason;
    int on, layer, active, shortened, zones, kind, new_job, isl_cnt, cav_cnt, suction, det_st, sensor_ok;
    int reb_lost, lim_eff, auto_flags, geom_valid;
    uint64_t t_ms;
    double geom_deg, gate_deg, stop_deg, saved_deg, cm2, ymin, ymax, chord_mm, mono;
    double max_isl_cm2, max_isl_ymax, peak_band_cm2, new_area_cm2;
    double max_cav_cm2, tot_cav_cm2, max_cav_ymax, squish_g;
    double peak_g, peak_deg, reb_end, sep_deg, start_ds, peak_min;
    double trig_deg, brake_v_ds;
    double s2_ds, s2_deg, snap_ds, snap_deg, brake_deg, repull_g;
    int pull_guard, unstable;
    struct sp_cfg cfg;
    struct sgcurve_acc cacc;
    double work_gdeg, chatter_g, plateau_deg;
    int shape_r, wait_peaks, curve_flags, cur_nbins, wait_nbins;
    int cur_bins[SGCURVE_BINS];
    int wait_bins[SGCURVE_WBINS];
    double visc_idx;
    int visc_tail_ms;
    uint32_t s1_ms;
    double s1_pk;
    uint32_t cpl_w_ms;
    uint32_t wait_ms, expo_ms, peel_ms, ret_ms;
};

static uint64_t sp_ret_t0_ms;
static uint32_t sp_last_ret_ms, sp_lt_w_ms, sp_lt_e_ms, sp_lt_p_ms, sp_lt_r_ms;

static void sgtilt_note_wait_start(uint64_t t0_ms)
{
    pthread_mutex_lock(&t_lock);
    if (sp_ret_t0_ms > 0u && t0_ms >= sp_ret_t0_ms && t0_ms - sp_ret_t0_ms < 60000u)
        sp_last_ret_ms = (uint32_t)(t0_ms - sp_ret_t0_ms);
    sp_ret_t0_ms = 0u;
    pthread_mutex_unlock(&t_lock);
}

static struct {
    const char *tilt_reason;
    int layer, active, shortened, zones, snap_fired;
    double geom_deg, gate_deg, stop_deg, saved_deg, cm2, ymax, peak_g, sep_deg;
} sp_hist[SP_HIST];
static int sp_nh, sp_saved_n, sp_idle = 1, sp_sensor_alerted;
static double sp_saved_sum;

static void sp_log_csv_one(const char *path, int trunc, const char *hdr, size_t hlen,
                           const char *line, size_t llen)
{
    int need_hdr = trunc || access(path, F_OK) != 0;
    int fd = real_open(path, O_WRONLY | O_CREAT | (trunc ? O_TRUNC : O_APPEND) | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    if (need_hdr && real_write(fd, hdr, hlen) < 0) {
        real_close(fd);
        return;
    }
    if (real_write(fd, line, llen) < 0) { /* ignore write error */ }
    real_close(fd);
}

static void tcsv_peel_note(const struct sp_fin *f)
{
    char wbuf[SGCURVE_WBINS * 6 + 12];
    int wn = 0;
    const char *ks = f->kind == 0 ? "sep" : f->kind == 1 ? "nopeel" : "none";
    const char *tr = (f->tilt_reason && f->tilt_reason[0]) ? f->tilt_reason : "";
    if (!s_active)
        return;
    wbuf[0] = '\0';
    for (int i = 0; i < f->wait_nbins && i < SGCURVE_WBINS && wn < (int)sizeof(wbuf) - 10; i++)
        wn += snprintf(wbuf + wn, sizeof(wbuf) - (size_t)wn, "%s%d", i ? ":" : "", f->wait_bins[i]);
    pthread_mutex_lock(&tcsv_lock);
    snprintf(tcsv_peel_buf, sizeof tcsv_peel_buf,
             ",%d,%d,%d,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,"
             "%.2f,%d,%.2f,%.2f,%.2f,%d,%.1f,%.2f,%.2f,%.2f,%d,%d,%.1f,%d,"
             "%.2f,%.2f,%d,%d,%.0f,%d,%.1f,%d,%s,%.1f,%.1f,%d,%.1f,%.1f,%.1f,%d,%s,%.2f,%d",
             f->layer, f->active, f->shortened, ks,
             f->peak_g, f->peak_deg, f->reb_end, f->sep_deg,
             f->geom_deg, f->gate_deg, f->stop_deg, f->saved_deg, f->brake_deg,
             f->cfg.rebound_pct, f->peak_min,
             f->cm2, f->isl_cnt, f->max_isl_cm2, f->ymin, f->ymax,
             f->zones, f->chord_mm, f->mono,
             f->max_cav_cm2, f->tot_cav_cm2, f->cav_cnt,
             f->suction, f->squish_g, f->det_st,
             f->peak_band_cm2, f->new_area_cm2, f->lim_eff, f->auto_flags,
             f->work_gdeg, f->shape_r, f->chatter_g, f->curve_flags, tr,
             f->s2_ds, f->s2_deg, f->snap_ds > 0.0 ? 1 : 0, f->snap_ds, f->snap_deg,
             f->repull_g, f->pull_guard, wbuf, f->visc_idx, f->visc_tail_ms);
    tcsv_peel_pend = 1;
    pthread_mutex_unlock(&tcsv_lock);
}

static void sp_log_csv(const struct sp_fin *f)   /* no locks held */
{
    static const char h[] =
        "ts,layer,active,shortened,kind,peak_g,peak_deg,reb_end,sep_deg,"
        "geom_deg,gate_deg,stop_deg,saved_deg,cm2,ymax,zones,chord_mm,mono,start_ds,"
        "cfg_on,cfg_min,cfg_base,cfg_bl,cfg_follow,cfg_reb,cfg_vis,cfg_gpct,cfg_pmin,t_ms,"
        "max_isl_cm2,isl_cnt,max_isl_ymax,max_cav_cm2,cav_cnt,max_cav_ymax,suction,squish_g,det_st,"
        "peak_band_cm2,new_area_cm2,lim_eff,auto_flags,"
        "work_gdeg,shape_r,chatter_g,wait_peaks,curve_flags,curve_bins,wait_bins,printer,tilt_reason,"
        "s2_cmd_ds,s2_deg,snap_fired,snap_cmd_ds,snap_deg,brake_deg,repull_g,pull_guard,visc_idx,visc_tail_ms,s1_ms,s1_pk,cpl_w_ms,wait_ms,expo_ms,peel_ms,ret_ms\n";
    char path[160], prev[168], jpath[272], line[1280], tbuf[20], cbuf[288], wbuf[SGCURVE_WBINS * 6 + 12];
    int n, cn = 0, wn = 0;
    time_t now;
    struct tm tm;
    const char *ks = f->kind == 0 ? "sep" : f->kind == 1 ? "nopeel" : "none";
    cbuf[0] = '\0';
    wbuf[0] = '\0';
    for (int i = 0; i < f->cur_nbins && i < SGCURVE_BINS && cn < (int)sizeof(cbuf) - 10; i++)
        cn += snprintf(cbuf + cn, sizeof(cbuf) - (size_t)cn, "%s%d", i ? ":" : "", f->cur_bins[i]);
    for (int i = 0; i < f->wait_nbins && i < SGCURVE_WBINS && wn < (int)sizeof(wbuf) - 10; i++)
        wn += snprintf(wbuf + wn, sizeof(wbuf) - (size_t)wn, "%s%d", i ? ":" : "", f->wait_bins[i]);
    snprintf(path, sizeof path, "%s/peel_log.csv", sg_csvdir);
    if (f->new_job) {
        snprintf(prev, sizeof prev, "%s/peel_log_prev.csv", sg_csvdir);
        rename(path, prev);
    }
    mkdir(sg_csvdir, 0755);
    now = time(NULL);
    localtime_r(&now, &tm);
    strftime(tbuf, sizeof tbuf, "%H:%M:%S", &tm);
    n = snprintf(line, sizeof line,
                 "%s,%d,%d,%d,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f,%d,%.1f,%.2f,%.1f,"
                 "%d,%d,%d,%d,%.1f,%.1f,%d,%d,%.1f,%llu,%.2f,%d,%.2f,%.2f,%d,%.2f,%d,%.1f,%d,%.2f,%.2f,%d,%d,"
                 "%.0f,%d,%.1f,%d,%d,%s,%s,%s,%s,%.1f,%.1f,%d,%.1f,%.1f,%.1f,%.1f,%d,%.2f,%d,%u,%.1f,%u,%u,%u,%u,%u\n",
                 tbuf, f->layer, f->active, f->shortened, ks,
                 f->peak_g, f->peak_deg, f->reb_end, f->sep_deg,
                 f->geom_deg, f->gate_deg, f->stop_deg, f->saved_deg,
                 f->cm2, f->ymax, f->zones, f->chord_mm, f->mono, f->start_ds,
                 f->cfg.on, f->cfg.min_deg, f->cfg.base_deg, f->cfg.base_layers,
                 f->cfg.win_deg, f->cfg.rebound_pct, f->cfg.vis_mode, f->cfg.geom_pct, f->peak_min,
                 (unsigned long long)f->t_ms, f->max_isl_cm2, f->isl_cnt, f->max_isl_ymax,
                 f->max_cav_cm2, f->cav_cnt, f->max_cav_ymax, f->suction, f->squish_g, f->det_st,
                 f->peak_band_cm2, f->new_area_cm2, f->lim_eff, f->auto_flags,
                 f->work_gdeg, f->shape_r, f->chatter_g, f->wait_peaks, f->curve_flags, cbuf, wbuf, SG_BOARD, f->tilt_reason,
                 f->s2_ds, f->s2_deg, f->snap_ds > 0.0, f->snap_ds, f->snap_deg,
                 f->brake_deg, f->repull_g, f->pull_guard, f->visc_idx, f->visc_tail_ms,
                 (unsigned)f->s1_ms, f->s1_pk, (unsigned)f->cpl_w_ms,
                 (unsigned)f->wait_ms, (unsigned)f->expo_ms, (unsigned)f->peel_ms, (unsigned)f->ret_ms);
    if (n <= 0 || n >= (int)sizeof line)
        return;
    sp_log_csv_one(path, f->new_job, h, sizeof(h) - 1, line, (size_t)n);
    /* Per-job archival alongside <ts>_<file>.csv so post-print Telemetry has full peel+geometry history */
    if (txt_name[0]) {
        size_t tl = strlen(txt_name);
        if (tl > 4 && tl + 6 < sizeof jpath && strcmp(txt_name + tl - 4, ".txt") == 0) {
            memcpy(jpath, txt_name, tl - 4);
            memcpy(jpath + tl - 4, ".peel.csv", 10);
            sp_log_csv_one(jpath, f->new_job, h, sizeof(h) - 1, line, (size_t)n);
        }
    }
}

static void sp_get_layer_geom(int layer1, double *cm2, double *chord, double *mono,
                              double *max_isl, int *isl_cnt, double *max_cav)
{
    int have = 0;
    pthread_mutex_lock(&t_lock);
    unsigned prev_seq = sp_geom_seq;
    if (sp_cur_geom.valid && (layer1 <= 0 || sp_geom_layer == layer1)) {
        if (cm2) *cm2 = sp_cur_geom.cm2;
        if (chord) *chord = sp_cur_geom.chord_mm;
        if (mono) *mono = sp_cur_geom.mono;
        if (max_isl) *max_isl = sp_cur_geom.max_island_cm2;
        if (isl_cnt) *isl_cnt = sp_cur_geom.island_count;
        if (max_cav) {
            double ec = sp_cur_geom.max_cav_cm2 >= 0.7 * sp_cur_geom.tot_cav_cm2
                        ? sp_cur_geom.max_cav_cm2 : 0.7 * sp_cur_geom.tot_cav_cm2;
            *max_cav = ec;
        }
        have = 1;
    }
    pthread_mutex_unlock(&t_lock);
    if (!have) {
        struct lp_geom lg;
        if (sglayer_geom(&lg) && lg.seq != prev_seq) {
            if (cm2) *cm2 = lg.cm2;
            if (chord) *chord = lg.chord_mm;
            if (mono) *mono = lg.mono;
            if (max_isl) *max_isl = lg.max_isl_cm2;
            if (isl_cnt) *isl_cnt = lg.isl_cnt;
            if (max_cav) {
                double ec = lg.max_cav_cm2 >= 0.7 * lg.tot_cav_cm2
                            ? lg.max_cav_cm2 : 0.7 * lg.tot_cav_cm2;
                *max_cav = ec;
            }
        }
    }
}

/* sglayer.c's numbers in the shape sgpeel.c wants (auto_slow and the suction fields are the caller's) */
static void sp_geom_from_layer(struct sp_geom *g, const struct lp_geom *lg)
{
    memset(g, 0, sizeof *g);
    g->valid = 1;
    g->cm2 = lg->cm2;
    g->ymin = lg->ymin;
    g->ymax = lg->ymax;
    g->zones = lg->zones;
    g->chord_mm = lg->chord_mm;
    g->mono = lg->mono;
    g->max_island_cm2 = lg->max_isl_cm2;
    g->island_count = lg->isl_cnt;
    g->max_island_ymax = lg->max_isl_ymax;
    g->max_cav_cm2 = lg->max_cav_cm2;
    g->tot_cav_cm2 = lg->tot_cav_cm2;
    g->max_cav_ymax = lg->max_cav_ymax;
    g->cav_cnt = lg->cav_cnt;
}

static void sp_latch_geom(int force, int layer1)
{
    struct lp_geom lg;
    int have = (layer1 > 0 && sgla_geom_for_layer(layer1 - 1, &lg));
    if (!have && !sglayer_geom_ex(&lg, !force))
        return;
    pthread_mutex_lock(&t_lock);
    if (lg.seq != sp_geom_seq || (force && layer1 == sp_geom_layer)) {
        sp_geom_from_layer(&sp_cur_geom, &lg);
        sp_cur_peak_band = lg.peak_band_cm2;
        sp_cur_new_area = lg.new_area_cm2;
        sp_geom_seq = lg.seq;
        if (layer1 > 0)
            sp_geom_layer = layer1;
    }
    pthread_mutex_unlock(&t_lock);
}

/* ---- Full Auto Tilt Control overlay (sgauto.h): <csvdir>/TILTAUTO "ON PRESET [STRESS]" ---- */
static int ta_save(const struct sgauto_cfg *c)
{
    char path[160], line[48];
    int n = snprintf(line, sizeof line, "%d %d %d\n", c->on, c->preset, c->stress_g);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, TA_FILE);
    return write_small(path, line, n);
}

static void ta_load(void)
{
    char path[160], buf[64];
    double v[3];
    int n;
    struct sgauto_cfg c;
    sgauto_cfg_defaults(&c);
    ta_dis = access(TA_DIS, F_OK) == 0;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, TA_FILE);
    if (read_small(path, buf, sizeof buf) > 0 && (n = parse_nums(buf, v, 3)) >= 2 && is01(v[0])) {
        c.on = (int)v[0];
        c.preset = (int)v[1];
        c.stress_g = n >= 3 ? (int)v[2] : 0;
        sgauto_cfg_clamp(&c);
    }
    pthread_mutex_lock(&t_lock);
    ta_cfg = c;
    if (sp_idle)
        sgauto_compute_idle(&ta_st, &ta_cfg, sg_peel_peakmin());
    pthread_mutex_unlock(&t_lock);
}

static void ta_prepare_layer(int layer1, int preview)    /* no locks held */
{
    struct sgauto_in in;
    struct lp_geom lg;
    double z = 0.0, z0 = 0.0, pmin = sg_peel_peakmin(), ref_raw = 0.0;
    int zok = 0, have_lg = 0;
    memset(&in, 0, sizeof in);
    in.layer1 = layer1;
    in.preview = preview;
    uintptr_t pp = HW(SG_PPTR);
    if (pp && !(pp & 3))
        sgexpo_eff_layers(pp, &in.bot_layers, &in.trans_layers);
    else
        in.bot_layers = sgwait_bot_layers();
    z = zm_now_mm(&zok);
    in.z_mm = (zok && zm_zero_mm(&z0) && z >= z0 - 0.5) ? (z - z0) : -1.0;
    in.nfloor_g = sgwait_nfloor_g();
    {
        int ghz = sg_gauge_hz();
        double k_eff = s_active ? s_k : w_k;
        double cur_raw = 0.0;
        in.gauge_hz = ghz;
        if (k_eff != 0.0 && cur_air_ref(&ref_raw) && sg_hist_mean(ghz >= 20 ? 6 : 3, &cur_raw)) {
            double buoy_g = (cur_raw - ref_raw) / k_eff;
            pmin = sp_peakmin_with_buoy(pmin, buoy_g);
        }
    }
    in.peak_min = pmin;
    if (layer1 > 0) {
        unsigned la_fl = 0u;
        int la_re = -1;
        if (sgla_window_for_layer(layer1 - 1, &la_fl, &la_re)) {
            in.la_flags = la_fl;
            in.la_raft_exit = la_re;
        }
    }
    have_lg = (layer1 > 0 && sgla_geom_for_layer(layer1 - 1, &lg)) || sglayer_geom(&lg);
    pthread_mutex_lock(&t_lock);
    if (sp_cur_geom.valid && (layer1 <= 0 || sp_geom_layer == layer1)) {
        in.geom_valid = 1;
        in.cm2 = sp_cur_geom.cm2;
        in.peak_band_cm2 = sp_cur_peak_band;
        in.new_area_cm2 = sp_cur_new_area;
        in.max_isl_cm2 = sp_cur_geom.max_island_cm2;
        in.max_isl_ymax = sp_cur_geom.max_island_ymax;
        in.ymax = sp_cur_geom.ymax;
        in.isl_cnt = sp_cur_geom.island_count;
    } else if (have_lg && (preview || lg.seq != sp_geom_seq)) {
        in.geom_valid = 1;
        in.cm2 = lg.cm2;
        in.peak_band_cm2 = lg.peak_band_cm2;
        in.new_area_cm2 = lg.new_area_cm2;
        in.max_isl_cm2 = lg.max_isl_cm2;
        in.max_isl_ymax = lg.max_isl_ymax;
        in.ymax = lg.ymax;
        in.isl_cnt = lg.isl_cnt;
    }
    in.suction_state = sp_suc.state;
    if (ta_cfg.on && !ta_dis) {
        if (sp_idle && ta_st.cur_layer != layer1)
            sgauto_state_reset(&ta_st);
        sgauto_compute_layer(&ta_st, &ta_cfg, &in);
    }
    pthread_mutex_unlock(&t_lock);
}

static int sgtilt_auto_wait(int layer0, double *grad, double *win, double *min_s, double *max_s, int *in_raft)
{
    int on, cur_l, l1 = layer0 + 1;
    if (sl.active)
        return 0;
    pthread_mutex_lock(&t_lock);
    on = ta_active_locked();
    cur_l = ta_st.cur_layer;
    pthread_mutex_unlock(&t_lock);
    if (!on)
        return 0;
    if (l1 > 0 && cur_l != l1)
        ta_prepare_layer(l1, 1);
    pthread_mutex_lock(&t_lock);
    if (grad) *grad = ta_st.dw_grad;
    if (win) *win = ta_st.dw_win;
    if (min_s) *min_s = ta_st.dw_min;
    if (max_s) *max_s = ta_st.dw_max;
    if (in_raft) *in_raft = (ta_st.flags & SGAUTO_F_RAFT) ? 1 : 0;
    pthread_mutex_unlock(&t_lock);
    return 1;
}

/* ---- Manual v2 advanced settings (<csvdir>/MANUAL_ADV) ---- */
static void man_cfg_defaults(struct sgman_cfg *c)
{
    c->raft_auto = 1;
    c->raft_ramp = 4;
    c->dw_rate = 1;
    c->dw_win_auto = 1;
    c->dw_area = 1;
    c->ret_squish = 3500;
    c->dl_smode = 1;
    c->dl_stress = 400;
    c->dl_neck = 1;
    c->dl_aw = 1;
    c->dl_min = 10;
    c->dl_ramp = 8;
}

static int man_valid(const double v[12])
{
    return is01(v[0]) && v[1] >= 0 && v[1] <= 10 && v[1] == (int)v[1] &&
           is01(v[2]) && is01(v[3]) && is01(v[4]) &&
           (v[5] == 0 || (v[5] >= 1500 && v[5] <= 6000 && v[5] == (int)v[5])) &&
           is01(v[6]) && v[7] >= 80 && v[7] <= 700 && v[7] == (int)v[7] &&
           is01(v[8]) && is01(v[9]) &&
           v[10] >= 10 && v[10] <= 40 && v[10] == (int)v[10] &&
           v[11] >= 4 && v[11] <= 15 && v[11] == (int)v[11];
}

static int man_save(const struct sgman_cfg *c)
{
    char path[160], line[96];
    int n = snprintf(line, sizeof line, "%d %d %d %d %d %d %d %d %d %d %d %d\n",
                     c->raft_auto, c->raft_ramp, c->dw_rate, c->dw_win_auto, c->dw_area,
                     c->ret_squish, c->dl_smode, c->dl_stress, c->dl_neck, c->dl_aw,
                     c->dl_min, c->dl_ramp);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, MAN_FILE);
    return write_small(path, line, n);
}

static void man_load(void)
{
    char path[160], buf[96];
    double v[12];
    struct sgman_cfg c;
    man_cfg_defaults(&c);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, MAN_FILE);
    if (read_small(path, buf, sizeof buf) > 0 && parse_nums(buf, v, 12) == 12 && man_valid(v)) {
        c.raft_auto = (int)v[0];
        c.raft_ramp = (int)v[1];
        c.dw_rate = (int)v[2];
        c.dw_win_auto = (int)v[3];
        c.dw_area = (int)v[4];
        c.ret_squish = (int)v[5];
        c.dl_smode = (int)v[6];
        c.dl_stress = (int)v[7];
        c.dl_neck = (int)v[8];
        c.dl_aw = (int)v[9];
        c.dl_min = (int)v[10];
        c.dl_ramp = (int)v[11];
    }
    pthread_mutex_lock(&t_lock);
    man_cfg = c;
    if (sp_idle) {
        sgauto_state_reset(&man_st);
        man_st.f_neck = 1.0;
        man_st.neck_ratio = 1.0;
    }
    pthread_mutex_unlock(&t_lock);
}

static int man_geom_peek(int layer1, double *peak_band_out)   /* t_lock held */
{
    int ok = sp_cur_geom.valid && (layer1 <= 0 || sp_geom_layer == layer1);
    if (peak_band_out)
        *peak_band_out = ok ? sp_cur_peak_band : 0.0;
    return ok;
}

static int man_prepare_layer(int layer1, int preview)   /* no locks held */
{
    struct sgman_cfg mc;
    struct lp_geom lg;
    int bot = 0, trans = 0, have_lg = 0, zok = 0;
    unsigned la_fl = 0u;
    int la_re = -1;
    double z = 0.0, z0 = 0.0, z_mm = -1.0, cm2 = 0.0, max_isl = 0.0;
    int isl_cnt = 0, gv = 0;

    pthread_mutex_lock(&t_lock);
    mc = man_cfg;
    pthread_mutex_unlock(&t_lock);
    if (!mc.raft_auto && !mc.dl_neck)
        return 0;

    uintptr_t pp = HW(SG_PPTR);
    if (pp && !(pp & 3))
        sgexpo_eff_layers(pp, &bot, &trans);
    else
        bot = sgwait_bot_layers();
    z = zm_now_mm(&zok);
    z_mm = (zok && zm_zero_mm(&z0) && z >= z0 - 0.5) ? (z - z0) : -1.0;
    have_lg = (layer1 > 0 && sgla_geom_for_layer(layer1 - 1, &lg)) || sglayer_geom(&lg);
    if (layer1 > 0 && !sgla_window_for_layer(layer1 - 1, &la_fl, &la_re)) {
        la_fl = 0u;
        la_re = -1;
    }

    pthread_mutex_lock(&t_lock);
    if (sp_cur_geom.valid && (layer1 <= 0 || sp_geom_layer == layer1)) {
        gv = 1;
        cm2 = sp_cur_geom.cm2;
        max_isl = sp_cur_geom.max_island_cm2;
        isl_cnt = sp_cur_geom.island_count;
    } else if (have_lg && (preview || lg.seq != sp_geom_seq)) {
        gv = 1;
        cm2 = lg.cm2;
        max_isl = lg.max_isl_cm2;
        isl_cnt = lg.isl_cnt;
    }
    if (!preview && sp_idle && man_st.cur_layer != layer1) {
        sgauto_state_reset(&man_st);
        man_st.f_neck = 1.0;
        man_st.neck_ratio = 1.0;
    }
    int in_raft = 0;
    if (mc.raft_auto) {
        struct sgauto_state tmp;
        struct sgauto_state *st = preview ? &tmp : &man_st;
        int base = bot + (trans > 4 ? trans - 4 : 0);
        if (preview) {
            if (sp_idle && man_st.cur_layer != layer1)
                sgauto_state_reset(&tmp);
            else
                tmp = man_st;
        }
        in_raft = sgauto_update_raft(st, layer1, base, z_mm, gv, cm2, max_isl, isl_cnt);
        if (!preview && la_re > 0 && st->la_raft_exit_1 == 0 && la_re + 1 > bot + trans)
            st->la_raft_exit_1 = la_re + 1;
        {
            int eff_la_exit1 = st->la_raft_exit_1 > 0 ? st->la_raft_exit_1
                             : ((la_re > 0 && la_re + 1 > bot + trans) ? la_re + 1 : 0);
            if (in_raft && eff_la_exit1 > 0 && layer1 >= eff_la_exit1 && layer1 > bot + trans) {
                st->raft_done = 1;
                st->raft_end_layer = layer1 - 1;
                st->raft_jump_layer = layer1;
                in_raft = 0;
            }
        }
        if (layer1 <= bot + trans)
            in_raft = 1;
        if (!preview) {
            if (in_raft) man_st.flags |= SGAUTO_F_RAFT;
            else man_st.flags &= ~SGAUTO_F_RAFT;
        }
    } else {
        in_raft = (layer1 <= sp_cfg.base_layers) ? 1 : 0;
    }
    if (!preview) {
        if (mc.dl_neck) {
            sgauto_update_neck(&man_st, layer1, in_raft, gv, cm2, 0);
            if (!in_raft && (la_fl & 2u) && man_st.f_neck > 0.85)
                man_st.f_neck = 0.85;
        } else {
            man_st.f_neck = 1.0;
            man_st.neck_ratio = 1.0;
        }
        man_st.cur_layer = layer1;
    }
    pthread_mutex_unlock(&t_lock);
    return in_raft;
}

static int sgtilt_man_wait(int layer0, int *in_raft, int *dw_rate, int *dw_win_auto, int *dw_area)
{
    struct sgman_cfg mc;
    int l1 = layer0 + 1, raft = 0;
    pthread_mutex_lock(&t_lock);
    mc = man_cfg;
    pthread_mutex_unlock(&t_lock);
    if (mc.raft_auto && l1 > 0) {
        raft = man_prepare_layer(l1, 1);
    } else {
        pthread_mutex_lock(&t_lock);
        raft = (man_st.flags & SGAUTO_F_RAFT) ? 1 : 0;
        pthread_mutex_unlock(&t_lock);
    }
    if (in_raft) *in_raft = raft;
    if (dw_rate) *dw_rate = mc.dw_rate;
    if (dw_win_auto) *dw_win_auto = mc.dw_win_auto;
    if (dw_area) *dw_area = mc.dw_area;
    return mc.raft_auto;
}

static void sgtilt_man_cmd(const char *c, char *res, size_t len)
{
    double v[12];
    struct sgman_cfg nc;
    if (!tp_ok || !h_ok || !w_ok) {
        snprintf(res, len, "error: Manual v2 settings unavailable");
        return;
    }
    if (parse_nums(c, v, 12) != 12 || !man_valid(v)) {
        snprintf(res, len, "error: bad manadv values");
        return;
    }
    nc.raft_auto = (int)v[0];
    nc.raft_ramp = (int)v[1];
    nc.dw_rate = (int)v[2];
    nc.dw_win_auto = (int)v[3];
    nc.dw_area = (int)v[4];
    nc.ret_squish = (int)v[5];
    nc.dl_smode = (int)v[6];
    nc.dl_stress = (int)v[7];
    nc.dl_neck = (int)v[8];
    nc.dl_aw = (int)v[9];
    nc.dl_min = (int)v[10];
    nc.dl_ramp = (int)v[11];
    pthread_mutex_lock(&t_lock);
    man_cfg = nc;
    if (!nc.dl_neck) {
        man_st.f_neck = 1.0;
        man_st.neck_ratio = 1.0;
    }
    pthread_mutex_unlock(&t_lock);
    if (!man_save(&nc))
        snprintf(res, len, "error: saving %s failed", MAN_FILE);
}

static void sgtilt_man_get(int v[12])
{
    pthread_mutex_lock(&t_lock);
    v[0] = man_cfg.raft_auto;
    v[1] = man_cfg.raft_ramp;
    v[2] = man_cfg.dw_rate;
    v[3] = man_cfg.dw_win_auto;
    v[4] = man_cfg.dw_area;
    v[5] = man_cfg.ret_squish;
    v[6] = man_cfg.dl_smode;
    v[7] = man_cfg.dl_stress;
    v[8] = man_cfg.dl_neck;
    v[9] = man_cfg.dl_aw;
    v[10] = man_cfg.dl_min;
    v[11] = man_cfg.dl_ramp;
    pthread_mutex_unlock(&t_lock);
}

static int sgtilt_man_json(char *buf, size_t len)
{
    struct sgman_cfg mc;
    int raft, rn;
    double fn, nk;
    pthread_mutex_lock(&t_lock);
    mc = man_cfg;
    raft = (man_st.flags & SGAUTO_F_RAFT) ? 1 : 0;
    rn = man_st.raft_end_layer;
    fn = man_st.f_neck > 0.0 ? man_st.f_neck : 1.0;
    nk = man_st.neck_min_cm2;
    pthread_mutex_unlock(&t_lock);
    return snprintf(buf, len,
                    ",\"man\":{\"ra\":%d,\"rr\":%d,\"dwr\":%d,\"dwa\":%d,\"dws\":%d,"
                    "\"rsq\":%d,\"dlsm\":%d,\"dlst\":%d,\"dln\":%d,\"dlaw\":%d,"
                    "\"dlm\":%d,\"dlr\":%d,\"raft\":%d,\"rn\":%d,\"fn\":%.2f,\"nk\":%.1f}",
                    mc.raft_auto, mc.raft_ramp, mc.dw_rate, mc.dw_win_auto, mc.dw_area,
                    mc.ret_squish, mc.dl_smode, mc.dl_stress, mc.dl_neck, mc.dl_aw,
                    mc.dl_min, mc.dl_ramp, raft, rn, fn, nk);
}

static int sgtilt_stress_valid(double v)
{
    return v == 0 || (v >= SGAUTO_STRESS_MIN && v <= SGAUTO_STRESS_MAX && v == (int)v);
}

/* "tiltauto ON PRESET [STRESS]" */
static void sgtilt_auto_cmd(const char *c, char *res, size_t len)
{
    double v[3];
    int n;
    struct sgauto_cfg nc;
    ta_dis = access(TA_DIS, F_OK) == 0;
    if (!tp_ok || !h_ok || !w_ok || ta_dis) {
        snprintf(res, len, "error: Full Auto Tilt unavailable");
        return;
    }
    n = parse_nums(c, v, 3);
    if ((n != 2 && n != 3) || !is01(v[0]) || v[1] != (int)v[1] || v[1] < 0 || v[1] > 2 ||
        (n == 3 && !sgtilt_stress_valid(v[2]))) {
        snprintf(res, len, "error: bad tiltauto values (on 0|1, preset 0..2, stress 0 or 80..700)");
        return;
    }
    if (v[0] > 0 && !(t_on && t_installed)) {
        snprintf(res, len, "error: Full Auto needs the two-stage tilt fix");
        return;
    }
    sgauto_cfg_defaults(&nc);
    nc.on = (int)v[0];
    nc.preset = (int)v[1];
    nc.stress_g = n == 3 ? (int)v[2] : 0;
    sgauto_cfg_clamp(&nc);
    if (!ta_save(&nc)) {
        snprintf(res, len, "error: could not save Full Auto settings");
        return;
    }
    pthread_mutex_lock(&t_lock);
    ta_cfg = nc;
    if (sp_idle)
        sgauto_compute_idle(&ta_st, &ta_cfg, sg_peel_peakmin());
    pthread_mutex_unlock(&t_lock);
    snprintf(res, len, "ok: Full Auto Tilt %s (%s, %d g/cm2)",
             nc.on ? "on" : "off",
             nc.preset == 0 ? "Delicate" : nc.preset == 2 ? "Fast" : "Balanced",
             sgauto_stress_g(&nc));
}

static void sgtilt_auto_get(int v[3])
{
    pthread_mutex_lock(&t_lock);
    v[0] = ta_cfg.on;
    v[1] = ta_cfg.preset;
    v[2] = ta_cfg.stress_g;
    pthread_mutex_unlock(&t_lock);
}

static void sgtilt_visc_info(double *idx, int *n, int *cls, int *thick_run)
{
    pthread_mutex_lock(&t_lock);
    if (idx) *idx = ta_st.visc_idx;
    if (n) *n = ta_st.visc_n;
    if (cls) *cls = ta_st.visc_cls;
    if (thick_run) *thick_run = ta_st.visc_thick_run;
    pthread_mutex_unlock(&t_lock);
}

static int sgtilt_auto_json(char *buf, size_t len)
{
    struct sgauto_cfg c;
    struct sgauto_state s;
    double vtr, deff_now;
    int aw_now;
    int ok = tp_ok && h_ok && w_ok && t_on && t_installed && !ta_dis;
    pthread_mutex_lock(&t_lock);
    c = ta_cfg;
    s = ta_st;
    aw_now = dl_ctl.aw_active;
    deff_now = sp_deff;
    pthread_mutex_unlock(&t_lock);
    vtr = (s.visc_body_n >= 4 && s.visc_base > 0.0) ? (s.visc_idx - s.visc_base) : 0.0;
    return snprintf(buf, len,
                    ",\"tauto\":{\"ok\":%d,\"on\":%d,\"pre\":%d,\"st\":%d,\"st_set\":%d,\"fl\":%d,"
                    "\"lim\":%d,\"ec\":%.1f,\"pb\":%.1f,\"na\":%.1f,"
                    "\"r1\":%d,\"r2\":%d,\"t1\":%d,\"t2\":%d,\"ta\":%d,"
                    "\"min\":%d,\"win\":%.1f,\"reb\":%.0f,"
                    "\"dwg\":%.2f,\"dww\":%.1f,\"dwm\":%.1f,\"dwmx\":%.0f,"
                    "\"fep\":%.1f,\"visc\":%.2f,\"visc_n\":%d,\"visc_cls\":%d,"
                    "\"visc_tail\":%.0f,\"visc_tr\":%.2f,\"visc_run\":%d,\"visc_bn\":%d,"
                    "\"nk\":%.1f,\"fn\":%.2f,\"aw\":%d,\"deff\":%.1f,"
                    "\"recovery\":%d,\"slow_tail\":%.2f,\"raft\":%d,\"rn\":%d,\"l\":%d}",
                    ok, c.on, c.preset, sgauto_stress_g(&c), c.stress_g, s.flags,
                    s.lim_eff, s.eff_peel_cm2, s.peak_band_cm2, s.new_area_cm2,
                    s.rel_s1_ds, s.rel_s2_ds, s.ret_s1_ds, s.ret_s2_ds, s.ret_ang_deg,
                    s.min_deg, s.win_deg, s.rebound_pct,
                    s.dw_grad, s.dw_win, s.dw_min, s.dw_max,
                    s.fep_n > 0 ? s.fep_lag_deg : 0.0, s.visc_idx,
                    s.visc_n, s.visc_cls, s.visc_tail_ms, vtr, s.visc_thick_run, s.visc_body_n,
                    s.neck_min_cm2, s.f_neck, aw_now, deff_now,
                    s.recovery, s.slow_tail, (s.flags & SGAUTO_F_RAFT) ? 1 : 0, s.raft_end_layer, s.cur_layer);
}

static int sgtilt_curve_json(char *buf, size_t len)
{
    struct sgcurve_state s;
    int n;
    pthread_mutex_lock(&t_lock);
    s = sp_curve;
    pthread_mutex_unlock(&t_lock);
    n = snprintf(buf, len,
                 ",\"curve\":{\"ok\":%d,\"l\":%d,\"fl\":%d,\"r\":%d,\"wk\":%.0f,\"wpk\":%d,"
                 "\"cht\":%.1f,\"plt\":%.1f,\"md\":%.0f,\"en\":%d,\"nb\":%d,\"cur\":[",
                 s.valid, s.layer, s.flags, s.shape_r, s.work_gdeg, s.wait_peaks,
                 s.chatter_g, s.plateau_deg, s.max_deg, s.ema_n, SGCURVE_BINS);
    for (int i = 0; i < s.cur_nbins && i < SGCURVE_BINS && n < (int)len - 260; i++)
        n += snprintf(buf + n, len - (size_t)n, "%s%d", i ? "," : "", (int)(s.cur_bins[i] + 0.5));
    if (n < (int)len - 16)
        n += snprintf(buf + n, len - (size_t)n, "],\"ema\":[");
    for (int i = 0; i < s.ema_nbins && i < SGCURVE_BINS && n < (int)len - 48; i++)
        n += snprintf(buf + n, len - (size_t)n, "%s%d", i ? "," : "", (int)(s.ema_bins[i] + 0.5));
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "]}");
    return n;
}

static void sp_load(void)
{
    char path[160], buf[128];
    double v[10];
    int n;
    struct sp_cfg c;
    sp_cfg_defaults(&c);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, SP_FILE);
    if (read_small(path, buf, sizeof buf) >= 0 && ((n = parse_nums(buf, v, 10)) >= 8 && n <= 10)) {
        c.on = (int)v[0];
        c.min_deg = (int)v[1];
        c.base_deg = (int)v[2];
        c.base_layers = (int)v[3];
        c.win_deg = v[4];
        c.rebound_pct = v[5] < 10.0 ? 35.0 : v[5]; /* migrate legacy <10 g slope -> 35% rebound */
        c.band_g = v[6];
        c.vis_mode = (int)v[7];
        c.geom_pct = n >= 9 ? (int)v[8] : 100;
        c.snap = n >= 10 ? (int)v[9] : 0;
        sp_cfg_clamp(&c);
    }
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, SP_AUTO_FILE);
    c.auto_min = !(read_small(path, buf, sizeof buf) > 0 && buf[0] == '0');
    pthread_mutex_lock(&t_lock);
    sp_cfg = c;
    pthread_mutex_unlock(&t_lock);
}

static void sp_save(const struct sp_cfg *c)
{
    char path[160], tmp[168], line[128];
    int fd, n;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, SP_FILE);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    mkdir(sg_csvdir, 0755);
    n = snprintf(line, sizeof line, "%d %d %d %d %.1f %.1f %.1f %d %d %d\n",
                 c->on, c->min_deg, c->base_deg, c->base_layers,
                 c->win_deg, c->rebound_pct, c->band_g, c->vis_mode, c->geom_pct, c->snap);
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

static void sp_arm(int32_t x0, int32_t target, uint32_t vmax_restore)   /* T_MUTEX held */
{
    struct sp_cfg cfg;
    struct sp_geom gm;
    double span, v, cur_pb = 0.0, cur_na = 0.0;
    int new_job = 0, as_active = 0, suc_st = 0, suc_prot = 1, layer1 = dl_app_layer() + 1, need_latch = 0;
    int auto_on = 0, auto_fl = 0, lim_eff = 2000;
    pthread_mutex_lock(&t_lock);
    if (sp_idle) {
        sp_idle = 0;
        sp_nh = 0;
        sp_saved_n = 0;
        sp_saved_sum = 0.0;
        sp_suc_reset(&sp_suc);
        sp_det_fail_reset(&sp_df);
        sgcurve_state_reset(&sp_curve);
        if (ta_st.cur_layer != layer1)
            sgauto_state_reset(&ta_st);
        if (man_st.cur_layer != layer1) {
            sgauto_state_reset(&man_st);
            man_st.f_neck = 1.0;
            man_st.neck_ratio = 1.0;
        }
        sp_sensor_alerted = 0;
        new_job = 1;
    }
    auto_on = ta_active_locked() && !sl.active;
    if (auto_on) {
        sp_cfg_defaults(&cfg);
        cfg.on = 1;
        cfg.min_deg = ta_st.min_deg;
        cfg.base_deg = 140;
        cfg.base_layers = ((ta_st.flags & SGAUTO_F_RAFT) || layer1 <= 6) ? layer1 : 0;
        cfg.win_deg = ta_st.win_deg;
        cfg.rebound_pct = ta_st.rebound_pct;
        cfg.vis_mode = 1;
        cfg.geom_pct = 100;
        cfg.snap = sp_cfg.snap && sgauto_snap_allowed(&ta_st);
        cfg.auto_min = 1;
        sp_cfg_clamp(&cfg);
        auto_fl = ta_st.flags;
        lim_eff = ta_st.lim_eff;
    } else {
        cfg = sp_cfg;
        if (man_cfg.raft_auto)
            cfg.base_layers = (man_st.flags & SGAUTO_F_RAFT) ? layer1 : 0;
        auto_fl = (man_cfg.raft_auto && (man_st.flags & SGAUTO_F_RAFT)) ? SGAUTO_F_RAFT : 0;
        lim_eff = man_st.lim_eff > 0 ? man_st.lim_eff : dl_cfg.limit;
    }
    as_active = ((dl_cfg.on || auto_on) && dl_ctl.as_rem > 0 && dl_ctl.mode == 3) ? 1 : 0;
    suc_st = sp_suc.state;
    suc_prot = (dl_cfg.suction || auto_on) ? 1 : 0;
    need_latch = !sp_cur_geom.valid || (layer1 > 0 && sp_geom_layer != layer1);
    gm = sp_cur_geom;
    cur_pb = sp_cur_peak_band;
    cur_na = sp_cur_new_area;
    {
        unsigned geom_seq = sp_geom_seq;
        pthread_mutex_unlock(&t_lock);
        if (need_latch) {
            sp_latch_geom(0, layer1);
            pthread_mutex_lock(&t_lock);
            geom_seq = sp_geom_seq;
            if (layer1 > 0 && sp_geom_layer != layer1) {
                memset(&gm, 0, sizeof gm); /* no fresh frame decoded for this layer -> use conservative 128 deg fallback */
                cur_pb = 0.0;
                cur_na = 0.0;
            } else {
                gm = sp_cur_geom;
                cur_pb = sp_cur_peak_band;
                cur_na = sp_cur_new_area;
            }
            pthread_mutex_unlock(&t_lock);
        }
        sp.geom_seq = geom_seq;
    }
    gm.auto_slow = as_active;
    gm.suction_state = suc_st;
    gm.suction_protect = suc_prot;
    {
        sp.t0_us = raw_us();
        if (new_job || !sp.job_t0_us)
            sp.job_t0_us = sp.t0_us;
        sp.last_sample_us = now_us();
    }
    sp.armed = 1;
    sp.active = 0;
    sp.braking = 0;
    sp.brake_still = 0;
    sp.await_s2 = 0;
    sp.s1_steps = 0;
    sp.new_job = new_job;
    sp.gen = t_tgen;
    sp.x0 = x0;
    sp.target = target;
    sp.vmax_restore = vmax_restore ? vmax_restore : (uint32_t)(36.0 / T_DEG);
    sp.layer = layer1;
    sp.pos0 = dl.pos0;
    sp.geom = gm;
    sp.cfg = cfg;
    sp.peak_band_cm2 = cur_pb;
    sp.new_area_cm2 = cur_na;
    sp.lim_eff = lim_eff;
    sp.auto_flags = auto_fl;
    sp.cur_vmax_ds = dl.start_ds > 1.0 ? dl.start_ds : 36.0;
    sp_live_ds10 = (int)(sp.cur_vmax_ds * 10.0 + 0.5);
    sp.brake_v_ds = 0.0;
    sp.vel_x = x0;
    sp.vel_us = sp.t0_us;
    sp.vel_ds = 0.0;
    {
        double fresh_raw = 0.0;
        int s_ok = !dl.no_baseline && sg_hist_mean(1, &fresh_raw) && sg_hist_changing(sg_change_timeout_us(sg_gauge_hz()));
        sp.sensor_lost = !s_ok;
        sp.active = cfg.on && !SG_READONLY && !sl.active && access(SP_DIS, F_OK) != 0 && s_ok;
    }
    span = (double)(target >= x0 ? target - x0 : x0 - target) * T_DEG;
    v = dl.start_ds > 1.0 ? dl.start_ds : 10.0;
    sp.deadline_us = raw_us() + (uint64_t)((span / v * 1.5 + 2.0) * 1e6);
    {
        double k_eff = s_active ? s_k : w_k;
        double pmin = sg_peel_peakmin();
        double ref_raw = 0.0;
        sp_det_start(&sp.det, &cfg, &gm, sp.layer, dl.base_raw, k_eff);
        if (cfg.auto_min && sp.layer > 0) {
            struct lp_geom nlg;
            if (sgla_geom_for_layer(sp.layer, &nlg)) {
                struct sp_geom next;
                sp_geom_from_layer(&next, &nlg);
                sp_det_next_geom(&sp.det, &cfg, &next);
            }
        }
        sp.det.full_auto = auto_on;
        sgcurve_acc_reset(&sp.cacc);
        {
            int hz = sg_gauge_hz();
            sp.det.nrise = hz > 0 ? (hz >= 15 ? 4 : 2) : SP_DL_NRISE;
            sp.gauge_fast = hz >= 20;
        }
        if (k_eff != 0.0 && cur_air_ref(&ref_raw)) {
            double buoy_g = (dl.base_raw - ref_raw) / k_eff;
            pmin = sp_peakmin_with_buoy(pmin, buoy_g);
        }
        sp.det.peak_min = pmin;
    }
}

static void sp_fill_fin(struct sp_fin *f, int active, int shortened, double stop_deg)
{
    f->on = 1;
    f->layer = sp.layer;
    f->active = active;
    f->shortened = shortened;
    f->tilt_reason = sp_tilt_reason(&sp.det, &sp.cfg, active, shortened,
                                    sp.sensor_lost, sp.auto_flags & SGAUTO_F_RAFT);
    f->new_job = sp.new_job;
    f->sensor_ok = (!sp.sensor_lost && sp.det.n >= 2) ? 1 : 0;
    f->t_ms = sp.t0_us >= sp.job_t0_us ? (sp.t0_us - sp.job_t0_us) / 1000u : 0u;
    f->kind = sp.det.peak_sep ? 0 : sp.det.nopeel ? 1 : 2;
    f->geom_valid = sp.geom.valid;
    f->zones = sp.geom.valid ? sp.geom.zones : 0;
    f->geom_deg = sp.det.geom_deg;
    f->gate_deg = sp.det.gate_deg;
    f->stop_deg = stop_deg;
    f->saved_deg = SP_MAX_DEG - stop_deg;
    if (f->saved_deg < 0.0) f->saved_deg = 0.0;
    f->cm2 = sp.geom.valid ? sp.geom.cm2 : 0.0;
    f->ymin = sp.geom.valid ? sp.geom.ymin : 0.0;
    f->ymax = sp.geom.valid ? sp.geom.ymax : 1.0;
    f->chord_mm = sp.geom.valid ? sp.geom.chord_mm : 0.0;
    f->mono = sp.geom.valid ? sp.geom.mono : 0.0;
    f->max_isl_cm2 = sp.geom.valid ? sp.geom.max_island_cm2 : 0.0;
    f->isl_cnt = sp.geom.valid ? sp.geom.island_count : 0;
    f->max_isl_ymax = sp.geom.valid ? sp.geom.max_island_ymax : 0.0;
    f->peak_band_cm2 = sp.geom.valid ? sp.peak_band_cm2 : 0.0;
    f->new_area_cm2 = sp.geom.valid ? sp.new_area_cm2 : 0.0;
    f->lim_eff = sp.lim_eff;
    f->auto_flags = sp.auto_flags;
    f->reb_lost = sp.det.reb_lost ? 1 : 0;
    f->max_cav_cm2 = sp.geom.valid ? sp.geom.max_cav_cm2 : 0.0;
    f->tot_cav_cm2 = sp.geom.valid ? sp.geom.tot_cav_cm2 : 0.0;
    f->max_cav_ymax = sp.geom.valid ? sp.geom.max_cav_ymax : 0.0;
    f->cav_cnt = sp.geom.valid ? sp.geom.cav_cnt : 0;
    f->suction = 0;
    f->squish_g = 0.0;
    f->peak_g = sp.det.layer_min_g < 0.0 ? -sp.det.layer_min_g : 0.0;
    f->peak_deg = sp.det.peak_deg;
    f->reb_end = sp_rebound_pct(&sp.det);
    f->sep_deg = (sp.det.peak_sep || sp.det.nopeel) ? sp.det.sep_deg : 0.0;
    f->start_ds = dl.start_ds;
    f->peak_min = sp.det.peak_min;
    f->trig_deg = sp.det.triggered ? sp.det.trig_deg : 0.0;
    f->brake_v_ds = sp.brake_v_ds;
    f->s2_ds = sp.det.s2_ds;
    f->s2_deg = sp.det.s2_deg;
    f->snap_ds = sp.det.snap_ds;
    f->snap_deg = sp.det.snap_deg;
    f->brake_deg = sp.det.brake_deg;
    f->repull_g = sp.det.repull_g;
    f->pull_guard = sp.det.pull_guard;
    f->unstable = sp.det.unstable;
    f->cfg = sp.cfg;
    f->cacc = sp.cacc;
    f->work_gdeg = 0.0;
    f->chatter_g = 0.0;
    f->plateau_deg = 0.0;
    f->shape_r = -1;
    f->wait_peaks = 0;
    f->curve_flags = 0;
    f->cur_nbins = 0;
    f->wait_nbins = 0;
    {
        uint64_t nu = raw_us();
        f->peel_ms = (sp.t0_us > 0u && nu >= sp.t0_us && nu - sp.t0_us < 600000000u)
                     ? (uint32_t)((nu - sp.t0_us) / 1000u) : 0u;
    }
    f->wait_ms = 0u;
    f->expo_ms = 0u;
    f->ret_ms = 0u;
}

static void sp_fill_dl(struct dl_fin *df)
{
    if (!dl.armed || dl.gen != sp.gen)
        return;
    df->on = 1;
    df->passive = dl.passive;
    df->kind = sp.sensor_lost || sp.det.n < 2 ? -1 : sp.det.peak_sep ? 0 : sp.det.nopeel ? 1 : 2;
    df->layer = dl.layer;
    df->lim_eff = dl.lim_eff;
    df->auto_flags = sp.auto_flags;
    df->pmin = sp.det.peak_min;
    df->peak = sp_det_dl_peak_g(&sp.det);
    df->base = dl.base_ds;
    df->start = dl.start_ds;
    df->sep = (sp.det.peak_sep || sp.det.nopeel) ? sp.det.sep_deg : 0.0;
    dl.armed = 0;
}

static int sp_handle_ev(int ev, int32_t x, double deg, uint64_t now)   /* T_MUTEX held */
{
    if ((ev & 2) && dl.armed && dl.gen == sp.gen) {
        uint32_t vf = dl.vfast;
        /* Avoid jerking to high vfast (e.g. 144 deg/s) right before Dynamic Tilt brakes to VMAX=0,
         * which creates a >150 g hydrodynamic drag spike that trips sec_pull and overshoots to ~90 deg.
         * When <= 45 deg remain before stop_target: skip vfast if already >= 50 deg/s, else cap at 50 deg/s. */
        if (sp.active && !sp.det.full_stroke) {
            double stop_target = sp_det_stop_target(&sp.det, &sp.cfg);
            if (stop_target < SP_MAX_DEG - SP_STOP_MARGIN && stop_target - deg <= 45.0) {
                double allowed = sp_short_s2(dl.start_ds, vf * T_DEG, stop_target - deg, sp.det.brake_lead);
                vf = (uint32_t)(allowed / T_DEG + 0.5);
                if (sp.det.full_auto && sp.cfg.snap && vf && sp_snap_ready(&sp.det, sp.lim_eff)) {
                    sp.det.pending_snap_ds = allowed;
                    vf = 0;
                }
            }
        }
        if (vf && !dl.switched && !sp.braking && t_read(R_XTARGET) == dl.target) {
            t_write(R_VMAX, (int32_t)vf);
            sp.cur_vmax_ds = (double)vf * T_DEG;
            sp_live_ds10 = (int)(sp.cur_vmax_ds * 10.0 + 0.5);
            sp.det.s2_ds = sp.cur_vmax_ds;
            sp.det.s2_deg = deg;
            dl.switched = 1;
            sp.det.vfast_boosted = 1;
            t_row("DLU", x, dl.target, (long)vf);
        }
    }
    if ((ev & 1) && sp.active && deg < SP_MAX_DEG - SP_STOP_MARGIN && t_read(R_XTARGET) == sp.target) {
        double dps;
        if (!xm_axis(&dps))
            return 0;               /* cannot reconcile a shortened target with the app */
        t_sw.pending = 0;          /* cancel any pending stage-2 speed switch */
        dl.switched = 1;           /* prevent Dynamic Lift from writing VMAX while braking */
        t_write(R_VMAX, 0);        /* smooth hardware ramp deceleration */
        t_write(R_RAMPMODE, 1);    /* velocity mode (+): bypass stock VSTOP floor (16K creeps at ~17.25 deg/s in mode 0) */
        if (sp.brake_v_ds < 5.0) {
            double v_ds = sp.vel_ds;
            if (v_ds < 5.0 || v_ds > 160.0)
                v_ds = sp.cur_vmax_ds * 0.927;
            if (v_ds < 5.0 || v_ds > 160.0)
                v_ds = sp.cur_vmax_ds;
            sp.brake_v_ds = v_ds;
        }
        sp.det.brake_deg = deg;
        sp.braking = 1;
        sp.brake_x = x;
        sp.brake_still = 0;
        sp.brake_t0 = now;
        t_row("SPB", x, sp.target, (long)(deg * 10.0));
        return 1;
    }
    return 0;
}

static int sp_poll(struct sp_fin *f, struct dl_fin *df)   /* T_MUTEX held */
{
    int32_t raw[8], x;
    int n;
    double deg, deff_local = SP_BRAKE_DEFF_INIT;
    uint64_t now;
    struct sp_cfg cfg;

    if (!sp.armed)
        return 0;
    now = raw_us();
    x = t_read(R_XACTUAL);
    deg = (double)(x - sp.x0) * T_DEG;
    if (sp.vel_us > 0 && now > sp.vel_us && now - sp.vel_us >= 8000u) {
        if (now - sp.vel_us <= 200000u) {
            int32_t dx = x >= sp.vel_x ? x - sp.vel_x : sp.vel_x - x;
            double v_meas = (double)dx * T_DEG / ((double)(now - sp.vel_us) * 1e-6);
            sp.vel_ds = sp.vel_ds > 0.0 ? (0.55 * sp.vel_ds + 0.45 * v_meas) : v_meas;
        }
        sp.vel_x = x;
        sp.vel_us = now;
    }
    if (t_tgen != sp.gen || now > sp.deadline_us) {
        if (sp.braking) {
            if (t_tgen == sp.gen) {
                t_write(R_RAMPMODE, 0);
                if (t_read(R_XTARGET) == sp.target)
                    t_write(R_VMAX, (int32_t)sp.vmax_restore);
            }
            sp.braking = 0;
        }
        sp.sensor_lost = 1;    /* cancelled or incomplete release */
        sp_fill_dl(df);
        sp.armed = 0;
        sp_live_ds10 = 0;
        sp.await_s2 = 0;
        return 0;
    }

    if (sp.braking) {
        if (x == sp.brake_x)
            sp.brake_still++;
        else {
            sp.brake_x = x;
            sp.brake_still = 0;
        }
        if (sp.brake_still >= 2 || (now - sp.brake_t0 > 400000u && t_read(R_VACTUAL) == 0) ||
            now - sp.brake_t0 > 1200000u) {
            double dps = 0;
            uint32_t ax = xm_axis(&dps);
            int32_t actual = x - sp.x0;
            if (actual < 0) actual = 0;
            if (actual > 19911) actual = 19911;
            if (!ax) {
                /* The original full target is still installed. Resume towards it. */
                t_write(R_RAMPMODE, 0);
                t_write(R_VMAX, (int32_t)sp.vmax_restore);
                sp.braking = 0;
                /* Keep the attempted stop visible as STOP_NOT_APPLIED. */
                return 1;
            }
            t_write(R_XTARGET, x);
            t_write(R_RAMPMODE, 0);
            t_write(R_VMAX, (int32_t)sp.vmax_restore);
            *(volatile int32_t *)(uintptr_t)(ax + SG_AX_POS_STEPS) = actual;
            sp_short_steps = actual;
            if (sp.await_s2)
                sp_short_s2_skip = 1;
            __sync_synchronize();
            sp_short_pend = 1;
            t_row("SPS", x, sp.target, (long)actual);
            sp_fill_fin(f, 1, 1, (double)actual * T_DEG);
            sp_fill_dl(df);
            sp.braking = 0;
            sp.armed = 0;
            sp_live_ds10 = 0;
            sp.await_s2 = 0;
            return 0;
        }
        return 1;
    }

    pthread_mutex_lock(&t_lock);
    if (sp_idle) {
        sp_idle = 0;
        sp_nh = 0;
        sp_saved_n = 0;
        sp_saved_sum = 0.0;
    }
    if (ta_active_locked() && !sl.active) {
        cfg = sp.cfg;
        cfg.snap = sp.cfg.snap && sp_cfg.snap;
    } else {
        cfg = sp_cfg;
        sp.cfg = cfg;
    }
    deff_local = sp_deff;
    pthread_mutex_unlock(&t_lock);

    n = sg_hist_since(&sp.pos0, raw, 8, &sp.last_sample_us);
    uint64_t gauge_now = now_us();
    uint64_t timeout = sg_change_timeout_us(sp.det.nrise >= 4 ? 40 : 5);
    if (n < 0 || (gauge_now >= sp.last_sample_us && gauge_now - sp.last_sample_us > timeout)) {
        sp.sensor_lost = 1;
        sp.active = 0;
    }
    if (cfg.auto_min && sglayer_seq() != sp.geom_seq) {
        struct lp_geom lg;
        if (sglayer_geom_ex(&lg, 0)) {
            struct sp_geom next;
            sp_geom_from_layer(&next, &lg);
            sp_det_next_geom(&sp.det, &cfg, &next);
            sp.geom_seq = lg.seq;
        }
    }
    if (!sp.sensor_lost) {
        if (sp.active && !sp.det.full_stroke && !sp.det.triggered && !sp.braking && sp.det.vfast_fired) {
            double v_ds = sp.vel_ds;
            if (v_ds < 5.0 || v_ds > 160.0)
                v_ds = sp.cur_vmax_ds * 0.927;
            if (v_ds < 5.0 || v_ds > 160.0)
                v_ds = sp.cur_vmax_ds;
            sp.brake_v_ds = v_ds;
            sp.det.brake_lead = sp_brake_lead_deg(v_ds, deff_local);
        } else {
            sp.det.brake_lead = 0.0;
        }
        for (int i = 0; i < n; i++) {
            double fg = -((double)raw[i] - sp.det.base_raw) / sp.det.k;
            sp.det.defer_events = i + 1 < n || sp.det.n == 0;
            int ev = sp_det_feed(&sp.det, &cfg, (double)raw[i], deg);
            sgcurve_feed(&sp.cacc, fg, deg);
            if (sp_handle_ev(ev, x, deg, now))
                return 1;
        }
        /* Optional final 12 deg high-speed snap-off burst before Dynamic Tilt braking
         * (works with Dynamic Lift vfast OR 2-stage release stage-2 speed when Dynamic Lift is off).
         * Suppressed while a live secondary pull (sec_pull) is active so snap never cancels braking guard. */
        if (sp.active && !sp.det.full_stroke && cfg.snap && sp.det.vfast_fired && !sp.det.triggered && !sp.det.snap_fired &&
            !sp.braking && !sp_det_sec_pull(&sp.det)) {
            uint32_t snap_v = (dl.armed && dl.gen == sp.gen && dl.vfast) ? dl.vfast
                            : (t_sw.pending ? t_sw.v2 : 0);
            if (sp.det.full_auto) {
                /* Never resurrect a skipped or capped S2. Recheck tension at
                 * the actual burst and leave room for the calibrated brake. */
                double rem = sp_det_stop_target(&sp.det, &cfg) - deg;
                double ds = sp_auto_snap_ds(&sp.det, sp.lim_eff, sp.cur_vmax_ds, rem, deff_local);
                snap_v = (uint32_t)(ds / T_DEG);
            }
            if (snap_v) {
                double stop_target = sp_det_stop_target(&sp.det, &cfg);
                if (stop_target < SP_MAX_DEG - SP_STOP_MARGIN && deg >= stop_target - 12.0 && deg < stop_target - 1.0 &&
                    t_read(R_XTARGET) == sp.target) {
                    sp_det_mark_snap(&sp.det);
                    t_sw.pending = 0;
                    t_write(R_VMAX, (int32_t)snap_v);
                    sp.cur_vmax_ds = (double)snap_v * T_DEG;
                    sp_live_ds10 = (int)(sp.cur_vmax_ds * 10.0 + 0.5);
                    sp.det.snap_ds = sp.cur_vmax_ds;
                    sp.det.snap_deg = deg;
                    if (!sp.det.s2_ds) {
                        sp.det.s2_ds = sp.cur_vmax_ds;
                        sp.det.s2_deg = deg;
                    }
                    dl.switched = 1;
                    t_row("SNB", x, sp.target, (long)snap_v);
                }
            }
        }
        if (sp_handle_ev(sp_det_angle(&sp.det, &cfg, deg), x, deg, now))
            return 1;
    }

    if (x == sp.target) {
        if (sp.await_s2)
            return 1;                  /* wait for sequential stage 2 or deadline_us */
        if (sp.det.n == 1) {
            sp.sensor_lost = 1;
            sp.active = 0;
        }
        sp_fill_fin(f, sp.active, 0, SP_MAX_DEG);
        sp_fill_dl(df);
        sp.armed = 0;
        sp_live_ds10 = 0;
        return 0;
    }
    return 1;
}

static void sgtilt_det_ignore(void)
{
    pthread_mutex_lock(&t_lock);
    sp_df.ignored = 1;
    sp_df.state = 3;
    pthread_mutex_unlock(&t_lock);
}

static void det_pause_failed(int layer1)
{
    int notify = 0;
    pthread_mutex_lock(&t_lock);
    if (sp_df.state == 2 && sp_df.pause_layer == layer1) {
        sp_df.state = 1;
        sp_df.pause_failed = 1;
        sp_df.auto_paused = 0;
        notify = 1;
    }
    pthread_mutex_unlock(&t_lock);
    if (notify)
        alert_add(9, "detach", "Auto-pause delivery failed", "Check printer status and pause manually if needed.");
}

static void det_req_pause(int layer1, const char *rule)
{
    char path[160], line[96];
    int n = snprintf(line, sizeof line, "pause %d %s %ld %ld\n", layer1,
                     (rule && *rule) ? rule : "detach", (long)time(NULL), (long)s_start_wall);
    snprintf(path, sizeof path, "%s/det_pause.req", sg_livedir);
    if (SG_READONLY || !s_active || !s_start_wall || n <= 0 || n >= (int)sizeof line ||
        !write_small(path, line, n))
        det_pause_failed(layer1);
}

/* Check only the current job's failed delivery, never infer pause from a sent request. */
static void det_pause_check(void)
{
    char path[160], buf[64], expected[64];
    pthread_mutex_lock(&t_lock);
    int layer = sp_df.state == 2 ? sp_df.pause_layer : 0;
    pthread_mutex_unlock(&t_lock);
    if (!layer)
        return;
    snprintf(path, sizeof path, "%s/det_pause.failed", sg_livedir);
    if (read_small(path, buf, sizeof buf) > 0) {
        snprintf(expected, sizeof expected, "%ld %d", (long)s_start_wall, layer);
        if (!strcmp(buf, expected))
            det_pause_failed(layer);
        unlink(path);
    }
}

static void sp_finish(const struct sp_fin *f)   /* no SPI lock held */
{
    struct sp_fin fo = *f;
    fo.visc_idx = 0.0;
    fo.visc_tail_ms = 0;
    fo.s1_ms = 0u;
    fo.s1_pk = 0.0;
    fo.cpl_w_ms = 0u;
    sgcpl_last_s1_stats(&fo.s1_ms, &fo.s1_pk, &fo.cpl_w_ms);
    double squish_g = 0.0, squish_hold_g = -1.0, wait_s = 0.0, ema_s = 0.0;
    int wait_max = 0, vat_on_tmp = 1, det_mode = 1, det_beep = 0, det_ev = 0, bot_layers = 5;
    int df_wrule = 0, df_prule = 0, dl_throttling = 0;
    int suc_alert = 0, suc_tk = 0, suc_prot = 1, sensor_alert = 0, w_pks = 0, wave_valid;
    double suc_cav = 0.0, suc_st = 0.0, suc_sq = 0.0, suc_w = 0.0;
    fo.wait_nbins = sgwait_last_result(fo.layer, &squish_g, &squish_hold_g, &wait_s,
                                       &ema_s, &wait_max, &w_pks, fo.wait_bins, &wave_valid);
    if (!wave_valid) {
        /* Missing Wait data cannot establish a vented cup or a viscosity baseline. */
        wait_s = 0.0;
        wait_max = 0;
    }
    fo.squish_g = squish_g;
    fo.wait_ms = (wave_valid && wait_s > 0.0) ? (uint32_t)(wait_s * 1000.0 + 0.5) : fo.cpl_w_ms;
    fo.expo_ms = sgwait_last_expo_ms(fo.layer);
    sgvat_get_cfg(&vat_on_tmp, &det_mode, &det_beep);
    if (access(DET_DIS, F_OK) == 0)
        det_mode = 0;
    if (w_ok) {
        uintptr_t P = HW(SG_PPTR);
        if (P && !(P & 3)) {
            sgexpo_eff_layers(P, &bot_layers, NULL);
        }
    }
    pthread_mutex_lock(&t_lock);
    fo.ret_ms = sp_last_ret_ms;
    sp_lt_w_ms = fo.wait_ms;
    sp_lt_e_ms = fo.expo_ms;
    sp_lt_p_ms = fo.peel_ms;
    sp_lt_r_ms = fo.ret_ms;
    if (!wave_valid || !fo.sensor_ok)
        ta_st.slow_tail = 0.0;
    {
        int auto_on = ta_active_locked();
        int eff_lim = auto_on ? (fo.lim_eff > 0 ? fo.lim_eff : ta_st.lim_eff) : dl_cfg.limit;
        int eff_dl = dl_cfg.on || auto_on;
        int delicate_auto = auto_on && sgauto_stress_g(&ta_cfg) <= 340;
        dl_throttling = (eff_dl && (dl_ctl.f < (delicate_auto ? 0.95 : 0.90) ||
                        (eff_lim > 0 && fo.peak_g >= (delicate_auto ? 0.55 : 0.65) * (double)eff_lim))) ? 1 : 0;
    }
    fo.suction = sp_suc.state;
    if (fo.sensor_ok) {
        int in_r = ((fo.auto_flags & SGAUTO_F_RAFT) || (fo.cfg.base_layers > 0 && fo.layer <= fo.cfg.base_layers)) ? 1 : 0;
        int zok = 0;
        double z_now = zm_now_mm(&zok), z0 = 0.0;
        double z_mm = (zok && zm_zero_mm(&z0) && z_now >= z0 - 0.5) ? (z_now - z0) : -1.0;
        if (fo.geom_valid)
            fo.suction = sp_suc_update(&sp_suc, fo.layer, fo.cfg.base_layers,
                               fo.cm2, fo.max_isl_cm2, fo.max_cav_cm2, fo.tot_cav_cm2,
                               fo.peak_g, fo.peak_min, squish_g, wait_s, ema_s, wait_max);
        /* Always-on Squish Viscosity Index (runs in both Manual and Full Auto) */
        if (wave_valid)
            sgauto_update_viscosity_ex(&ta_st, in_r, z_mm, fo.cm2, fo.max_isl_cm2, fo.suction,
                                       squish_g, squish_hold_g, wait_s,
                                       fo.wait_nbins > 0 ? fo.wait_bins : NULL, fo.wait_nbins,
                                       fo.geom_valid ? fo.chord_mm : 0.0);
        fo.visc_idx = ta_st.visc_n > 0 ? ta_st.visc_idx : 0.0;
        fo.visc_tail_ms = ta_st.visc_n > 0 ? (int)(ta_st.visc_tail_ms + 0.5) : 0;
        if (fo.auto_flags & SGAUTO_F_ON)
            sgauto_update_feedback(&ta_st, (fo.auto_flags & SGAUTO_F_RAFT) ? 1 : 0, fo.kind,
                               fo.cm2 > 0.05 ? 1 : 0, fo.cm2, fo.max_isl_cm2,
                               fo.geom_deg, fo.sep_deg, fo.reb_lost || fo.pull_guard, fo.suction,
                               0.0, -1.0, 0.0);
        {
            sgcurve_finish(&sp_curve, &fo.cacc, fo.layer, in_r, fo.cm2, fo.peak_g, w_pks);
            if (!in_r && (sp_curve.flags & (SGCURVE_F_SHAPE_SHIFT | SGCURVE_F_WORK_DROP | SGCURVE_F_CHATTER)))
                dl_ctl_hold_ramp(&dl_ctl, (sp_curve.flags & (SGCURVE_F_SHAPE_SHIFT | SGCURVE_F_WORK_DROP)) ? 4 : 2);
            if ((fo.auto_flags & SGAUTO_F_ON) && !in_r && ta_active_locked()) {
                int abnormal = fo.pull_guard || (sp_curve.flags & (SGCURVE_F_SHAPE_SHIFT | SGCURVE_F_WORK_DROP));
                sgauto_release_result(&ta_st, fo.start_ds, abnormal,
                                      fo.cacc.n >= 4 && !fo.unstable && fo.kind >= 0 && fo.kind < 2);
            }
            if (fo.auto_flags & SGAUTO_F_ON)
                sgauto_update_wave_valid(&ta_st, in_r, sp_curve.flags, fo.cacc.n >= 10, wave_valid);
            fo.work_gdeg = sp_curve.work_gdeg;
            fo.chatter_g = sp_curve.chatter_g;
            fo.plateau_deg = sp_curve.plateau_deg;
            fo.shape_r = sp_curve.shape_r;
            fo.wait_peaks = sp_curve.wait_peaks;
            fo.curve_flags = sp_curve.flags;
            fo.cur_nbins = sp_curve.cur_nbins;
            for (int i = 0; i < sp_curve.cur_nbins && i < SGCURVE_BINS; i++)
                fo.cur_bins[i] = (int)(sp_curve.cur_bins[i] + 0.5);
        }
    }
    if (!fo.sensor_ok) {
        sp_curve.valid = 0;
        if (fo.auto_flags & SGAUTO_F_ON)
            sgauto_update_wave_valid(&ta_st, 0, 0, 0, 0);
    }
    if (fo.sensor_ok && fo.suction == 2 && !sp_suc.alerted) {
        sp_suc.alerted = 1;
        suc_alert = 1;
        suc_tk = sp_suc.trigger_kind;
        suc_prot = (dl_cfg.suction || ta_active_locked()) ? 1 : 0;
        suc_cav = sp_suc.first_cav;
        suc_st = sp_suc.first_stress;
        suc_sq = sp_suc.first_sq;
        suc_w = sp_suc.first_wait;
    }
    if (fo.sensor_ok) {
        det_ev = sp_det_fail_update(&sp_df, det_mode, fo.layer, bot_layers, fo.kind,
                                    fo.peak_g, fo.peak_min, fo.sep_deg, fo.geom_deg,
                                    fo.gate_deg, fo.reb_end, fo.cm2, fo.max_isl_cm2,
                                    fo.suction, dl_throttling, squish_g, squish_hold_g);
    } else if (det_mode > 0 && !sp_sensor_alerted) {
        sp_sensor_alerted = 1;
        sensor_alert = 1;
    }
    fo.det_st = sp_df.state;
    df_wrule = sp_df.first_rule;
    df_prule = sp_df.pause_rule ? sp_df.pause_rule : sp_df.first_rule;
    if (sp_nh == SP_HIST) {
        memmove(sp_hist, sp_hist + 1, (SP_HIST - 1) * sizeof sp_hist[0]);
        sp_nh = SP_HIST - 1;
    }
    sp_hist[sp_nh].tilt_reason = fo.tilt_reason;
    sp_hist[sp_nh].layer = fo.layer;
    sp_hist[sp_nh].active = fo.active;
    sp_hist[sp_nh].shortened = fo.shortened;
    sp_hist[sp_nh].snap_fired = fo.snap_ds > 0.0;
    sp_hist[sp_nh].zones = fo.zones;
    sp_hist[sp_nh].geom_deg = fo.geom_deg;
    sp_hist[sp_nh].gate_deg = fo.gate_deg;
    sp_hist[sp_nh].stop_deg = fo.stop_deg;
    sp_hist[sp_nh].saved_deg = fo.saved_deg;
    sp_hist[sp_nh].cm2 = fo.cm2;
    sp_hist[sp_nh].ymax = fo.ymax;
    sp_hist[sp_nh].peak_g = fo.peak_g;
    sp_hist[sp_nh].sep_deg = fo.sep_deg;
    sp_nh++;
    if (fo.shortened) {
        sp_saved_sum += fo.saved_deg;
        sp_saved_n++;
        if (fo.trig_deg > 0.0 && fo.stop_deg > fo.trig_deg)
            sp_deff = sp_brake_deff_update(sp_deff, fo.brake_v_ds, fo.stop_deg - fo.trig_deg);
    }
    pthread_mutex_unlock(&t_lock);
    if (suc_alert) {
        char msg[96], raw[104];
        snprintf(msg, sizeof msg, "Suction cup detected at layer %d (%.1f cm2 closed cavity)", fo.layer, suc_cav);
        if (suc_tk == 3)
            snprintf(raw, sizeof raw, "High peel stress (%.0f g/cm2) & squish (%.0f g, %.1fs). %s",
                     suc_st, suc_sq, suc_w, suc_prot ? "Protection slowing peel." : "Protection is OFF.");
        else if (suc_tk == 2)
            snprintf(raw, sizeof raw, "High hydraulic squish (%.0f g, %.1fs settle). %s",
                     suc_sq, suc_w, suc_prot ? "Protection slowing peel." : "Protection is OFF.");
        else
            snprintf(raw, sizeof raw, "Elevated peel stress (%.0f g/cm2). %s",
                     suc_st, suc_prot ? "Protection slowing peel." : "Protection is OFF.");
        alert_add(10, "suction", msg, raw);
    }
    if (sensor_alert) {
        char msg[96], raw[104];
        snprintf(msg, sizeof msg, "Force sensor signal lost/frozen at layer %d", fo.layer);
        snprintf(raw, sizeof raw, "Dynamic Tilt fell back to full 140 deg stroke; detachment guard skipped.");
        alert_add(8, "sensor", msg, raw);
    }
    if (det_ev) {
        char msg[96], raw[104];
        if (det_ev & SP_DET_EV_PAUSE) {
            const char *rn = sp_det_rule_name(df_prule);
            const char *rh = sp_det_rule_human(df_prule);
            snprintf(msg, sizeof msg, "Auto-pause requested — possible detachment at layer %d", fo.layer);
            snprintf(raw, sizeof raw, "%s (%.0f g on %.1f cm2). Inspect the build plate and FEP film.",
                     rh, fo.peak_g, fo.cm2);
            alert_add(9, "detach", msg, raw);
            if (det_beep)
                sgbeep(250, 150, 3);
            det_req_pause(fo.layer, rn);
        } else if (det_ev & SP_DET_EV_WARN) {
            const char *rh = sp_det_rule_human(df_wrule);
            snprintf(msg, sizeof msg, "Print may have detached at layer %d", fo.layer);
            snprintf(raw, sizeof raw, "%s (%.0f g on %.1f cm2). Check the build plate and FEP film.",
                     rh, fo.peak_g, fo.cm2);
            alert_add(8, "detach", msg, raw);
            if (det_beep)
                sgbeep(120, 120, 2);
        }
    }
    tcsv_peel_note(&fo);
    sp_log_csv(&fo);
}

static void tc_sync_n(int n);

static void sgtilt_peel_cmd(const char *c, char *res, size_t len)
{
    double v[9];
    int n;
    struct sp_cfg nc;
    if (!t_ok || !h_ok || access(SP_DIS, F_OK) == 0) {
        snprintf(res, len, "error: Dynamic Tilt unavailable");
        return;
    }
    if (strcmp(c, "auto 0") == 0 || strcmp(c, "auto 1") == 0) {
        char path[160];
        int on = c[5] == '1';
        snprintf(path, sizeof path, "%s/%s", sg_csvdir, SP_AUTO_FILE);
        if (!write_small(path, on ? "1\n" : "0\n", 2)) {
            snprintf(res, len, "error: could not save the setting");
            return;
        }
        pthread_mutex_lock(&t_lock);
        sp_cfg.auto_min = on;
        pthread_mutex_unlock(&t_lock);
        snprintf(res, len, "ok: Dynamic Tilt minimum %s", on ? "follows the part size" : "fixed");
    } else if (strncmp(c, "set ", 4) == 0) {
        n = parse_nums(c + 4, v, 9);
        if (n == 6 || n == 7) {
            /* 6/7-field command: "peel set ON MIN BASE_LAYERS FOLLOW REBOUND VIS [SNAP]" */
            nc.on = (int)v[0];
            nc.min_deg = (int)v[1];
            nc.base_deg = 140;
            nc.base_layers = (int)v[2];
            nc.win_deg = v[3];
            nc.rebound_pct = v[4];
            nc.band_g = 0.0;
            nc.vis_mode = (int)v[5];
            nc.geom_pct = 100;
            if (n == 7)
                nc.snap = (int)v[6];
            else {
                pthread_mutex_lock(&t_lock);
                nc.snap = sp_cfg.snap;
                pthread_mutex_unlock(&t_lock);
            }
        } else if (n == 8 || n == 9) {
            /* Legacy 8/9-field command compatibility (snapshots & older scripts) */
            nc.on = (int)v[0];
            nc.min_deg = (int)v[1];
            nc.base_deg = 140;
            nc.base_layers = (int)v[3];
            nc.win_deg = v[4];
            nc.rebound_pct = v[5] < 10.0 ? 35.0 : v[5];
            nc.band_g = 0.0;
            nc.vis_mode = (int)v[7];
            nc.geom_pct = 100;
            pthread_mutex_lock(&t_lock);
            nc.snap = sp_cfg.snap;
            pthread_mutex_unlock(&t_lock);
        } else {
            snprintf(res, len, "error: peel set needs 6 or 7 values");
            return;
        }
        nc.auto_min = 0;
        sp_cfg_clamp(&nc);
        pthread_mutex_lock(&t_lock);
        nc.auto_min = sp_cfg.auto_min;
        sp_cfg = nc;
        pthread_mutex_unlock(&t_lock);
        sp_save(&nc);
        tc_sync_n(nc.base_layers);
        snprintf(res, len, "ok: Dynamic Tilt %s (min %d, base 140 x%d, follow %.0f deg, reb %.0f%%, gate %s, snap %s)",
                 nc.on ? "on" : "off", nc.min_deg, nc.base_layers,
                 nc.win_deg, nc.rebound_pct, nc.vis_mode ? "on" : "off", nc.snap ? "on" : "off");
    } else {
        snprintf(res, len, "error: unknown peel command");
    }
}

static void sgtilt_peel_get(double v[9])
{
    pthread_mutex_lock(&t_lock);
    v[0] = sp_cfg.on;
    v[1] = sp_cfg.min_deg;
    v[2] = sp_cfg.base_deg;
    v[3] = sp_cfg.base_layers;
    v[4] = sp_cfg.win_deg;
    v[5] = sp_cfg.rebound_pct;
    v[6] = sp_cfg.band_g;
    v[7] = sp_cfg.vis_mode;
    v[8] = sp_cfg.snap ? 1 : 0;
    pthread_mutex_unlock(&t_lock);
}

static int sgtilt_peel_json(char *buf, size_t len)
{
    int n, nh, ok = t_ok && h_ok && access(SP_DIS, F_OK) != 0;
    struct sp_cfg c;
    int sn;
    double ssum;
    pthread_mutex_lock(&t_lock);
    c = sp_cfg;
    nh = sp_nh;
    sn = sp_saved_n;
    ssum = sp_saved_sum;
    n = snprintf(buf, len,
                 ",\"peel\":{\"ok\":%d,\"on\":%d,\"min\":%d,\"base\":%d,\"bl\":%d,"
                 "\"win\":%.1f,\"grad\":%.1f,\"band\":%.1f,\"vis\":%d,\"snap\":%d,\"gpct\":%d,\"pmin\":%.1f,\"suc\":%d,\"sn\":%d,\"sav\":%.1f,"
                 "\"auto\":%d,\"full_cm2\":%.1f,\"snap_fired\":%d,\"tilt_reason\":\"%s\",\"lt\":[%u,%u,%u,%u],\"h\":[",
                 ok, c.on, c.min_deg, c.base_deg, c.base_layers,
                 c.win_deg, c.rebound_pct, c.band_g, c.vis_mode, c.snap, c.geom_pct, sg_peel_peakmin(), sp_suc.state, sn, sn > 0 ? ssum / sn : 0.0,
                 c.auto_min, sp_ref_cm2(), nh ? sp_hist[nh - 1].snap_fired : 0, nh ? sp_hist[nh - 1].tilt_reason : "",
                 (unsigned)sp_lt_w_ms, (unsigned)sp_lt_e_ms, (unsigned)sp_lt_p_ms, (unsigned)sp_lt_r_ms);
    for (int i = 0; i < nh && n < (int)len - 96; i++) {
        n += snprintf(buf + n, len - (size_t)n, "%s[%d,%d,%d,%.1f,%.1f,%.1f,%.2f,%.2f,%d,%.1f,%.1f]",
                      i ? "," : "", sp_hist[i].layer, sp_hist[i].active, sp_hist[i].shortened,
                      sp_hist[i].geom_deg, sp_hist[i].gate_deg, sp_hist[i].stop_deg,
                      sp_hist[i].cm2, sp_hist[i].ymax, sp_hist[i].zones,
                      sp_hist[i].peak_g, sp_hist[i].sep_deg);
    }
    pthread_mutex_unlock(&t_lock);
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "]}");
    return n;
}

static int tp_logical_stage(int layer0, double *ret1, double *ret2, double *ret_ang,
                            double *rel1, double *rel2, double *rel_ang);

/* the stock move op for every move, except the stage 2 after a stage 1 */
static int t_move(int idx, int32_t step, uint32_t speed, int wait)
{
    uint64_t ms;
    int fixed = 0;
    int dlc = 0, dlo = 0;              /* Dynamic lift: 1 stage 1 of a pair, 2 a single-stage release, 3 stage 2 of a DL pair; dlo = the same classes for a release that is only watched */
    int seq_s2 = 0, seq_pair_ok = 0, seq_pair_obs = 0, seq_dl_sw = 0;
    uint32_t dl_vfast = 0, dl_vfast_s1 = 0, seq_dl_vfast = 0;
    uint32_t sw_rel_v2 = 0;
    int32_t sw_rel_steps = 0;
    double seq_start_ds = 0.0;
    double l_ret1 = 0.0, l_ret2 = 0.0, l_ret_ang = 0.0;
    double l_rel1 = 0.0, l_rel2 = 0.0, l_rel_ang = 0.0;
    int have_ls = 0;
    int stage2_rapid = 0;
    double tot = 19911.0;

    ms = raw_us() / 1000;
    if (idx != T_IDX || !t_on) {
        if (idx == T_IDX)
            tcsv_note(step, speed, 0, wait, 0);
        t_lock_spi();                  /* a pending switch belongs to an older move */
        if (idx == T_IDX && sp.braking) {
            t_write(R_RAMPMODE, 0);
            sp.braking = 0;
        }
        t_gen++;
        t_sw.pending = 0;
        t_st1.armed = 0;
        t_unlock_spi();
        return ((t_move_fn)(uintptr_t)T_MOVE)(idx, step, speed, wait);
    }
    /* Guard 2-stage return after a shortened Smart Peel release (or stage 2 after stage-1 Smart Peel brake):
     * chitu sends wait=1 with step > 0 (dipping back down), or stage 2 with !wait && step > 0; skip it so
     * stage 2 returns straight to 0 deg. */
    if (sp_short_pend) {
        if ((wait || sp_short_s2_skip) && step > 0) {
            double dps = 0;
            uint32_t ax = xm_axis(&dps);
            if (ax)
                *(volatile int32_t *)(uintptr_t)(ax + SG_AX_POS_STEPS) = sp_short_steps;
            if (!wait)
                sp_short_s2_skip = 0;
            t_lock_spi();
            t_gen++;
            t_tgen++;
            t_sw.pending = 0;
            t_st1.armed = 0;
            t_unlock_spi();
            return 0;
        } else if (!wait && step < 0) {
            sp_short_pend = 0;
            sp_short_s2_skip = 0;
        }
    }
    if (h_ok) {
        tot = (double)HF(DL_MACH + 0x58) / T_DEG;
        if (tot < 5000.0 || tot > 40000.0)
            tot = 19911.0;
    }
    t_lock_spi();
    stage2_rapid = !wait && t_st1.armed && ms - t_st1.ms <= T_ARM_MS;
    if (!stage2_rapid && !wait && step > 0 && sp.armed && sp.braking && sp.await_s2) {
        sp.await_s2 = 0;
        dl.pair_ok = 0;
        dl.pair_obs = 0;
        t_sw.pending = 0;
        t_st1.armed = 0;
        t_unlock_spi();
        return 0;
    }
    if (!stage2_rapid && sg_tilt_seq_s2_match(wait, step, sp.armed, sp.await_s2,
                                              dl.pair_ok || dl.pair_obs, sp.s1_steps, tot)) {
        seq_s2 = 1;
        seq_pair_ok = dl.pair_ok;
        seq_pair_obs = dl.pair_obs;
        seq_dl_sw = dl.switched;
        seq_dl_vfast = dl.vfast;
        seq_start_ds = dl.start_ds;
    }
    t_unlock_spi();
    /* gauge sync: hold the start of a release (a positive move that is not the stage 2 of a release) for the poll clock.
     * NB the chip's XACTUAL is -19911 at rest and 0 at the end of the release (tilt trace ), so the start cannot
     * be told from the position. */
    if (step < -200 && !stage2_rapid) {
        pthread_mutex_lock(&t_lock);
        sp_ret_t0_ms = raw_us() / 1000u;
        pthread_mutex_unlock(&t_lock);
    }
    if (step > 200 && !stage2_rapid && !seq_s2)
        gs_release_delay();
    have_ls = tp_logical_stage(dl_app_layer(), &l_ret1, &l_ret2, &l_ret_ang,
                               &l_rel1, &l_rel2, &l_rel_ang);
    if (dl_ready()) {
        if (seq_s2 && seq_pair_ok) {
            if (!dl.no_baseline) {
                double r2;
                if (ta_active()) {
                    pthread_mutex_lock(&t_lock);
                    r2 = (double)ta_st.rel_s2_ds;
                    pthread_mutex_unlock(&t_lock);
                } else {
                    r2 = (double)speed * T_DEG;
                }
                dl_vfast = seq_start_ds + 0.01 < r2 ? (uint32_t)(r2 / T_DEG + 0.5) : 0;
            }
            if (seq_dl_sw)
                speed = dl_vfast ? dl_vfast : (seq_dl_vfast ? seq_dl_vfast : speed);
            else
                speed = (uint32_t)((seq_start_ds > 1.0 ? seq_start_ds : 10.0) / T_DEG + 0.5);
        } else {
            if (wait && step > 200)
                dlc = 1;
            else if (stage2_rapid && dl.pair_ok)
                dlc = 3;
            else if (!wait && !stage2_rapid && step >= 0.9 * tot && step <= 1.05 * tot)
                dlc = 2;
            if ((dlc == 1 || dlc == 2) && !dl_decide(dlc, &speed, &dl_vfast))
                dlc = 0;
            if (dlc == 1 && !dl.no_baseline) {
                double r2 = 0.0;
                if (ta_active()) {
                    pthread_mutex_lock(&t_lock);
                    r2 = (double)ta_st.rel_s2_ds;
                    pthread_mutex_unlock(&t_lock);
                } else if (have_ls && l_rel2 >= 10.0) {
                    r2 = l_rel2;
                }
                if (r2 > dl.start_ds + 0.01)
                    dl_vfast_s1 = (uint32_t)(r2 / T_DEG + 0.5);
            }
            if (dlc == 3 && !dl.no_baseline) {  /* the stage-2 speed is the fast one, unless the start speed is not lower */
                if (ta_active()) {
                    double r2;
                    pthread_mutex_lock(&t_lock);
                    r2 = (double)ta_st.rel_s2_ds;
                    pthread_mutex_unlock(&t_lock);
                    dl_vfast = dl.start_ds + 0.01 < r2 ? (uint32_t)(r2 / T_DEG + 0.5) : 0;
                } else {
                    dl_vfast = dl.start_ds + 0.01 < speed * T_DEG ? speed : 0;
                }
            }
        }
    }
    /* Full Auto / Manual / Slow Layers 2-stage soft-landing Return (fast -> soft-landing angle -> slow), zero flash writes */
    int ta_ret_sw = 0, ta_ret_pair = 0;
    uint32_t ta_ret_v2 = 0;
    int32_t ta_ret_soft = 0;
    int ret_pair_end = stage2_rapid && t_st1.t1 < t_st1.x0;
    if ((step < -200 || (step < 0 && (ret_pair_end || sp_short_pend))) &&
        !sl.active && dl_watch_ok() && ta_active()) {
        int ret_s1, ret_s2, ret_ang;
        pthread_mutex_lock(&t_lock);
        ret_s1 = ta_st.ret_s1_ds;
        ret_s2 = ta_st.ret_s2_ds;
        ret_ang = ta_st.ret_ang_deg;
        pthread_mutex_unlock(&t_lock);
        ta_ret_soft = (int32_t)((double)ret_ang / T_DEG + 0.5);
        ta_ret_v2 = (uint32_t)((double)ret_s2 / T_DEG + 0.5);
        if (wait && sp_short_pend && sp_short_steps <= ta_ret_soft + 500) {
            speed = ta_ret_v2;
        } else if (wait) {
            speed = (uint32_t)((double)ret_s1 / T_DEG + 0.5);
        } else if (stage2_rapid) {
            speed = ta_ret_v2;
            ta_ret_pair = 1;
        } else if (-step > ta_ret_soft + 500) {
            speed = (uint32_t)((double)ret_s1 / T_DEG + 0.5);
            ta_ret_sw = 1;
        } else {
            speed = ta_ret_v2;
        }
    } else if ((step < -200 || (step < 0 && (ret_pair_end || sp_short_pend))) &&
               !sl.active && dl_watch_ok() && !ta_active()) {
        struct sgman_cfg mc;
        int raft_end = 0, ret_ang = 28;
        double early_t2 = 30.0, base_t2 = (have_ls && l_ret_ang >= 10.0 && l_ret2 >= 10.0) ? l_ret2 : (double)speed * T_DEG, eff_t2;
        int layer1 = dl_app_layer() + 1;
        double tv[13] = {0};
        int tcon = 0, have_tc = sgtilt_tc_get(tv, &tcon);
        pthread_mutex_lock(&t_lock);
        mc = man_cfg;
        if (mc.raft_auto)
            raft_end = man_st.raft_end_layer;
        else
            raft_end = sp_cfg.base_layers;
        if (have_tc) {
            if (tv[2] >= 10.0 && tv[2] <= 144.0)
                early_t2 = tv[2];
            if (tv[11] >= 10.0 && tv[11] <= 60.0)
                ret_ang = (int)tv[11];
        }
        pthread_mutex_unlock(&t_lock);
        eff_t2 = base_t2;
        if (mc.raft_ramp > 0 && raft_end > 0 && layer1 > raft_end && layer1 <= raft_end + mc.raft_ramp) {
            double ramp = (double)(layer1 - raft_end) / (double)(mc.raft_ramp + 1);
            double blended = early_t2 + ramp * (eff_t2 - early_t2);
            if (blended < eff_t2)
                eff_t2 = blended;
        }
        if (mc.ret_squish > 0) {
            double last_sq = sgwait_last_squish_g();
            if (last_sq > (double)mc.ret_squish)
                eff_t2 *= sgauto_clampd((double)mc.ret_squish / last_sq, 0.35, 1.0);
        }
        if (eff_t2 < 14.0)
            eff_t2 = 14.0;
        if (!wait && !stage2_rapid) {
            ta_ret_sw = sg_tilt_sw_return(step, speed, have_ls ? l_ret1 : 0.0,
                                          have_ls ? l_ret_ang : 0.0, eff_t2, (double)ret_ang,
                                          T_DEG, &speed, &ta_ret_v2, &ta_ret_soft);
        } else if (eff_t2 + 0.5 < (double)speed * T_DEG) {
            ta_ret_soft = (int32_t)((double)ret_ang / T_DEG + 0.5);
            ta_ret_v2 = (uint32_t)(eff_t2 / T_DEG + 0.5);
            if (wait && sp_short_pend && sp_short_steps <= ta_ret_soft + 500)
                speed = ta_ret_v2;
            else if (stage2_rapid) {
                speed = ta_ret_v2;
                ta_ret_pair = 1;
            }
        }
    } else if ((step < -200 || (step < 0 && (ret_pair_end || sp_short_pend))) &&
               sl.active && dl_watch_ok() && !wait && !stage2_rapid && have_ls) {
        ta_ret_sw = sg_tilt_sw_return(step, speed, l_ret1, l_ret_ang, l_ret2, 0.0,
                                      T_DEG, &speed, &ta_ret_v2, &ta_ret_soft);
    }
    if (!dlc && !seq_s2 && dl_watch_ok()) {
        if (wait && step > 200)
            dlo = dl_observe(speed) ? 1 : 0;
        else if (stage2_rapid && dl.pair_obs)
            dlo = 3;
        else if (!wait && !stage2_rapid && step >= 0.9 * tot && step <= 1.05 * tot) {
            if (have_ls)
                sg_tilt_sw_release(step, l_rel1, l_rel2, l_rel_ang, T_DEG,
                                   &speed, &sw_rel_v2, &sw_rel_steps);
            dlo = dl_observe(speed) ? 2 : 0;
        }
    }
    tcsv_note(step, speed, ta_ret_sw ? ta_ret_v2 : (sw_rel_v2 ? sw_rel_v2 : dl_vfast), wait, seq_s2);
    t_lock_spi();                      /* the stock op takes it itself: released before */
    if (sp.braking) {
        t_write(R_RAMPMODE, 0);
        sp.braking = 0;
    }
    t_gen++;
    t_sw.pending = 0;
    if (!wait && t_st1.armed && ms - t_st1.ms <= T_ARM_MS) {
        int32_t x = t_read(R_XACTUAL);
        int32_t t2 = sg_tilt_pair_target(t_st1.x0, t_st1.t1, step, t_st1.return_stroke);
        int rebased = (t2 != t_st1.t1 + step);
        int dir = t_st1.t1 >= t_st1.x0 ? 1 : -1;
        int32_t lead = (int32_t)(t_lead_deg / T_DEG);
        t_tgen++;
        t_write(R_XTARGET, t2);        /* VMAX stays stage 1's for now */
        t_write(R_TZEROW, T_TZW_STOCK);
        if (dlo == 3 || dlc == 3) {
            if (sp.armed && sp.await_s2) {
                double rem_deg = (double)(t2 >= x ? t2 - x : x - t2) * T_DEG;
                double v_est = dl.start_ds > 1.0 ? dl.start_ds : 10.0;
                sp.gen = t_tgen;
                sp.target = t2;
                sp.await_s2 = 0;
                sp.vmax_restore = (dlc == 3 && dl_vfast) ? dl_vfast : speed;
                sp.deadline_us = raw_us() + (uint64_t)((rem_deg / v_est * 1.5 + 2.0) * 1e6);
                if (dl.armed) {
                    dl.gen = t_tgen;
                    dl.target = t2;
                    if (dlc == 3)
                        dl.vfast = dl_vfast;
                }
            } else if (dlo == 3) {     /* only watched: the stock two-stage handling below stays as it is */
                dl_arm(t_st1.x0, t2, 0);
                sp_arm(t_st1.x0, t2, speed);
            } else {
                dl_arm(t_st1.x0, t2, dl_vfast);
                sp_arm(t_st1.x0, t2, dl_vfast ? dl_vfast : speed);
            }
        }
        if (dlc == 3) {                /* Dynamic lift: the switch comes from the separation, not from the angle */
            t_row("DL2", x, t2, (long)dl_vfast);
        } else if (rebased || (ta_ret_pair && dir < 0 && t_st1.x0 - t2 <= ta_ret_soft + 500) ||
                   step == 0 || (step > 0 ? 1 : -1) != dir ||
            (x - (t_st1.t1 - dir * lead)) * dir >= 0) {
            t_write(R_VMAX, (int32_t)speed);   /* rebased after pause stop (VMAX=0), reversing, or angle passed: now */
            if (dlo == 3 && dir > 0) {
                sp.det.s2_ds = speed * T_DEG;
                sp.det.s2_deg = (x - sp.x0) * T_DEG;
            }
            t_row("S2N", x, t2, (long)speed);
        } else {
            int32_t sw_t1 = t_st1.t1;
            if (ta_ret_pair && dir < 0)
                sw_t1 = t2 + ta_ret_soft;
            t_sw.pending = 1;
            t_sw.gen = t_gen;
            t_sw.v2 = speed;
            t_sw.t1 = sw_t1;
            t_sw.t2 = t2;
            t_sw.lead = lead;
            t_sw.dir = dir;
            t_sw.deadline_us = raw_us() + 2000000u +
                2u * (uint64_t)((double)((sw_t1 - x) * dir > 0 ? (sw_t1 - x) * dir : 1) / t_st1.v1 * 1e6);
            t_row("S2", x, t2, (long)speed);
        }
        t_tr.target = t2;
        fixed = 1;
    } else if (!seq_s2) {
        t_tgen++;
    }
    t_st1.armed = 0;
    t_unlock_spi();
    if (!fixed)
        ((t_move_fn)(uintptr_t)T_MOVE)(idx, step, speed, wait);
    t_lock_spi();
    if (!fixed) {
        int32_t tg = t_read(R_XTARGET);
        if (wait) {                    /* stage 1: keep its target */
            t_st1.armed = 1;
            t_st1.t1 = tg;
            t_st1.x0 = tg - step;
            t_st1.v1 = speed ? speed : 1;
            t_st1.ms = ms;
            /* Snapshot before the next move clears sp_short_pend. A pause
             * may already have changed H_PSTATE by the second call. */
            t_st1.return_stroke = 0;
            if (step < 0 && h_ok && s_active) {
                double full = (double)HF(DL_MACH + 0x58) / T_DEG;
                if (full >= 5000 && full <= 40000)
                    t_st1.return_stroke = sp_short_pend ? sp_short_steps : (int32_t)full;
            }
            if (dlc == 1 || dlo == 1) {
                double v_est = dl.start_ds > 1.0 ? dl.start_ds : 10.0;
                dl_arm(tg - step, tg, dlc == 1 ? dl_vfast_s1 : 0);
                sp_arm(tg - step, tg, (dlc == 1 && dl_vfast_s1) ? dl_vfast_s1 : speed);
                sp.await_s2 = 1;
                sp.s1_steps = step;
                sp.deadline_us = raw_us() + (uint64_t)((140.0 / v_est * 1.5 + 3.0) * 1e6);
            }
        } else if (seq_s2) {
            if (sp.armed && sp.await_s2 && dl.armed) {
                double rem_deg = (double)(step > 0 ? step : 1) * T_DEG;
                double v_est = (double)speed * T_DEG;
                if (v_est < 1.0)
                    v_est = 10.0;
                t_tgen++;
                sp.gen = t_tgen;
                dl.gen = t_tgen;
                sp.target = tg;
                dl.target = tg;
                sp.await_s2 = 0;
                sp.cur_vmax_ds = (double)speed * T_DEG;
                sp_live_ds10 = (int)(sp.cur_vmax_ds * 10.0 + 0.5);
                sp.vmax_restore = (seq_pair_ok && dl_vfast) ? dl_vfast : speed;
                sp.deadline_us = raw_us() + (uint64_t)((rem_deg / v_est * 1.5 + 2.0) * 1e6);
                if (seq_pair_ok && dl_vfast)
                    dl.vfast = dl_vfast;
                if (seq_pair_obs) {
                    sp.det.s2_ds = (double)speed * T_DEG;
                    sp.det.s2_deg = (double)(tg - step - sp.x0) * T_DEG;
                }
                t_row(seq_pair_ok ? "DLS" : "S2S", tg - step, tg, (long)speed);
            }
        } else if (dlc == 2) {
            dl_arm(tg - step, tg, dl_vfast);
            sp_arm(tg - step, tg, dl_vfast ? dl_vfast : speed);
        } else if (dlo == 2) {
            dl_arm(tg - step, tg, 0);
            sp_arm(tg - step, tg, sw_rel_v2 ? sw_rel_v2 : speed);
            if (sw_rel_v2 && sw_rel_steps > 0 && sw_rel_steps < step) {
                int32_t x0 = tg - step;
                int32_t sw_t1 = x0 + sw_rel_steps;
                int32_t lead = (int32_t)(t_lead_deg / T_DEG);
                uint32_t v1 = speed ? speed : 1;
                t_st1.v1 = v1;
                t_sw.pending = 1;
                t_sw.gen = t_gen;
                t_sw.v2 = sw_rel_v2;
                t_sw.t1 = sw_t1;
                t_sw.t2 = tg;
                t_sw.lead = lead;
                t_sw.dir = 1;
                t_sw.deadline_us = raw_us() + 2000000u +
                    2u * (uint64_t)((double)(sw_t1 > x0 ? sw_t1 - x0 : 1) / (double)v1 * 1e6);
                t_row("RL2", x0, tg, (long)sw_rel_v2);
            }
        } else if (ta_ret_sw) {
            int32_t x0 = tg - step;
            int32_t sw_t1 = tg + ta_ret_soft;
            int32_t lead = (int32_t)(t_lead_deg / T_DEG);
            uint32_t v1 = speed ? speed : 1;
            t_st1.v1 = v1;
            t_sw.pending = 1;
            t_sw.gen = t_gen;
            t_sw.v2 = ta_ret_v2;
            t_sw.t1 = sw_t1;
            t_sw.t2 = tg;
            t_sw.lead = lead;
            t_sw.dir = -1;
            t_sw.deadline_us = raw_us() + 2000000u +
                2u * (uint64_t)((double)(x0 > sw_t1 ? x0 - sw_t1 : 1) / (double)v1 * 1e6);
            t_row("AR2", x0, tg, (long)ta_ret_v2);
        }
        t_row(wait ? "S1" : "M", tg - step, tg, (long)speed);
        t_tr.target = tg;
    }
    dl.pair_ok = dlc == 1;             /* the next call (stage 2) belongs to this pair */
    dl.pair_obs = dlo == 1;
    if (t_tracing && !t_tr.active) {
        t_tr.active = 1;
        t_tr.t0_us = raw_us();
        t_tr.still = 0;
        t_tr.last_x = 0x7fffffff;
    }
    t_unlock_spi();
    pthread_mutex_lock(&t_lock);
    t_stat.n2 += fixed;
    t_kick = 1;
    pthread_cond_signal(&t_cond);
    pthread_mutex_unlock(&t_lock);
    sg_wake_sample();
    return 0;
}

static void t_flush(void)
{
    static char out[sizeof t_tbuf];
    int n;
    t_lock_spi();                      /* the rows are written under it */
    n = t_tlen;
    memcpy(out, t_tbuf, (size_t)n);
    t_tlen = 0;
    t_unlock_spi();
    if (n <= 0)
        return;
    if (t_tfd < 0) {
        char path[192], ts[32];
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(ts, sizeof ts, "%Y%m%d_%H%M%S", &tm);
        snprintf(path, sizeof path, "%s/tilt_%s.csv", sg_csvdir, ts);
        mkdir(sg_csvdir, 0755);
        t_tfd = real_open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
        if (t_tfd >= 0)
            real_write(t_tfd, "ms,ev,x,a,b\n", 12);
    }
    if (t_tfd >= 0)
        real_write(t_tfd, out, (size_t)n);
}

struct t_wait_hint {
    int event_wait;
    unsigned pos;
    unsigned wake_seq;
};

/* one poll: the pending VMAX switch and the trace sample. 1 = still busy */
static int t_poll(struct t_wait_hint *wh)
{
    int busy = 0, done = 0, give = 0, cancel = 0;
    double sw_deg = 0, late_ms = 0;
    struct dl_fin dlf = {0};
    struct sp_fin spf = {0};
    uint64_t now;
    if (wh) {
        wh->event_wait = 0;
        wh->pos = 0;
        wh->wake_seq = 0;
    }
    t_lock_spi();
    now = raw_us();
    if (t_sw.pending) {
        int32_t x = t_read(R_XACTUAL);
        if (t_sw.gen != t_gen) {
            t_sw.pending = 0;
            cancel = 1;
        } else if ((x - (t_sw.t1 - t_sw.dir * t_sw.lead)) * t_sw.dir >= 0) {
            if (t_read(R_XTARGET) == t_sw.t2) {
                t_write(R_VMAX, (int32_t)t_sw.v2);
                if (sp.armed && t_sw.dir > 0) {
                    sp.cur_vmax_ds = (double)t_sw.v2 * T_DEG;
                    sp_live_ds10 = (int)(sp.cur_vmax_ds * 10.0 + 0.5);
                    sp.det.s2_ds = sp.cur_vmax_ds;
                    sp.det.s2_deg = (x - sp.x0) * T_DEG;
                }
                done = 1;
                sw_deg = x * T_DEG;
                late_ms = (double)((x - t_sw.t1) * t_sw.dir) * 1000.0 /
                          (t_st1.v1 ? t_st1.v1 : 1);
                t_row("SW", x, t_sw.t2, (long)t_sw.v2);
            } else {
                cancel = 1;
                t_row("CX", x, t_read(R_XTARGET), 0);
            }
            t_sw.pending = 0;
        } else if (now > t_sw.deadline_us) {
            t_sw.pending = 0;
            give = 1;
            t_row("GV", x, t_sw.t2, 0);
        }
        busy |= t_sw.pending;
    }
    if (t_tr.active) {
        int32_t x = t_read(R_XACTUAL);
        t_row("P", x, t_tr.target, 0);
        if (t_drv && ++t_tr.ndrv % T_DRV_EVERY == 0) {   /* x = XACTUAL, a = DRV_STATUS (unsigned), b = PWM_SCALE */
            uint32_t ds = (uint32_t)t_read(R_DRVSTAT);
            t_row("D", x, (long)ds, (long)(t_read(R_PWMSCALE) & 0xff));
        }
        t_tr.still = x == t_tr.last_x && x == t_tr.target ? t_tr.still + 1 : 0;
        t_tr.last_x = x;
        if (t_tr.still >= 3 || now - t_tr.t0_us > T_TRACE_MAX_MS * 1000u || !t_tracing)
            t_tr.active = 0;
        busy |= t_tr.active;
    }
    busy |= sp_poll(&spf, &dlf);
    if (wh && busy && !t_sw.pending && !t_tr.active &&
        sp.armed && sp.gauge_fast && !sp.braking && !sp.sensor_lost) {
        int sep_done = sp.det.peak_sep || sp.det.nopeel;
        int need_fast = (sp.active && !sp.det.full_stroke && (sep_done || sp.det.vfast_fired)) ||
                        (dl.armed && !dl.switched && sep_done && !sp.det.vfast_fired);
        if (!need_fast) {
            wh->event_wait = 1;
            wh->pos = sp.pos0;
            wh->wake_seq = sg_sample_wake_seq();
        }
    }
    t_unlock_spi();
    if (dlf.on)
        dl_finish(&dlf);
    if (spf.on)
        sp_finish(&spf);
    if (done || give || cancel) {
        pthread_mutex_lock(&t_lock);
        t_stat.nsw += done;
        t_stat.ngive += give;
        t_stat.ncancel += cancel;
        if (done) {
            t_stat.last_sw_deg = sw_deg;
            t_stat.last_late_ms = late_ms;
        }
        pthread_mutex_unlock(&t_lock);
    }
    return busy;
}

static void *tilt_thread(void *arg)
{
    (void)arg;
    for (;;) {
        int busy;
        struct timespec ts;
        pthread_mutex_lock(&t_lock);
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 1;                /* a finished trace is flushed within 1 s */
        while (!t_kick && pthread_cond_timedwait(&t_cond, &t_lock, &ts) == 0)
            ;
        t_kick = 0;
        pthread_mutex_unlock(&t_lock);
        do {
            struct t_wait_hint wh;
            busy = t_poll(&wh);
            if (busy) {
                if (wh.event_wait)
                    sg_wait_sample(wh.pos, wh.wake_seq, T_SP_WAIT_MS);
                else
                    usleep(T_POLL_US);
            }
        } while (busy);
        t_flush();
    }
    return NULL;
}

static void sgtilt_init(void)
{
    if (!SG_TILT_PORTED || !in_chitu || access("/customer/mod/sgtilt_disable", F_OK) == 0)
        return;
    for (unsigned i = 0; i < sizeof t_sig / sizeof t_sig[0]; i++)
        if (HW(t_sig[i].a) != t_sig[i].w)
            return;
    t_ok = 1;
    tr_ok = 1;
    for (unsigned i = 0; i < sizeof tr_sig / sizeof tr_sig[0]; i++)
        if (HW(tr_sig[i].a) != tr_sig[i].w)
            tr_ok = 0;
    for (unsigned i = 0; i < sizeof tp_sig / sizeof tp_sig[0]; i++)
        if (HW(tp_sig[i].a) != tp_sig[i].w)
            return;
    tp_ok = 1;
    ta_dis = access(TA_DIS, F_OK) == 0;
    sgauto_state_reset(&ta_st);
    sgauto_compute_idle(&ta_st, &ta_cfg, sg_peel_peakmin());
}

/* v = N, A..Y (the command's order = the profile's order after N): 1 = in range */
static int tp_valid(const double v[13])
{
    static const char ang[13] = {0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1};   /* E F X Y */
    if (v[0] != (int)v[0] || v[0] < 0 || v[0] > T_NMAX)
        return 0;
    for (int i = 1; i < 13; i++) {
        int x = (int)v[i];
        if (v[i] != x || (x & 1))
            return 0;
        if (ang[i] ? x != 0 && (x < 10 || x > 120) : x < 10 || x > 144)
            return 0;
    }
    return 1;
}

static int tp_two_stage(const double v[13])
{
    return v[5] > 0 || v[6] > 0 || v[11] > 0 || v[12] > 0;
}

/* check and queue a profile: 1 = queued, else res = the error */
static int sgtilt_queue(const double v[13], char *res, size_t len)
{
    if (!tp_ok || !h_ok || !w_ok) {
        snprintf(res, len, "error: tilt settings not available (unknown app version or disabled)");
        return 0;
    }
    if (!tp_valid(v)) {
        snprintf(res, len, "error: tilt values out of range");
        return 0;
    }
    if (tp_two_stage(v) && !(t_on && t_installed)) {
        snprintf(res, len, "error: a stage angle needs the two-stage fix (sglog/TILT2)");
        return 0;
    }
    pthread_mutex_lock(&t_lock);
    memcpy(tp_req.v, v, sizeof tp_req.v);
    tp_req.pending = 1;
    snprintf(tp_req.res, sizeof tp_req.res, "waiting for the wait after retract");
    pthread_mutex_unlock(&t_lock);
    return 1;
}

/* "N A B C D E F S P R T X Y" | "stock" */
/* ---- custom tilt speeds ----
 * The profile set in the Tilt speed card (tc_v, <csvdir>/TILTCUSTOM "N A B C D E F S P R T X Y") is what the printer uses when the switch is on
 * (absent <csvdir>/TILTOFF) or while Dynamic lift is on (it works on the set speeds); with the switch off and no Dynamic lift the stock profile applies.
 * The live profile is brought to the wanted one by the old queue (applied in the wait after retract or when idle, saved by the app's saver).
 * First run (no TILTCUSTOM yet): the live profile becomes the custom one, switch on unless it equals stock. */
#define TC_FILE "TILTCUSTOM"
#define TC_OFF  "TILTOFF"
static double tc_v[13];                /* under t_lock */
static int tc_have, tc_on = 1, tc_loaded;     /* tc_loaded: the files were read once (reconcile waits for it) */

static int tc_same(const double *a, const double *b)
{
    for (int i = 0; i < 13; i++)
        if (a[i] - b[i] > 0.01 || b[i] - a[i] > 0.01)
            return 0;
    return 1;
}

static void tc_save(void)              /* from copies: no lock held */
{
    char path[160], line[160];
    double v[13];
    int on, n = 0, fd;
    pthread_mutex_lock(&t_lock);
    memcpy(v, tc_v, sizeof v);
    on = tc_on;
    pthread_mutex_unlock(&t_lock);
    for (int i = 0; i < 13; i++)
        n += snprintf(line + n, sizeof line - (size_t)n, "%s%d", i ? " " : "", (int)v[i]);
    n += snprintf(line + n, sizeof line - (size_t)n, "\n");
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, TC_FILE);
    write_small(path, line, n);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, TC_OFF);
    if (on)
        unlink(path);
    else if ((fd = real_open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0)
        real_close(fd);
}

static void tc_load(void)
{
    char path[160], buf[160];
    double v[13];
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, TC_FILE);
    pthread_mutex_lock(&t_lock);
    if (read_small(path, buf, sizeof buf) > 0 && parse_nums(buf, v, 13) == 13 && tp_valid(v)) {
        memcpy(tc_v, v, sizeof tc_v);
        tc_have = 1;
    }
    if (tc_have) {
        snprintf(path, sizeof path, "%s/%s", sg_csvdir, TC_OFF);
        tc_on = access(path, F_OK) != 0;
    }
    tc_loaded = 1;
    pthread_mutex_unlock(&t_lock);
}

/* bring the live profile to the wanted one (custom or stock): queued, applied in the next wait or when idle */
static void tc_reconcile(void)
{
    double want[13], live[13];
    char res[96];
    int init = 0;
    if (!tp_ok || !h_ok || !w_ok)
        return;
    if (!tc_loaded)                    /* wait for tc_load (the first tick loads before it reconciles) */
        return;
    if (!tc_have) {                    /* first run (no TILTCUSTOM file at all): the printer's profile becomes the custom one; an unreadable file is left alone */
        char fp[160];
        snprintf(fp, sizeof fp, "%s/%s", sg_csvdir, TC_FILE);
        if (access(fp, F_OK) == 0 || sl.active || !sgtilt_read(live) || !tp_valid(live))
            return;
        pthread_mutex_lock(&t_lock);
        if (tc_same(live, tp_stock)) {
            memcpy(tc_v, tc_def, sizeof tc_v);
            tc_on = 0;
        } else {
            memcpy(tc_v, live, sizeof tc_v);
            tc_on = 1;
        }
        tc_have = 1;
        pthread_mutex_unlock(&t_lock);
        init = 1;
    }
    if (init)
        tc_save();
    if (!tc_have || sl.active)         /* the live profile holds the slow set while a slow layer runs */
        return;
    pthread_mutex_lock(&t_lock);
    memcpy(want, (tc_on || dl_cfg.on) ? tc_v : tp_stock, sizeof want);
    if (tp_req.pending && tc_same(tp_req.v, want)) {
        pthread_mutex_unlock(&t_lock);
        return;                        /* already waiting to be applied */
    }
    pthread_mutex_unlock(&t_lock);
    if (!sgtilt_read(live) || (!tp_req.pending && tc_same(live, want)))
        return;
    sgtilt_queue(want, res, sizeof res);
}

static void tc_sync_n(int n)
{
    int changed = 0;
    pthread_mutex_lock(&t_lock);
    if (tc_have && (int)tc_v[0] != n) {
        tc_v[0] = (double)n;
        changed = 1;
    }
    pthread_mutex_unlock(&t_lock);
    if (changed) {
        tc_save();
        tc_reconcile();
    }
}

static int sgtilt_tc_get(double v[13], int *on)     /* for the settings snapshot */
{
    int have;
    pthread_mutex_lock(&t_lock);
    have = tc_have;
    memcpy(v, tc_v, 13 * sizeof v[0]);
    *on = tc_on;
    pthread_mutex_unlock(&t_lock);
    return have;
}

static void sgtilt_tc_set(const double v[13], int on)
{
    pthread_mutex_lock(&t_lock);
    memcpy(tc_v, v, sizeof tc_v);
    tc_have = 1;
    tc_on = on;
    pthread_mutex_unlock(&t_lock);
    tc_save();
    tc_reconcile();
}

/* "tilt N A B C D E F S P R T X Y": the custom values (stored; applied when the switch or Dynamic lift is on) | "tilt stock" = switch off */
static void sgtilt_cmd(const char *c, char *res, size_t len)
{
    double v[13];
    if (strncmp(c, "stock", 5) == 0 && (c[5] == 0 || c[5] == '\n')) {
        pthread_mutex_lock(&t_lock);
        tc_on = 0;
        pthread_mutex_unlock(&t_lock);
        tc_save();
        tc_reconcile();
        return;
    }
    if (parse_nums(c, v, 13) != 13) {
        snprintf(res, len, "error: bad tilt command");
        return;
    }
    if (!tp_ok || !h_ok || !w_ok) {
        snprintf(res, len, "error: tilt settings not available (unknown app version or disabled)");
        return;
    }
    if (!tp_valid(v)) {
        snprintf(res, len, "error: tilt values out of range");
        return;
    }
    if (tp_two_stage(v) && !(t_on && t_installed)) {
        snprintf(res, len, "error: a stage angle needs the two-stage fix (not installed yet)");
        return;
    }
    struct sp_cfg sc;
    int sync_sp = 0;
    pthread_mutex_lock(&t_lock);
    memcpy(tc_v, v, sizeof tc_v);
    tc_have = 1;
    if (sp_cfg.base_layers != (int)v[0]) {
        sp_cfg.base_layers = (int)v[0];
        sp_cfg_clamp(&sp_cfg);
        sc = sp_cfg;
        sync_sp = 1;
    }
    pthread_mutex_unlock(&t_lock);
    if (sync_sp)
        sp_save(&sc);
    tc_save();
    tc_reconcile();
}

/* ---- X Move (manual tilt, a test tool ): "xmove DEG" moves the tilt to DEG (0-140) at 36 deg/s, printer idle only ----
 * The app's own absolute move is used (axis_move 0x5361c, as the plate move does), so the app's tracked position (axis struct +0x50, steps; 0 = flat,
 * 19911 = 140 deg) stays right. Idle = printer state 3 (H_PSTATE) and no logger session; the tilt axis must be homed. live.json "xm". */
#define XM_PTR   (SG_Z_PTR + 4u)       /* axis structs [axis]; the tilt is axis 1 */
#define XM_SPEED 36.0f                 /* deg/s: the stock speed, no ramp problems */
#define XM_IDLE  3                     /* H_PSTATE at idle */
static int xm_busy;
static uint64_t xm_until;              /* us: the move should be over */
static double xm_target;

static uint32_t xm_axis(double *dps)   /* the tilt axis struct when it looks right, else 0 */
{
    uint32_t p = HW(XM_PTR);
    double d;
    if (p < 0x100000u || p > 0x10000000u || (p & 3))
        return 0;
    d = *(volatile double *)(uintptr_t)(p + SG_AX_MM_PER_STEP);
    if (!(d > 0.005 && d < 0.009) || HI(p + SG_AX_MAX_STEPS) < 15000 || HI(p + SG_AX_MAX_STEPS) > 25000)
        return 0;
    *dps = d;
    return p;
}

/* NULL = the tilt may be moved by hand; else why not. *pos = the app's tracked position in degrees */
static const char *xm_why(double *pos)
{
    double d;
    uint32_t p;
    if (!h_ok || !in_chitu)
        return "tilt control not available";
    if (HW(H_PSTATE) != XM_IDLE || s_active)
        return "the printer is not idle";
    if (!(p = xm_axis(&d)))
        return "tilt axis not found";
    if (HB(p + SG_AX_STATE) != 3 || !HB(p + SG_AX_HOMED))
        return "the tilt axis is not homed";
    *pos = HI(p + SG_AX_POS_STEPS) * d;
    if (*pos < -2 || *pos > 142)
        return "tilt position unknown";
    return NULL;
}

static void sgtilt_xmove_cmd(const char *c, char *res, size_t len)
{
    double v[1], pos = 0, dist;
    const char *why;
    void (*move)(int, int, float, float) = (void (*)(int, int, float, float))(uintptr_t)Z_MOVE;
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (parse_nums(c, v, 1) != 1 || v[0] < 0 || v[0] > 140) {
        snprintf(res, len, "error: xmove DEG (0-140)");
        return;
    }
    if ((why = xm_why(&pos))) {
        snprintf(res, len, "error: %s", why);
        return;
    }
    if (wt_busy) {
        snprintf(res, len, "error: a wait test is running");
        return;
    }
    if (xm_busy && now_us() < xm_until) {
        snprintf(res, len, "error: the tilt is still moving");
        return;
    }
    dist = v[0] > pos ? v[0] - pos : pos - v[0];
    if (dist < 0.02) {
        snprintf(res, len, "ok: already at %.1f deg", pos);
        return;
    }
    xm_target = v[0];
    xm_until = now_us() + (uint64_t)((dist / XM_SPEED + 1.5) * 1e6);
    xm_busy = 1;
    move(1, 0, (float)v[0], XM_SPEED);
}

static int qt_init_done, qt_on, qt_applied;
#define QT_FILE "QUIETTILT"

static int tr_at_rest(void);
static unsigned tr_byte(uint32_t a);

static void qt_tick(void)
{
    char path[256];
    if (!t_ok || !tr_ok)
        return;
    if (!qt_init_done) {
        if (!csvdir_ready())
            return;
        snprintf(path, sizeof path, "%s/%s", sg_csvdir, QT_FILE);
        qt_on = access(path, F_OK) == 0;
        qt_init_done = 1;
    }
    if (qt_on && !qt_applied && HW(H_PSTATE) == XM_IDLE && !s_active && tr_byte(SG_TR_FLAG) == 0) {
        t_lock_spi();
        if (tr_at_rest()) {
            t_write(0x70, 0x404c8);    /* PWMCONF: stock 0x504c8 with PWM_FREQ 1 -> 0 (~31 kHz) */
            qt_applied = 1;
        }
        t_unlock_spi();
    }
}

static void sgtilt_quiet_cmd(const char *c, char *res, size_t len)
{
    char path[256];
    int on;
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!t_ok || !tr_ok) {
        snprintf(res, len, "error: tilt driver not verified");
        return;
    }
    if ((c[0] != '0' && c[0] != '1') || (c[1] != 0 && c[1] != '\n' && c[1] != '\r')) {
        snprintf(res, len, "error: quiettilt 0|1");
        return;
    }
    on = c[0] == '1';
    t_lock_spi();
    if (!tr_at_rest()) {
        t_unlock_spi();
        snprintf(res, len, "error: tilt is moving, retry at rest");
        return;
    }
    t_write(0x70, on ? 0x404c8 : 0x504c8);
    t_unlock_spi();
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, QT_FILE);
    if (on) {
        mkdir(sg_csvdir, 0755);
        int fd = real_open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd >= 0) {
            if (real_write(fd, "1\n", 2) < 0) { /* best-effort persist */ }
            fsync(fd);
            real_close(fd);
        }
    } else {
        unlink(path);
    }
    qt_init_done = 1;
    qt_on = on;
    qt_applied = on;
    snprintf(res, len, "ok: Quiet Tilt PWM %s (PWM_FREQ=%d)", on ? "on" : "off", on ? 0 : 1);
}

static void xm_tick(void)              /* every 0.5 s */
{
    if (xm_busy && (now_us() >= xm_until || HW(H_PSTATE) != XM_IDLE || s_active))
        xm_busy = 0;
    qt_tick();
}

static int sgtilt_xm_json(char *buf, size_t len)
{
    double pos = 0, d;
    uint32_t p;
    const char *why;
    if (!h_ok)
        return 0;
    why = xm_why(&pos);
    if (!why || xm_axis(&d)) {
        if ((p = xm_axis(&d)))
            pos = HI(p + SG_AX_POS_STEPS) * d;
    }
    return snprintf(buf, len, ",\"xm\":{\"pos\":%.1f,\"idle\":%d,\"busy\":%d,\"why\":\"%s\",\"qf\":%d,\"qok\":%d}", pos, why == NULL,
                    xm_busy && now_us() < xm_until, why ? why : "", qt_on, t_ok && tr_ok);
}

/* "tiltmode 0|1": custom tilt speeds off (stock) / on (the values of the card) */
static void sgtilt_mode_cmd(const char *c, char *res, size_t len)
{
    if (c[0] != '0' && c[0] != '1') {
        snprintf(res, len, "error: bad tiltmode command");
        return;
    }
    if (!tp_ok || !h_ok || !w_ok) {
        snprintf(res, len, "error: tilt settings not available (unknown app version or disabled)");
        return;
    }
    pthread_mutex_lock(&t_lock);
    tc_on = c[0] == '1';
    pthread_mutex_unlock(&t_lock);
    tc_save();
    tc_reconcile();
}

static void sgtilt_stock(double v[13])
{
    memcpy(v, tp_stock, sizeof tp_stock);
}

/* Temporary print-time stage-angle flattening (under sl_lock): zeroes E/F/X/Y in
 * the active rotate_param so chitu emits continuous single-stage moves while sgtilt.c
 * runs software 2-stage VMAX switching via t_sw. Always restored before saving/reading. */
static struct {
    int active;
    uint32_t prof;
    float ang[4];                      /* E (+0x10), F (+0x14), X (+0x28), Y (+0x2c) */
} tp_flat;

static void tp_flat_restore_locked(void)   /* caller holds sl_lock */
{
    if (!tp_flat.active)
        return;
    HF(tp_flat.prof + 0x10u) = tp_flat.ang[0];
    HF(tp_flat.prof + 0x14u) = tp_flat.ang[1];
    HF(tp_flat.prof + 0x28u) = tp_flat.ang[2];
    HF(tp_flat.prof + 0x2cu) = tp_flat.ang[3];
    tp_flat.active = 0;
    tp_flat.prof = 0;
}

static void tp_flat_apply_locked(uint32_t pr)   /* caller holds sl_lock */
{
#if SG_READONLY
    (void)pr;
    return;
#else
    float a0, a1, a2, a3;
    if (!t_on || !t_installed || !tp_ok || !h_ok || !w_ok || sl.active)
        return;
    if (pr != T_PROF && pr != T_PROF + 0x38u)
        return;
    if (tp_flat.active) {
        if (tp_flat.prof == pr)
            return;
        tp_flat_restore_locked();
    }
    a0 = HF(pr + 0x10u);
    a1 = HF(pr + 0x14u);
    a2 = HF(pr + 0x28u);
    a3 = HF(pr + 0x2cu);
    if (a0 <= 0.0f && a1 <= 0.0f && a2 <= 0.0f && a3 <= 0.0f)
        return;
    tp_flat.ang[0] = a0;
    tp_flat.ang[1] = a1;
    tp_flat.ang[2] = a2;
    tp_flat.ang[3] = a3;
    tp_flat.prof = pr;
    tp_flat.active = 1;
    HF(pr + 0x10u) = 0.0f;
    HF(pr + 0x14u) = 0.0f;
    HF(pr + 0x28u) = 0.0f;
    HF(pr + 0x2cu) = 0.0f;
#endif
}

static void sgtilt_mach_save_enter(int *sl_was, int *flat_was)
{
    pthread_mutex_lock(&sl_lock);
    *sl_was = sl.active;
    *flat_was = tp_flat.active;
    if (tp_flat.active)
        tp_flat_restore_locked();
    if (sl.active)
        for (int i = 0; i < 12; i++)
            HF(sl.prof + 4u * i) = sl.base[i];
}

static void sl_write(uint32_t pr);

static void sgtilt_mach_save_leave(int sl_was, int flat_was)
{
    if (sl_was && sl.active)
        sl_write(sl.prof);
    else if (flat_was && tp_ok && h_ok && HW(H_PSTATE) == 10)
        tp_flat_apply_locked(HW(T_PROFPTR));
    pthread_mutex_unlock(&sl_lock);
}

static int tp_logical_stage(int layer0, double *ret1, double *ret2, double *ret_ang,
                            double *rel1, double *rel2, double *rel_ang)
{
    uint32_t pr;
    int blk2, use_custom = 0;
    unsigned o;
    if (!tp_ok || !h_ok || !w_ok)
        return 0;
    if (sgcpl_is_active()) {
        pthread_mutex_lock(&t_lock);
        use_custom = (tc_on || dl_cfg.on);
        pthread_mutex_unlock(&t_lock);
    }
    pthread_mutex_lock(&sl_lock);
    if (sl.active) {
        if (ret1) *ret1 = sl.set[0];
        if (ret2) *ret2 = sl.set[1];
        if (rel1) *rel1 = sl.set[2];
        if (rel2) *rel2 = sl.set[3];
        if (ret_ang) *ret_ang = sl.set[4];
        if (rel_ang) *rel_ang = sl.set[5];
        pthread_mutex_unlock(&sl_lock);
        return 1;
    }
    pr = HW(T_PROFPTR);
    if (pr != T_PROF && pr != T_PROF + 0x38u) {
        pthread_mutex_unlock(&sl_lock);
        return 0;
    }
    if (use_custom && pr == T_PROF + 0x38u)
        pr = T_PROF;
    blk2 = layer0 >= (int)HW(pr + 0x34);
    o = blk2 ? 6u : 0u;
    if (ret1) *ret1 = (double)HF(pr + 4u * (o + 0u));
    if (ret2) *ret2 = (double)HF(pr + 4u * (o + 1u));
    if (rel1) *rel1 = (double)HF(pr + 4u * (o + 2u));
    if (rel2) *rel2 = (double)HF(pr + 4u * (o + 3u));
    if (tp_flat.active && tp_flat.prof == pr) {
        if (ret_ang) *ret_ang = (double)tp_flat.ang[blk2 ? 2 : 0];
        if (rel_ang) *rel_ang = (double)tp_flat.ang[blk2 ? 3 : 1];
    } else {
        if (ret_ang) *ret_ang = (double)HF(pr + 4u * (o + 4u));
        if (rel_ang) *rel_ang = (double)HF(pr + 4u * (o + 5u));
    }
    pthread_mutex_unlock(&sl_lock);
    return 1;
}

#if SG_HAS_CPL
static double sgtilt_last_peel_peak_g(void)
{
    double pk = 0.0;
    pthread_mutex_lock(&t_lock);
    if (dl_nh > 0)
        pk = dl_hist[dl_nh - 1].peak;
    pthread_mutex_unlock(&t_lock);
    return pk;
}
#endif

/* the live profile as N, A..Y (0 = not available) */
static int sgtilt_read(double v[13])
{
    if (!tp_ok)
        return 0;
    pthread_mutex_lock(&sl_lock);
    v[0] = HW(T_PROF + 0x34);
    for (int i = 0; i < 12; i++)
        v[1 + i] = HF(T_PROF + 4u * i);
    if (tp_flat.active && tp_flat.prof == T_PROF) {
        v[5] = tp_flat.ang[0];
        v[6] = tp_flat.ang[1];
        v[11] = tp_flat.ang[2];
        v[12] = tp_flat.ang[3];
    }
    pthread_mutex_unlock(&sl_lock);
    return 1;
}

/* slow set: speeds 10-144 even, angles (E F) 0 or 10-120 even */
static int sl_valid(const double v[6])
{
    for (int i = 0; i < 6; i++) {
        int x = (int)v[i];
        if (v[i] != x || (x & 1))
            return 0;
        if (i >= 4 ? x != 0 && (x < 10 || x > 120) : x < 10 || x > 144)
            return 0;
    }
    return 1;
}

/* the slow set into both blocks of profile pr (caller holds sl_lock) */
static void sl_write(uint32_t pr)
{
    /* Stage angles stay 0 in RAM; when t_on && t_installed, t_move executes sl.set[4..5] via t_sw. */
    for (int b = 0; b < 2; b++)
        for (int i = 0; i < 6; i++)
            HF(pr + 4u * (6 * b + i)) = (float)(i >= 4 ? 0 : sl.set[i]);
}

static void sl_restore(void)           /* caller holds sl_lock */
{
    if (!sl.active)
        return;
    for (int i = 0; i < 12; i++)
        HF(sl.prof + 4u * i) = sl.base[i];
    sl.active = 0;
}

static void sl_load_set(void)
{
    char path[160], buf[64];
    double v[6];
    snprintf(path, sizeof path, "%s/SLOWTILT", sg_csvdir);
    if (read_small(path, buf, sizeof buf) > 0 && parse_nums(buf, v, 6) == 6 && sl_valid(v)) {
        pthread_mutex_lock(&sl_lock);
        memcpy(sl.set, v, sizeof sl.set);
        pthread_mutex_unlock(&sl_lock);
    }
}

/* set + save the slow set: 1 = ok, else res = the error */
static int sl_apply_set(const double v[6], char *res, size_t len)
{
    char path[160], line[64];
    int n;
    if (!tp_ok || !h_ok || !w_ok) {
        snprintf(res, len, "error: tilt settings not available (unknown app version or disabled)");
        return 0;
    }
    if (!sl_valid(v)) {
        snprintf(res, len, "error: slow set values out of range");
        return 0;
    }
    if ((v[4] > 0 || v[5] > 0) && !(t_on && t_installed)) {
        snprintf(res, len, "error: a stage angle needs the two-stage fix (sglog/TILT2)");
        return 0;
    }
    pthread_mutex_lock(&sl_lock);
    memcpy(sl.set, v, sizeof sl.set);
    pthread_mutex_unlock(&sl_lock);
    n = snprintf(line, sizeof line, "%d %d %d %d %d %d\n", (int)v[0], (int)v[1], (int)v[2],
                 (int)v[3], (int)v[4], (int)v[5]);
    snprintf(path, sizeof path, "%s/SLOWTILT", sg_csvdir);
    if (!write_small(path, line, n)) {
        snprintf(res, len, "error: set, but saving %s failed", path);
        return 0;
    }
    return 1;
}

static void sgtilt_slow_get(double v[6])
{
    pthread_mutex_lock(&sl_lock);
    memcpy(v, sl.set, sizeof sl.set);
    pthread_mutex_unlock(&sl_lock);
}

static void sgtilt_slow_cmd(const char *c, char *res, size_t len)
{
    double v[6];
    if (parse_nums(c, v, 6) != 6) {
        snprintf(res, len, "error: bad slowset command");
        return;
    }
    sl_apply_set(v, res, len);
}

static int sl_cmp(const void *a, const void *b)
{
    return ((const int *)a)[0] - ((const int *)b)[0];
}

/* parse a layer list (same rules as sgwebd.tcl): ranges sorted + merged into sl.r, the
 * number of layers in sl.nl; 0 = error in sl.err (caller holds sl_lock) */
static int sl_parse(const char *p)
{
    int line = 1, n = 0;
    sl.nr = sl.nl = 0;
    sl.err[0] = 0;
    for (;;) {
        char tok[24];
        int k = 0, a = 0, b = 0, dash = 0, bad = 0;
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == '\r' || *p == '\n' || *p == '#') {
            if (*p == '#')
                while (*p && *p != '\n')
                    p++;
            if (*p == '\n')
                line++;
            if (*p)
                p++;
        }
        if (!*p)
            break;
        while (*p && !strchr(" \t,\r\n#", *p)) {
            if (k < (int)sizeof tok - 1)
                tok[k++] = *p;
            if (*p == '-' && !dash)
                dash = 1;
            else if (*p >= '0' && *p <= '9' && (dash ? b : a) < 1000000)
                *(dash ? &b : &a) = (dash ? b : a) * 10 + (*p - '0');
            else
                bad = 1;
            p++;
        }
        tok[k] = 0;
        if (!dash)
            b = a;
        if (bad || !a || !b || tok[0] == '0' || (dash && (tok[k - 1] == '-' || strstr(tok, "-0"))) ||
            a > 100000 || b > 100000 || b < a) {
            snprintf(sl.err, sizeof sl.err, "line %d: '%s' is not a layer or range%s", line, tok,
                     !bad && dash && b && b < a ? " (reversed)" : "");
            sl.nr = 0;
            return 0;
        }
        if (n == SL_MAXR) {
            snprintf(sl.err, sizeof sl.err, "more than %d ranges", SL_MAXR);
            sl.nr = 0;
            return 0;
        }
        sl.r[n][0] = a;
        sl.r[n][1] = b;
        n++;
    }
    qsort(sl.r, (size_t)n, sizeof sl.r[0], sl_cmp);
    for (int i = 0; i < n; i++) {      /* merge overlapping / touching ranges */
        if (sl.nr && sl.r[i][0] <= sl.r[sl.nr - 1][1] + 1) {
            if (sl.r[i][1] > sl.r[sl.nr - 1][1])
                sl.r[sl.nr - 1][1] = sl.r[i][1];
            continue;
        }
        sl.r[sl.nr][0] = sl.r[i][0];
        sl.r[sl.nr][1] = sl.r[i][1];
        sl.nr++;
    }
    for (int i = 0; i < sl.nr; i++)
        sl.nl += sl.r[i][1] - sl.r[i][0] + 1;
    return 1;
}

static int sl_listed(int l)            /* caller holds sl_lock */
{
    for (int i = 0; i < sl.nr; i++)
        if (l >= sl.r[i][0] && l <= sl.r[i][1])
            return 1;
    return 0;
}

static int sl_next(int l)              /* first listed layer > l, 0 = none */
{
    for (int i = 0; i < sl.nr; i++)
        if (sl.r[i][1] > l)
            return sl.r[i][0] > l ? sl.r[i][0] : l + 1;
    return 0;
}

/* <csvdir>/SLOWOFF present = slow layers off (the lists are ignored); "slowlayers 0|1" */
static int sl_enabled(void)
{
    char path[160];
    snprintf(path, sizeof path, "%s/SLOWOFF", sg_csvdir);
    return access(path, F_OK) != 0;
}

static void sgtilt_slowen_cmd(const char *c, char *res, size_t len)
{
    char path[160];
    int fd;
    snprintf(path, sizeof path, "%s/SLOWOFF", sg_csvdir);
    if (c[0] == '1')
        unlink(path);
    else if (c[0] == '0') {
        if ((fd = real_open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0)
            real_close(fd);
    } else {
        snprintf(res, len, "error: bad slowlayers command");
    }
}

/* "tilt2 0|1": the two-stage fix option file (TILT2). Off is refused while the live profile or the slow set
 * has a stage angle: without the fix the stock two-stage move overshoots. */
static void sgtilt_fix_cmd(const char *c, char *res, size_t len)
{
    /* the two-stage fix is always on since: "tilt2 1" is accepted, "tilt2 0" refused */
    if (c[0] == '1')
        t_on = !t_fail;
    else if (c[0] == '0')
        snprintf(res, len, "error: the two-stage fix is always on");
    else
        snprintf(res, len, "error: bad tilt2 command");
}

/* wait thread, at the start of every wait after retract: layer0 = the app's layer (0-based).
 * The list is read again each time (once per layer), so an edit applies to the next layer. */
/* the layer list of the file being printed -> sl.stem / sl.nr / sl.nl (takes sl_lock itself). Called at every wait and every
 * 2 s while a job runs, so the dashboard never shows the list of the previous print. */
static void sl_read_list(void)
{
    static char buf[SL_MAXF];                     /* under sl_lock */
    char file[160], stem[128], path[320];
    const char *b;
    int n;
    file[0] = 0;
    print_file_from_fds(file, sizeof file);       /* the file being printed (as sglog.c) */
    if (!*file) {
        pthread_mutex_lock(&glock);
        snprintf(file, sizeof file, "%s", print_file);
        pthread_mutex_unlock(&glock);
    }
    b = strrchr(file, '/');
    snprintf(stem, sizeof stem, "%s", b ? b + 1 : file);
    if (strrchr(stem, '.'))
        *strrchr(stem, '.') = 0;
    snprintf(path, sizeof path, "%s/layertilt/%s.txt", sg_csvdir, stem);
    pthread_mutex_lock(&sl_lock);
    n = *stem && sl_enabled() ? read_small(path, buf, sizeof buf) : -1;   /* SLOWOFF: all lists ignored */
    snprintf(sl.stem, sizeof sl.stem, "%s", n >= 0 ? stem : "");
    if (n < 0) {
        sl.nr = sl.nl = 0;
        sl.err[0] = 0;
    } else {
        sl_parse(buf);
    }
    pthread_mutex_unlock(&sl_lock);
}

static int tp_s2_over;                 /* 1 = redirected Fast-mode print (T_PROF + 0x38) -> T_PROF */

/* When custom tilt speeds or Dynamic Lift are active, redirect Fast-mode prints
 * (T_PROFPTR == T_PROF + 0x38) to T_PROF so custom speeds apply in every printer
 * mode (Normal and Fast) without ever modifying stock S2 in machine_param_ref.bin.
 * Caller must NOT hold sl_lock or t_lock. */
static void tp_sync_profptr(int in_wait)
{
    uint32_t pr;
    int eff, printing;
    uintptr_t P;
    if (!tp_ok || !h_ok || !w_ok)
        return;
    printing = HW(H_PSTATE) == 10;
    if (!printing) {
        pthread_mutex_lock(&sl_lock);
        if (tp_s2_over && HW(T_PROFPTR) == T_PROF) {
            tp_flat_restore_locked();
            HW(T_PROFPTR) = T_PROF + 0x38u;
        }
        tp_s2_over = 0;
        pthread_mutex_unlock(&sl_lock);
        return;
    }
    if (!in_wait) {
        P = HW(W_PPTR);
        if (!P || (P & 3) || HB(P + W_STATE) != 2)
            return;                    /* only switch T_PROFPTR while tilt is idle in wait */
    }
    pthread_mutex_lock(&t_lock);
    eff = tc_on || dl_cfg.on;
    pthread_mutex_unlock(&t_lock);
    pthread_mutex_lock(&sl_lock);
    pr = HW(T_PROFPTR);
    if (eff) {
        if (pr == T_PROF + 0x38u) {
            if (sl.active)
                sl_restore();
            tp_flat_restore_locked();
            HW(T_PROFPTR) = T_PROF;
            tp_s2_over = 1;
        }
    } else if (tp_s2_over && pr == T_PROF) {
        if (sl.active)
            sl_restore();
        tp_flat_restore_locked();
        HW(T_PROFPTR) = T_PROF + 0x38u;
        tp_s2_over = 0;
    }
    pthread_mutex_unlock(&sl_lock);
}

static void sgtilt_slow_wait(int layer0)
{
    uint32_t pr;
    if (!tp_ok || !h_ok)
        return;
    tp_sync_profptr(1);
    pr = HW(T_PROFPTR);
    sl_read_list();
    pthread_mutex_lock(&sl_lock);
    if (layer0 + 1 <= sl.layer)                   /* a new print */
        sl.beeped = 0;
    sl.layer = layer0 + 1;
    sl.next = sl_next(sl.layer);
    if (sb_enabled()) {                           /* once per slow range, 2 layers before its first layer */
        int a = 0;
        for (int i = 0; i < sl.nr; i++)
            if (sl.r[i][0] > sl.layer && sl.r[i][0] <= sl.layer + 2) {
                a = sl.r[i][0];
                break;
            }
        if (a && a > sl.beeped) {                 /* a = layer + 1 only when the call 2 layers before was missed */
            sgbeep(150, 150, 2);
            sl.beeped = a;
        }
    }
    if (sl_listed(sl.layer) && (pr == T_PROF || pr == T_PROF + 0x38)) {
        if (!sl.active || sl.prof != pr) {
            sl_restore();
            tp_flat_restore_locked();
            for (int i = 0; i < 12; i++)
                sl.base[i] = HF(pr + 4u * i);
            sl.prof = pr;
        }
        sl_write(pr);
        sl.active = 1;
        sl.nslow++;
    } else {
        sl_restore();
        if (HW(H_PSTATE) == 10)
            tp_flat_apply_locked(pr);
    }
    pthread_mutex_unlock(&sl_lock);
}

/* "slowbeep 0|1|test": the option file / one test beep (idle printer only) */
static void sgtilt_beep_cmd(const char *c, char *res, size_t len)
{
    char path[160];
    int fd;
    if (!tp_ok) {
        snprintf(res, len, "error: beep not available (unknown app version or disabled)");
        return;
    }
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, B_FILE);
    if (c[0] == '1') {                 /* the command text may end with a newline */
        if ((fd = real_open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644)) >= 0)
            real_close(fd);
    } else if (c[0] == '0') {
        unlink(path);
    } else if (strncmp(c, "test", 4) == 0) {
        if (HW(H_PSTATE) == 10 || s_active)
            snprintf(res, len, "error: not while a print job is running");
        else if (!sgbeep(150, 150, 2))
            snprintf(res, len, "error: buzzer queue unavailable (tp_ok=%d q=%u)", tp_ok, (unsigned)HW(B_QUEUE));
        else
            snprintf(res, len, "ok: beep sent (vol=%d freq=%d Hz)", (int)HI(B_VOL), (int)HI(B_FREQ));
    } else {
        snprintf(res, len, "error: bad slowbeep command");
    }
}

/* "tiltdump": read-only dump of the tilt driver's registers into <csvdir>/tiltregs_<time>.txt ("name reg value"),
 * idle printer only. Registers as in the TMC5160 map the chip's moves already use. NOT read: GSTAT (0x01), RAMP_STAT
 * (0x35), ENC_STATUS (0x3b) - their event bits clear on read. The app's read op reads twice and retries until two
 * reads agree (except XACTUAL / VACTUAL / RAMP_STAT / DRV_STATUS), so one call per register is enough.
 * Write-only registers (IHOLD_IRUN, PWMCONF, ...) may read as 0 on this clone. */
static const struct { uint8_t reg; const char *name; } td_regs[] = {
    {0x00, "GCONF"}, {0x02, "IFCNT"}, {0x04, "IOIN"}, {0x08, "FACTORY_CONF"}, {0x09, "SHORT_CONF"},
    {0x0a, "DRV_CONF"}, {0x0b, "GLOBAL_SCALER"}, {0x10, "IHOLD_IRUN"}, {0x11, "TPOWERDOWN"}, {0x12, "TSTEP"},
    {0x13, "TPWMTHRS"}, {0x14, "TCOOLTHRS"}, {0x15, "THIGH"}, {0x20, "RAMPMODE"}, {0x21, "XACTUAL"},
    {0x22, "VACTUAL"}, {0x23, "VSTART"}, {0x24, "A1"}, {0x25, "V1"}, {0x26, "AMAX"}, {0x27, "VMAX"},
    {0x28, "DMAX"}, {0x2a, "D1"}, {0x2b, "VSTOP"}, {0x2c, "TZEROWAIT"}, {0x2d, "XTARGET"}, {0x33, "VDCMIN"},
    {0x34, "SW_MODE"}, {0x68, "MSLUTSEL"}, {0x6a, "MSCNT"}, {0x6b, "MSCURACT"}, {0x6c, "CHOPCONF"},
    {0x6d, "COOLCONF"}, {0x6e, "DCCTRL"}, {0x6f, "DRV_STATUS"}, {0x70, "PWMCONF"}, {0x71, "PWM_SCALE"},
    {0x72, "PWM_AUTO"}, {0x73, "LOST_STEPS"},
};

static void sgtilt_dump_cmd(char *res, size_t len)
{
    char path[192], ts[32], buf[2048];
    time_t now = time(NULL);
    struct tm tm;
    int n, fd;
    if (!t_ok) {
        snprintf(res, len, "error: tilt driver code not verified (unknown app version or disabled)");
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active) {
        snprintf(res, len, "error: not while a print job is running");
        return;
    }
    n = snprintf(buf, sizeof buf, "# tilt driver registers (idx %d), up %.1f s\n", T_IDX,
                 raw_us() / 1e6);
    t_lock_spi();
    for (size_t i = 0; i < sizeof td_regs / sizeof td_regs[0] && n < (int)sizeof buf - 40; i++)
        n += snprintf(buf + n, sizeof buf - (size_t)n, "%s 0x%02x 0x%08x\n", td_regs[i].name, td_regs[i].reg,
                      (uint32_t)t_read(td_regs[i].reg));
    t_unlock_spi();
    localtime_r(&now, &tm);
    strftime(ts, sizeof ts, "%Y%m%d_%H%M%S", &tm);
    snprintf(path, sizeof path, "%s/tiltregs_%s.txt", sg_csvdir, ts);
    mkdir(sg_csvdir, 0755);
    fd = real_open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        snprintf(res, len, "error: cannot write %s", path);
        return;
    }
    real_write(fd, buf, (size_t)n);
    real_close(fd);
    snprintf(res, len, "ok: %s", path);
}

/* "tiltreg ...": live experiments with the tilt driver's settings (the motor is loud, the slower the louder).
 * Plain register writes under the app's SPI mutex, effective at once, lost at the next power cycle (or `tiltreg stock`).
 *   tiltreg status                      CS_ACTUAL / DRV_STATUS, the app's current ramp (now / target), ramp flag
 *   tiltreg stock                       GCONF 4, CHOPCONF 0x100c3, PWMCONF 0x504c8, IHOLD_IRUN as the app has it now
 *   tiltreg stealth 0|1                 GCONF en_pwm_mode: 1 = StealthChop (stock), 0 = SpreadCycle at all speeds
 *   tiltreg pwm AMPL GRAD FREQ SYMM     PWMCONF (TMC5130 layout: bit 19 = pwm_symmetric): AMPL 64-255, GRAD 1-255, FREQ 0-3, SYMM 0|1
 *                                       (autoscale always on: stock 0xc8 4 1 0; autoscale off = open loop, no current regulation: refused)
 *   tiltreg chop TOFF TBL HSTRT HEND    CHOPCONF: TOFF 1-15 (0 = driver off, refused; 1 needs TBL >= 2), TBL 0-3, HSTRT 0-7, HEND 0-15 with
 *                                       (HSTRT+1)+(HEND-3) <= 16 i.e. HSTRT+HEND <= 18 (datasheet: refuse); stock 3 2 4 1;
 *                                       microsteps (256) and vsense are never written
 *   tiltreg irun N IRUN 1..the run current the machine settings give (never higher than set), IHOLD as now
 *   tiltreg wave P                      microstep wave table f = sin t + a sin 3t, a = P / 100 %, P in -9 -6 -3 0 3 6 9 12 (0 = the chip's default sine);
 *                                       peak current unchanged (table peak 247), average torque unchanged, a 4th-harmonic torque ripple of +-a
 *                                       (can cancel the motor's full-step cogging; tools/mslut.py makes the tables). MSLUT0-7 0x60-0x67,
 *                                       MSLUTSEL 0x68, MSLUTSTART 0x69, never written by the app (chip defaults), `stock` writes them back
 *   tiltreg lut L0 .. L7 SEL START      raw table words in hex (made on the PC with tools/mslut.py, no rebuild): decoded first and refused unless
 *                                       ofs(0) = 0, 0 <= ofs <= 248 (the stock peak: the peak current never rises) and ofs(256) within 2 of START_SIN90
 *   tiltreg cur                         MSCNT and MSCURACT (phase A / B current values) at standstill: checks the table on the chip
 * The app ramps IRUN up (+step every interval ms, 0x817d8 / thread 0x8186c) after start-up until its target; once the ramp flag is
 * 0 it writes no more, so our values stay. Registers other than GCONF / CHOPCONF cannot be read back: watch CS_ACTUAL (status).
 * Every write waits for standstill (DRV_STATUS stst and XACTUAL = XTARGET, checked under the SPI mutex = no move can start in between; the datasheet wants
 * en_pwm_mode switched at standstill): while a move runs the reply is 'moving: retry in the rest phase'. */
#define TR_CUR     SG_TR_CUR   /* the app's current ramp: byte 0 = IHOLD now, byte 1 = IRUN now */
#define TR_FLAG    SG_TR_FLAG  /* ramp active flag */
#define TR_TGT     SG_MACH     /* machine: +0x101 IHOLD target, +0x102 IRUN target (run current setting) */
#define R_GCONF    0x00
#define R_IHOLDRUN 0x10
#define R_CHOPCONF 0x6c
#define R_PWMCONF  0x70

static unsigned tr_byte(uint32_t a)
{
    return *(volatile uint8_t *)(uintptr_t)a;
}

static const struct {
    int pct;
    uint32_t lut[8], sel, start;
} tr_wave[] = {
    {-9, {0x00800000, 0x20100200, 0x42108410, 0x44444444, 0x04108844, 0xefff0201, 0x55b6ddef, 0x008424a5}, 0xb0b0105a, 0x00f70000},
    {-6, {0x42104104, 0x10884210, 0x44444222, 0x42110888, 0x01008208, 0xf7efffff, 0x5556b6ee, 0x00821249}, 0xa0a0105a, 0x00f70000},
    {-3, {0x92492492, 0x24924924, 0x22244892, 0x02084222, 0xffff0201, 0x76f7bfbf, 0x4a956b5b, 0x00408889}, 0x9090105a, 0x00f70000},
    {0, {0xaaaab554, 0x4a9554aa, 0x24492929, 0x10104222, 0xfbffffff, 0xb5bb777d, 0x49295556, 0x00404222}, 0xffff8056, 0x00f70000},
    {3, {0xb6dbb6dd, 0xd556b5b5, 0x4494a554, 0x00020844, 0xbbdf7fff, 0x5556b6db, 0x11229295, 0x00100821}, 0x8080105a, 0x00f70000},
    {6, {0xdfbfbfdf, 0x6db76f7b, 0x1294aab5, 0xffff8111, 0xdb6ef7ef, 0x92a5556a, 0x82111124, 0x00020040}, 0x7070105a, 0x00f70000},
    {9, {0x40002010, 0x6f7dfff7, 0x925556d7, 0xdfff2084, 0x556b6eef, 0x11124a55, 0x08020421, 0x00000200}, 0x7070205b, 0x00f70000},
    {12, {0x08912492, 0x7fff0041, 0x92aad76f, 0xdfef8084, 0x952ad6db, 0x04082224, 0x00000020, 0x00000000}, 0x7070305b, 0x00f70000},
};

static int tr_sext9(uint32_t v)
{
    v &= 0x1ff;
    return v & 0x100 ? (int)v - 0x200 : (int)v;
}

/* under the SPI mutex: standstill (stst) AND position = target (a move just commanded still shows stst for ~120 ms: TZEROWAIT) */
static int tr_at_rest(void)
{
    return (uint32_t)t_read(R_DRVSTAT) >> 31 && t_read(R_XACTUAL) == t_read(R_XTARGET);
}

/* up to max hex numbers (optional 0x) separated by spaces, then the end of the line: count, -1 = junk */
static int tr_hex(const char *p, uint32_t *v, int max)
{
    int n = 0;
    for (; n < max; n++) {
        uint32_t x = 0;
        int d = 0;
        while (*p == ' ')
            p++;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
            p += 2;
        for (;; p++, d++) {
            int h = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : *p >= 'A' && *p <= 'F' ? *p - 'A' + 10 : -1;
            if (h < 0 || d >= 8)
                break;
            x = x << 4 | (uint32_t)h;
        }
        if (d == 0)
            break;
        v[n] = x;
    }
    while (*p == ' ' || *p == '\n' || *p == '\r')
        p++;
    return *p ? -1 : n;
}

/* decode the quarter wave like the chip (tools/mslut.py): 1 = acceptable */
static int tr_lut_ok(const uint32_t *l, uint32_t sel, uint32_t start)
{
    static const int base[4] = {-1, 0, 1, 2};
    int ofs = (int)(start & 255);
    if (ofs != 0)
        return 0;
    for (int i = 0; i < 256; i++) {
        int seg = i < (int)((sel >> 8) & 255) ? 0 : i < (int)((sel >> 16) & 255) ? 1 : i < (int)((sel >> 24) & 255) ? 2 : 3;
        ofs += base[(sel >> (2 * seg)) & 3] + (int)(l[i / 32] >> (i % 32) & 1);
        if (ofs < 0 || ofs > 248)
            return 0;
    }
    ofs -= (int)((start >> 16) & 255);
    return ofs >= -2 && ofs <= 2;
}

static void sgtilt_reg_cmd(const char *c, char *res, size_t len)
{
    double v[4] = {0};
    int n, run_max = (int)tr_byte(TR_TGT + 0x102), hold = (int)tr_byte(TR_CUR);
    int32_t val = 0;
    int reg = -1;
    if (!t_ok || !tr_ok) {
        snprintf(res, len, "error: tilt driver code not verified (unknown app version or disabled)");
        return;
    }
    if (strncmp(c, "status", 6) == 0) {
        uint32_t ds;
        int32_t gc, ch;
        t_lock_spi();
        ds = (uint32_t)t_read(R_DRVSTAT);
        gc = t_read(R_GCONF);
        ch = t_read(R_CHOPCONF);
        t_unlock_spi();
        snprintf(res, len, "ok: CS %u drv %08x irun %u/%d ihold %u ramp %u gc %x ch %x", (ds >> 16) & 31, ds, tr_byte(TR_CUR + 1),
                 run_max, tr_byte(TR_CUR), tr_byte(TR_FLAG), (uint32_t)gc, (uint32_t)ch);
        return;
    }
    if (strncmp(c, "stock", 5) == 0) {
        t_lock_spi();
        if (!tr_at_rest()) {
            t_unlock_spi();
            snprintf(res, len, "moving: retry in the rest phase");
            return;
        }
        t_write(R_GCONF, 4);
        t_write(R_CHOPCONF, 0x100c3);
        t_write(R_PWMCONF, 0x504c8);
        t_write(R_IHOLDRUN, 0x70000 | (int32_t)tr_byte(TR_CUR + 1) << 8 | hold);
        for (unsigned k = 0; k < sizeof tr_wave / sizeof tr_wave[0]; k++)
            if (tr_wave[k].pct == 0) {
                for (int j = 0; j < 8; j++)
                    t_write(0x60 + j, (int32_t)tr_wave[k].lut[j]);
                t_write(0x68, (int32_t)tr_wave[k].sel);
                t_write(0x69, (int32_t)tr_wave[k].start);
            }
        t_unlock_spi();
        snprintf(res, len, "ok: stock values written");
        return;
    }
    if (strncmp(c, "cur", 3) == 0) {
        uint32_t ms, cnt;
        t_lock_spi();
        if (!tr_at_rest()) {
            t_unlock_spi();
            snprintf(res, len, "moving: retry in the rest phase");
            return;
        }
        cnt = (uint32_t)t_read(0x6a);
        ms = (uint32_t)t_read(0x6b);
        t_unlock_spi();
        snprintf(res, len, "ok: mscnt %u A %d B %d", cnt, tr_sext9(ms), tr_sext9(ms >> 16));
        return;
    }
    if (strncmp(c, "lut ", 4) == 0) {
        uint32_t w[10];
        if (tr_hex(c + 4, w, 10) != 10) {
            snprintf(res, len, "error: tiltreg lut L0 L1 L2 L3 L4 L5 L6 L7 SEL START (hex)");
            return;
        }
        if (!tr_lut_ok(w, w[8], w[9])) {
            snprintf(res, len, "error: table refused (ofs(0) must be 0, 0 <= ofs <= 248, ofs(256) = START_SIN90 +-2)");
            return;
        }
        t_lock_spi();
        if (!tr_at_rest()) {
            t_unlock_spi();
            snprintf(res, len, "moving: retry in the rest phase");
            return;
        }
        for (int j = 0; j < 8; j++)
            t_write(0x60 + j, (int32_t)w[j]);
        t_write(0x68, (int32_t)w[8]);
        t_write(0x69, (int32_t)w[9]);
        t_unlock_spi();
        snprintf(res, len, "ok: table written");
        return;
    }
    if (strncmp(c, "wave ", 5) == 0) {
        double pv[1] = {0};
        int k = -1;
        if (parse_nums(c + 5, pv, 1) != 1 && !(c[5] == '-' && parse_nums(c + 6, pv, 1) == 1)) {
            snprintf(res, len, "error: tiltreg wave P (-9 -6 -3 0 3 6 9 12)");
            return;
        }
        if (c[5] == '-')
            pv[0] = -pv[0];
        for (unsigned j = 0; j < sizeof tr_wave / sizeof tr_wave[0]; j++)
            if (tr_wave[j].pct == (int)pv[0] && pv[0] == (int)pv[0])
                k = (int)j;
        if (k < 0) {
            snprintf(res, len, "error: tiltreg wave P (-9 -6 -3 0 3 6 9 12)");
            return;
        }
        t_lock_spi();
        if (!tr_at_rest()) {
            t_unlock_spi();
            snprintf(res, len, "moving: retry in the rest phase");
            return;
        }
        for (int j = 0; j < 8; j++)
            t_write(0x60 + j, (int32_t)tr_wave[k].lut[j]);
        t_write(0x68, (int32_t)tr_wave[k].sel);
        t_write(0x69, (int32_t)tr_wave[k].start);
        t_unlock_spi();
        snprintf(res, len, "ok: wave %d %% written", tr_wave[k].pct);
        return;
    }
    if (strncmp(c, "stealth ", 8) == 0) {
        if ((c[8] != '0' && c[8] != '1') || (c[9] != 0 && c[9] != '\n')) {
            snprintf(res, len, "error: tiltreg stealth 0|1");
            return;
        }
        reg = R_GCONF;
        val = c[8] == '1' ? 4 : 0;
    } else if (strncmp(c, "pwm ", 4) == 0) {
        n = parse_nums(c + 4, v, 4);
        if (n != 4 || v[0] != (int)v[0] || v[1] != (int)v[1] || v[2] != (int)v[2] || v[3] != (int)v[3] || v[0] > 255 || v[1] > 255 ||
            v[2] > 3 || !is01(v[3]) || v[0] < 0x40 || v[1] < 1) {
            snprintf(res, len, "error: tiltreg pwm AMPL(64-255) GRAD(1-255) FREQ(0-3) SYMM(0|1)");
            return;
        }
        reg = R_PWMCONF;
        val = (int32_t)v[0] | (int32_t)v[1] << 8 | (int32_t)v[2] << 16 | 1 << 18 | (int32_t)v[3] << 19;
    } else if (strncmp(c, "chop ", 5) == 0) {
        n = parse_nums(c + 5, v, 4);
        if (n != 4 || v[0] != (int)v[0] || v[1] != (int)v[1] || v[2] != (int)v[2] || v[3] != (int)v[3] || v[0] < 1 || v[0] > 15 ||
            v[1] > 3 || v[2] > 7 || v[3] > 15 || (v[0] == 1 && v[1] < 2) || v[2] + v[3] > 18) {
            snprintf(res, len, "error: tiltreg chop TOFF(1-15) TBL(0-3) HSTRT(0-7) HEND(0-15); TOFF 1 needs TBL>=2, HSTRT+HEND<=18");
            return;
        }
        reg = R_CHOPCONF;
        val = (int32_t)v[0] | (int32_t)v[2] << 4 | (int32_t)v[3] << 7 | (int32_t)v[1] << 15;
    } else if (strncmp(c, "irun ", 5) == 0) {
        n = parse_nums(c + 5, v, 1);
        if (n != 1 || v[0] != (int)v[0] || v[0] < 1 || v[0] > run_max) {
            snprintf(res, len, "error: tiltreg irun N (1-%d: not above the run current set now)", run_max);
            return;
        }
        reg = R_IHOLDRUN;
        val = 0x70000 | (int32_t)v[0] << 8 | hold;
    } else {
        snprintf(res, len, "error: tiltreg status|stock|stealth|pwm|chop|irun|wave|lut|cur");
        return;
    }
    t_lock_spi();
    if (!tr_at_rest()) {
        t_unlock_spi();
        snprintf(res, len, "moving: retry in the rest phase");
        return;
    }
    t_write(reg, val);
    t_unlock_spi();
    snprintf(res, len, "ok: reg 0x%02x = 0x%x%s", reg, (uint32_t)val, reg == R_IHOLDRUN && tr_byte(TR_FLAG) ? " (app ramp active: overwritten)" : "");
}

static int sgtilt_slow_json(char *buf, size_t len)
{
    int n;
    pthread_mutex_lock(&sl_lock);
    n = snprintf(buf, len, ",\"slow\":{\"set\":[%d,%d,%d,%d,%d,%d],\"file\":\"", (int)sl.set[0],
                 (int)sl.set[1], (int)sl.set[2], (int)sl.set[3], (int)sl.set[4], (int)sl.set[5]);
    if (n < (int)len) {
        js(buf + n, len - (size_t)n, sl.stem);
        n += (int)strlen(buf + n);
    }
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "\",\"nl\":%d,\"nr\":%d,\"err\":\"", sl.nl, sl.nr);
    if (n < (int)len) {
        js(buf + n, len - (size_t)n, sl.err);
        n += (int)strlen(buf + n);
    }
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "\",\"on\":%d,\"layer\":%d,\"next\":%d,\"n\":%d,\"beep\":%d,\"en\":%d}",
                      sl.active, sl.layer, sl.next, sl.nslow, sb_enabled(), sl_enabled());
    pthread_mutex_unlock(&sl_lock);
    return n;
}

/* writer thread: a queued profile goes in when no tilt move can be running */
static void tp_apply_due(void)
{
    double v[13];
    int layer = -1, printing;
    uintptr_t P;
    pthread_mutex_lock(&t_lock);
    if (!tp_req.pending) {
        pthread_mutex_unlock(&t_lock);
        return;
    }
    memcpy(v, tp_req.v, sizeof v);
    pthread_mutex_unlock(&t_lock);
    printing = HW(H_PSTATE) == 10;
    P = HW(W_PPTR);
    if (printing) {
        if (!P || (P & 3) || HB(P + W_STATE) != 2)
            return;                    /* not in the wait: try again on the next tick */
        layer = (int)HW(P + W_LAYER);
    }
    pthread_mutex_lock(&sl_lock);      /* slow layer and tp_flat overrides must not be saved */
    tp_flat_restore_locked();
    if (sl.active)
        for (int i = 0; i < 12; i++)
            HF(sl.prof + 4u * i) = sl.base[i];
    for (int i = 0; i < 12; i++)
        HF(T_PROF + 4u * i) = (float)v[1 + i];   /* aligned word stores */
    HW(T_PROF + 0x34) = (uint32_t)v[0];
    sg_save_mach_raw();                          /* -> machine_param_ref.bin (guards Z_LIMIT override) */
    if (sl.active) {                   /* new own values, slow set on top again */
        if (sl.prof == T_PROF)
            for (int i = 0; i < 12; i++)
                sl.base[i] = (float)v[1 + i];
        sl_write(sl.prof);
    } else if (printing) {
        tp_flat_apply_locked(HW(T_PROFPTR));
    }
    pthread_mutex_unlock(&sl_lock);
    pthread_mutex_lock(&t_lock);
    tp_req.pending = 0;
    tp_req.layer = layer;
    if (printing)
        snprintf(tp_req.res, sizeof tp_req.res, "applied in the wait, layer %d", layer);
    else
        snprintf(tp_req.res, sizeof tp_req.res, "applied");
    pthread_mutex_unlock(&t_lock);
}

/* 1 = safe to write tilt/exposure/peel settings: idle, or in wait-after-retract with no active release watch */
static int cfg_safe_now(void)
{
    uintptr_t P;
    if (!h_ok || HW(H_PSTATE) != 10)
        return 1;
    P = HW(W_PPTR);
    if (!P || (P & 3))
        return 0;
    return HB(P + W_STATE) == 2 && !dl.armed && !sp.armed;
}

/* 1 = safe to write Dynamic Wait settings: idle, or printing outside the wait-after-retract phase */
static int cfg_safe_nowait(void)
{
    uintptr_t P;
    if (!h_ok || HW(H_PSTATE) != 10)
        return 1;
    P = HW(W_PPTR);
    if (!P || (P & 3))
        return 0;
    return HB(P + W_STATE) != 2 && !wstat.active;
}

/* writer thread, every 0.5 s: switches, hook install (once the app has set up the tilt
 * stepper), the tilt thread (once per process) */
static void sgtilt_tick(int reload)
{
    pid_t me = getpid();
    uintptr_t obj;
    if (!t_ok)
        return;
    xm_tick();
    cq_flush();
    if (tp_ok && h_ok && w_ok) {
        tp_apply_due();
        tp_sync_profptr(0);
    }
    if (tp_ok && (HW(H_PSTATE) == 10 || s_active)) {   /* a job: its layer list, refreshed every 2 s */
        static unsigned rl;
        if (rl++ % 4 == 0)
            sl_read_list();
    } else if (sl.stem[0] || sl.nr) {                  /* no job: no list shown */
        pthread_mutex_lock(&sl_lock);
        sl.stem[0] = sl.err[0] = 0;
        sl.nr = sl.nl = 0;
        pthread_mutex_unlock(&sl_lock);
    }
    if ((sl.active || tp_flat.active) && HW(H_PSTATE) != 10 && !s_active) {     /* print over: own values back */
        pthread_mutex_lock(&sl_lock);
        sl_restore();
        tp_flat_restore_locked();
        sl.layer = sl.next = 0;
        pthread_mutex_unlock(&sl_lock);
    }
    if (tp_ok && h_ok && w_ok && HW(H_PSTATE) == 10 && cfg_safe_now()) {
        pthread_mutex_lock(&sl_lock);
        if (!sl.active)
            tp_flat_apply_locked(HW(T_PROFPTR));
        pthread_mutex_unlock(&sl_lock);
    }
    if (tp_ok && h_ok && HW(H_PSTATE) != 10 && !s_active) {
        dl_idle = 1;
        pthread_mutex_lock(&t_lock);
        sp_idle = 1;
        sp_sensor_alerted = 0;
        sp_cur_geom.valid = 0;
        sp_cur_peak_band = 0.0;
        sp_cur_new_area = 0.0;
        sp_geom_layer = 0;
        sp_ret_t0_ms = 0u;
        sp_last_ret_ms = 0u;
        sp_lt_w_ms = sp_lt_e_ms = sp_lt_p_ms = sp_lt_r_ms = 0u;
        sp_suc_reset(&sp_suc);
        sp_det_fail_reset(&sp_df);
        sgauto_state_reset(&ta_st);
        sgauto_compute_idle(&ta_st, &ta_cfg, sg_peel_peakmin());
        sgauto_state_reset(&man_st);
        man_st.f_neck = 1.0;
        man_st.neck_ratio = 1.0;
        pthread_mutex_unlock(&t_lock);
        sp_short_pend = 0;
        sp_short_s2_skip = 0;
    } else if (tp_ok && h_ok && HW(H_PSTATE) == 10 && s_active && strcmp(s_phase, "exposure") == 0) {
        sp_latch_geom(1, dl_app_layer() + 1); /* latch exact cured layer image while UV is exposing */
    }
    if (s_active) det_pause_check();
    gs_tick();
    if (reload) {
        gs_load();
        if (cfg_safe_now()) {
            dl_load();
            sp_load();
            ta_load();
            man_load();
        }
        tc_load();
        sl_load_set();
        char path[160], buf[32];
        double v[1] = {0};
        snprintf(path, sizeof path, "%s/TILT2", sg_csvdir);      /* only the lead angle is read from it now */
        t_lead_deg = read_small(path, buf, sizeof buf) >= 0 && parse_nums(buf, v, 1) == 1 && v[0] <= 30 ? v[0] : 0;
        t_on = !t_fail;                /* the two-stage fix is always on */
        snprintf(path, sizeof path, "%s/TILTTRACE", sg_csvdir);
        t_tracing = access(path, F_OK) == 0;
        snprintf(path, sizeof path, "%s/TILTDRV", sg_csvdir);
        t_drv = t_tracing && access(path, F_OK) == 0;
    }
    tc_reconcile();                    /* after the files are loaded (first tick: reload = 1) */
    obj = HW(T_OBJS + 4);
    if (!t_installed && t_on && obj && !(obj & 3) && HW(obj + 0x18) == T_OPS_ROM) {
        for (int i = 0; i < T_OPS_N; i++)
            t_ops[i] = HW(T_OPS_ROM + 4u * i);
        t_ops[3] = (uint32_t)(uintptr_t)t_move;
        __sync_synchronize();
        HW(obj + 0x18) = (uint32_t)(uintptr_t)t_ops;   /* one aligned word store */
        t_installed = 1;
    }
    if (t_pid != me && t_installed) {
        pthread_t th;
        pthread_attr_t at;
        t_pid = me;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 64 * 1024);
        if (pthread_create(&th, &at, tilt_thread, NULL) != 0)
            t_fail = 1, t_on = 0;      /* no switcher: the wrapper passes through */
        pthread_attr_destroy(&at);
    }
}

/* "tilt":{...} or "tilt":null for live.json */
static int sgtilt_json(char *buf, size_t len)
{
    int n;
    if (!t_ok)
        return snprintf(buf, len, ",\"tilt\":null");
    pthread_mutex_lock(&t_lock);
    n = snprintf(buf, len, ",\"tilt\":{\"on\":%d,\"inst\":%d,\"trace\":%d,\"lead\":%.1f,\"n2\":%d,"
                 "\"nsw\":%d,\"ngive\":%d,\"ncancel\":%d,\"sw_deg\":%.2f,\"late_ms\":%.1f,"
                 "\"pend\":%d,\"res\":\"%s\"",
                 t_on, t_installed, t_tracing, t_lead_deg, t_stat.n2, t_stat.nsw, t_stat.ngive,
                 t_stat.ncancel, t_stat.last_sw_deg, t_stat.last_late_ms, tp_req.pending, tp_req.res);
    pthread_mutex_unlock(&t_lock);
    if (n < (int)len) {
        double v[13];
        if (sgtilt_read(v) && h_ok && w_ok) {
            /* "s2": fast-mode profile active without custom override; "s2o": fast-mode print overridden to custom profile */
            n += snprintf(buf + n, len - (size_t)n, ",\"s2\":%d,\"s2o\":%d,\"n\":%d,\"prof\":[",
                          HW(T_PROFPTR) != 0 && HW(T_PROFPTR) != T_PROF, tp_s2_over, (int)v[0]);
            for (int i = 1; i < 13 && n < (int)len; i++)
                n += snprintf(buf + n, len - (size_t)n, "%g%s", v[i], i < 12 ? "," : "]");
        } else {
            n += snprintf(buf + n, len - (size_t)n, ",\"prof\":null");
        }
    }
    if (n < (int)len && tp_ok) {       /* the custom profile of the Tilt speed card: cust = switch, eff = used now (switch or Dynamic lift) */
        pthread_mutex_lock(&t_lock);
        n += snprintf(buf + n, len - (size_t)n, ",\"cust\":%d,\"eff\":%d,\"cv\":[", tc_on, tc_on || dl_cfg.on);
        for (int i = 0; i < 13 && n < (int)len; i++)
            n += snprintf(buf + n, len - (size_t)n, "%s%d", i ? "," : "", (int)tc_v[i]);
        if (n < (int)len)
            n += snprintf(buf + n, len - (size_t)n, "]%s", tc_have ? "" : ",\"cnone\":1");
        pthread_mutex_unlock(&t_lock);
    }
    if (n < (int)len)
        n += snprintf(buf + n, len - (size_t)n, "}");
    if (n < (int)len && tp_ok)
        n += sgtilt_slow_json(buf + n, len - (size_t)n);
    if (n < (int)len)
        n += sgtilt_gsync_json(buf + n, len - (size_t)n);
    if (n < (int)len && tp_ok && h_ok)
        n += sgtilt_dl_json(buf + n, len - (size_t)n);
    if (n < (int)len && h_ok)
        n += sgtilt_peel_json(buf + n, len - (size_t)n);
    if (n < (int)len && h_ok)
        n += sgtilt_auto_json(buf + n, len - (size_t)n);
    if (n < (int)len && h_ok)
        n += sgtilt_man_json(buf + n, len - (size_t)n);
    if (n < (int)len && h_ok)
        n += sgtilt_curve_json(buf + n, len - (size_t)n);
    if (n < (int)len && h_ok) {
        int von = 1, dm = 1, db = 0, dis = access(DET_DIS, F_OK) == 0;
        struct sp_det_fail df;
        sgvat_get_cfg(&von, &dm, &db);
        pthread_mutex_lock(&t_lock);
        df = sp_df;
        pthread_mutex_unlock(&t_lock);
        int rule_eff = ((df.state == 2 || df.pause_failed) && df.pause_rule) ? df.pause_rule : df.first_rule;
        n += snprintf(buf + n, len - (size_t)n,
                      ",\"det\":{\"ok\":%d,\"mode\":%d,\"beep\":%d,\"st\":%d,\"l\":%d,\"pl\":%d,"
                      "\"rule\":\"%s\",\"hits\":%d,\"requested\":%d,\"failed\":%d,\"ign\":%d,\"ema_st\":%.0f,\"ema_pk\":%.0f,\"pmin\":%.0f,"
                      "\"pk\":%.0f,\"cm2\":%.2f,\"st_g\":%.0f,\"sep\":%.1f,\"geom\":%.1f,\"reb\":%.0f,\"sq\":%.0f}",
                      dis ? 0 : 1, dis ? 0 : dm, db, df.state, df.first_layer, df.pause_layer,
                      sp_det_rule_name(rule_eff), df.hits_mask, df.auto_paused, df.pause_failed, df.ignored,
                      df.ema_stress, df.ema_peak_g, df.last_peak_min, df.last_peak_g, df.last_cm2, df.last_stress,
                      df.last_sep_deg, df.last_geom_deg, df.last_reb_end, df.last_squish_g);
    }
    if (n < (int)len && h_ok)
        n += sgtilt_xm_json(buf + n, len - (size_t)n);
    return n;
}
