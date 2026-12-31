/*
 * sgheat.c - resin vat heating from the dashboard (step 8.9), #included by sgtap.c after
 * sglog.c and before sgweb.c. Does what the touch screen does, from our writer thread
 * (chitu is non-PIE: fixed addresses, see docs/tank_heating.txt):
 *   - reads the vat temperature, the heater state and the settings for live.json and the
 *     CSV (column tank_c);
 *   - command "heat P TPRE H TPRINT" (sgweb.c run_cmd): P = pre-heat now 0|1,
 *     TPRE = pre-heat target, H = heating during print 0|1, TPRINT = print target (C).
 *     All checked first, then applied together: targets -> live machine params + the
 *     app's own saver (machine_param_ref.bin), H -> live ui param + ui saver; pre-heat
 *     on/off like the touch screen (heater state 3 + RAM flag; refused while printing or
 *     without a working sensor, or at/above the vat limit).
 *   - RESIN MIXING (replaces "Plate into the resin"): command "mix MIN" (0 = stop): the build plate goes to Z low (the old
 *     pre-heat position: 6 mm, 3 mm with the factory Z values), then up to Z low + 30 mm and down again, at 5 mm/s over the whole travel, for MIN
 *     minutes counted from the first arrival at Z low; it ends by rising to Z = 50 mm (also after Stop). App's own axis_move (the foreign matter guard acts on the way down); one
 *     move at a time, the next when the app logs "axis 0 is idle". Stop / pre-heat off / print job / guard trip: axis_stop (guard trip / print job: stays put), else Stop / pre-heat off: up to 50 mm.
 *     FIRST DESCENT TO Z LOW = THE FOREIGN MATTER CHECK: it runs at 2.5 mm/s (as the resin probe) with the app's guard active (cold, viscous resin
 *     made the 5 mm/s strokes trip the guard on resin drag alone). If it arrives without a trip, the live limit (+0x230) is raised to INT_MAX for the rest of the mixing
 *     (restored on stop / done / pre-heat off / print job / guard-less exit), and the strokes run at 5 mm/s; live.json heat.mixg = 1 while the guard is ignored.
 *     Idle printer, Z homed, guard armed only. The "heat" command's 5th number (old plate option) is accepted and ignored.
 * Only inside /customer/resources/chitu V1.5.9: every code word below must match before
 * anything is read or written, else heating is off (live.json "heat": null).
 * Kill switch: /customer/mod/sgheat_disable (checked at start).
 */

#include "sgheat_ctl.h"

#if SG_HAS_HEATER
static int h_range_ok;
static int h_pwm_ok;
static int32_t h_range_saved; /* under zlim_lock */
#define H_DEV      SG_H_DEV    /* heater: +0 sensor present, +4 vat C (float), +0x114 state,
                                  +0x118 ok (u8). state: 0 off, 1 print warm-up, 2 pulse, 3 pre-heat */
#define H_SETSTATE SG_H_SETSTATE /* void set_heater_state(int) */
#define H_PWM_CH   4           /* app PWM ch4 = board-link ch2 (vat heater MOSFET: 0 or 100%) */
#else
static volatile uint32_t h_dev_none;   /* 12K: no heater object; never dereferenced (h_heat = 0) */
#define H_DEV      ((uintptr_t)&h_dev_none)
#define H_SETSTATE ((uintptr_t)0)
#endif
#define H_PSTATE   SG_PSTATE   /* printer state, 10 = printing */
#define H_UI       SG_UI       /* live ui params: +0x14 heat during print, +0x15 pre-heat (RAM) */
#define H_MACH     SG_MACH     /* live machine params: +0x194 vat limit, +0x198 print target,
                                  +0x1a0 pre-heat target (int32, C) */
#define H_SAVEMACH SG_SAVE_MACH /* int save_machine_params(void), app mutex inside */
#define H_SAVEUI   SG_SAVE_UI  /* int save_ui_params(void), app mutex inside */
#define H_TMIN     20
#define H_TPREMAX  45         /* pre-heat max target (C); the page warns above 30 */
#define H_TPRTMAX  45         /* print max target (C) */

#define HW(a)  (*(volatile uint32_t *)(uintptr_t)(a))
#define HB(a)  (*(volatile uint8_t *)(uintptr_t)(a))
#define HI(a)  (*(volatile int32_t *)(uintptr_t)(a))
#define HF(a)  (*(volatile float *)(uintptr_t)(a))

static int in_chitu;                  /* set by sgtap_init: exe is the real app */
static int h_ok;                      /* 1 = core app code verified (Z axis, savers, printer state) */
static int h_heat;                    /* 1 = h_ok and target has a built-in vat heater (16K only) */

/* target-specific code words from sgaddr.h that the addresses above depend on */
#define h_sig h_sig_target

static void z_load(void);
static int parse_int(const char **p, int *v);
static int sg_mix_force(double *g_out, int *valid);

#define Z_LIMIT    (H_MACH + SG_MS_FOREIGN) /* int: foreign matter limit (I206 C) the app's guard reads at every check */
#define Z_LIM_OFF  0x7fffffff  /* legacy disabled sentinel healed at startup if ever found in flash */
#define Z_MIX_OVER_G  3500.0   /* g above air tare (2 x 20 Hz ticks = 0.10 s): stop mixing on solid obstacle */
#define Z_MIX_PEAK_G  4500.0   /* g above air tare (single-tick hard spike): instant stop during mixing */

static void sgheat_init(void)
{
    if (!in_chitu || access("/customer/mod/sgheat_disable", F_OK) == 0)
        return;
    for (unsigned i = 0; i < sizeof h_sig / sizeof h_sig[0]; i++)
        if (HW(h_sig[i].a) != h_sig[i].w)
            return;
    h_ok = 1;
    h_heat = SG_HAS_HEATER;
#if SG_HAS_HEATER
    h_range_ok = !SG_READONLY && access("/customer/mod/sgheat_range_disable", F_OK) != 0;
    for (unsigned i = 0; i < sizeof heat_range_sig_target / sizeof heat_range_sig_target[0]; i++)
        if (HW(heat_range_sig_target[i].a) != heat_range_sig_target[i].w)
            h_range_ok = 0;
    h_pwm_ok = !SG_READONLY &&
               HW(SG_DSP_PWM) == 0xe3510000u &&
               HW(SG_DSP_PWM + 4u) == 0xba000003u &&
               HW(SG_DSP_PWM + 8u) == 0xe30136b0u;
#endif
    z_load();
    if (!SG_READONLY && HI(Z_LIMIT) == Z_LIM_OFF) {
        HI(Z_LIMIT) = SG_MS_FOREIGN_DEF;
        alert_add(6, "debris",
                  "Foreign matter limit was disabled in flash — auto-restored to safe default",
                  "sg_foregin_triger_ths was 0x7fffffff at startup; restored to safe default");
    }
}

/* ---- plate move with the dashboard's pre-heat ---- */
#define Z_PTR      SG_Z_PTR    /* axis structs [axis]; Z = 0 */
#define Z_MOVE     SG_Z_MOVE   /* void axis_move(int axis, int flags, float mm, float mm_s); flags 0 = absolute */
#define Z_STOP     SG_Z_STOP   /* void axis_stop(int axis): driver stop + queues flushed + position re-read; the app's own stop path calls it for axis 0 (Z) */
#define Z_ARMED    SG_Z_ARMED  /* int: first sg calibration of the session done = foreign matter guard armed */
#define Z_MIX_SPD  5.0f        /* mm/s, the whole travel */
#define Z_CHK_SPD  2.5f        /* mm/s: the first descent to Z low (the foreign matter check), as the resin probe of the print start */
#define Z_END      50.0f       /* mm: where the plate goes when the mixing ends or is stopped */
#define Z_MIX_SPAN 30.0f       /* mm: Z high = Z low + this */
#define Z_PRE_FLEX 6.0f        /* mm: plate position while pre-heating (flex plate / not factory values) */
#define Z_PRE_STD  3.0f        /* mm: the same with the factory Z values (Flex Plate switch off, sgmach.c) */
static float z_pre_mm(void);   /* sgmach.c */

static int z_opt;              /* the old plate option: always 0 now (kept for the settings snapshot) */
static int z_quiet;            /* set by the settings restore: changing the option must not move the plate */
static volatile int z_st;      /* 0 idle, 4 a mixing stroke is moving, 5 the plate rises to 50 mm at the end or after a stop, 6 manual plate move (zmove), 7 homing Z (& tilt) */
static int home_tilt;          /* 1 = zhome also queued tilt axis homing */
static int home_idle_n;        /* consecutive ticks with homed axes idle during z_st == 7 */
static volatile int wt_busy;      /* 1 = a Wait Times Testing run owns the plate and the tilt (sgwtest.c) */
static volatile int vat_busy;     /* 1 = a Vat Debris Check run owns the plate (sgvat.c) */
static volatile int lvl_busy;     /* 1 = a Bed Leveling probe owns the plate (sglevel.c) */
static void sgvat_abort(const char *why);
static void sglevel_abort(const char *reason);
static int mix_chk;            /* 0 = the first descent (slow, guard active) not done yet, 1 = done: elevated bounded limit */
static pthread_mutex_t zlim_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_off;              /* 1 = we hold the foreign matter limit at g_val (under zlim_lock) */
static int g_saved;            /* the app's limit while g_off (under zlim_lock) */
static int g_val;              /* bounded elevated limit written to Z_LIMIT during mixing (under zlim_lock) */
static int wt_graised, wt_gsave; /* Wait Times Testing temporary foreign-matter limit override (under zlim_lock) */
static int wup_spoof, wup_saved, wup_val; /* Warm-Up Plateau Guard temporary RAM target override (under zlim_lock) */
static int h_vboost;                      /* opt-in Viscosity Auto-Heat Boost switch (persisted in sglog/HEATBOOST) */
static int h_vboost_c;                    /* live runtime boost (+0..+6 C, RAM only, under zlim_lock) */
static int h_vboost_eff_t;                /* live effective target = tprint + h_vboost_c (under zlim_lock) */
static int h_vboost_reset_req;            /* set when user changes target/hp -> sgwait resets vboost_ctl */
static volatile int z_lastdown; /* the move in progress goes down */
static volatile int mix_ph;    /* 0 off, 1 first move to Z low, 2 up, 3 down */
static float mix_hi = Z_PRE_STD + Z_MIX_SPAN; /* adaptive top height (auto-detected resin level + 5 mm, or Z low + Z_MIX_SPAN) */
static volatile int mix_air_have;
static int mix_resin_have;
static volatile double mix_air_g;
static volatile int mix_hit_stop; /* set by 20 Hz wait thread on downward force overload -> writer thread finishes mix_stop */
static int mix_over_ticks;
static volatile double mix_hit_g;
static unsigned mix_n;         /* strokes (up + down = 1) */
static uint64_t mix_end;       /* us: end of the mixing time (0 until the first arrival at Z low) */
static uint64_t mix_dur;       /* us */
static float z_tgt;            /* mm: target of the move in progress */
static uint64_t z_dead, z_fb;  /* us: give up on the stage; time+position fallback when "axis 0 is idle" is buffered */
static unsigned z_idle0, z_need, z_trig0, z_late, z_late_c;
static char z_msg[72] = "";

static void z_load(void)
{
    char path[160], buf[8];
    int fd;
    ssize_t n;
    z_opt = 0;
    h_vboost = 0;
    if (!h_heat)
        return;
    snprintf(path, sizeof path, "%s/HEATBOOST", sg_csvdir);
    fd = real_open(path, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        n = read(fd, buf, sizeof buf - 1);
        real_close(fd);
        if (n > 0 && buf[0] == '1')
            h_vboost = 1;
    }
}

static void sgheat_vboost_cmd(const char *c, char *res, size_t len)
{
    char path[160];
    int on, fd;
    if (!h_heat) {
        snprintf(res, len, "error: heating not available");
        return;
    }
    while (*c == ' ')
        c++;
    if (c[0] != '0' && c[0] != '1') {
        snprintf(res, len, "error: bad heatboost command");
        return;
    }
    on = (c[0] == '1');
    pthread_mutex_lock(&zlim_lock);
    h_vboost = on;
    if (!on) {
        h_vboost_c = 0;
        h_vboost_eff_t = 0;
        h_vboost_reset_req = 1;
    }
    pthread_mutex_unlock(&zlim_lock);
    snprintf(path, sizeof path, "%s/HEATBOOST", sg_csvdir);
    fd = real_open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd >= 0) {
        if (real_write(fd, on ? "1\n" : "0\n", 2) < 0) { /* ignore */ }
        real_close(fd);
    }
}

/* the Z axis struct when it looks right, else 0 */
static uint32_t z_axis(double *mm_step)
{
    uint32_t p = HW(Z_PTR);
    double d;
    if (p < 0x100000u || p > 0x10000000u || (p & 3))
        return 0;
    d = *(volatile double *)(uintptr_t)(p + SG_AX_MM_PER_STEP);
    if (!(d > 1e-4 && d < 1e-2) || HI(p + SG_AX_MAX_STEPS) < 100000 || HI(p + SG_AX_MAX_STEPS) > 2000000)
        return 0;
    *mm_step = d;
    return p;
}

/* Auto-recover from stock chitu foreign-matter deadlock at top of Z travel:
 * if boot sg_calibrate captures a corrupted zero (e.g. plate pressed at max stop),
 * chitu's -5 mm Z-homing back-off trips sg_trig 1/2 before print-start calibrate can
 * run, deadlocking all prints & self-inspection until reboot. Clearing Z_ARMED here
 * lets the next homing finish cleanly so chitu's own start-calibrate re-zeros and
 * re-arms Z_ARMED before descending to the vat. Kill switch: /customer/mod/zguard_disable. */
static void z_clear_deadlock(const char *why)
{
    double d;
    uint32_t p;
    if (!h_ok || !in_chitu)
        return;
    if (access("/customer/mod/zguard_disable", F_OK) == 0)
        return;
    if (!HW(Z_ARMED))
        return;
    if ((p = z_axis(&d)) && HB(p + SG_AX_STATE) == 3 && HB(p + SG_AX_HOMED)) {
        double pos = HI(p + SG_AX_POS_STEPS) * d;
        if (pos >= -1.0 && pos < SG_Z_MAX_MM - 50.0)
            return;
    }
    HW(Z_ARMED) = 0;
    snprintf(z_msg, sizeof z_msg, "auto-cleared top-Z gauge deadlock; will re-calibrate");
    alert_add(5, "calibrate", "Bad gauge zero at top of Z — guard auto-reset (will re-calibrate on next print)", why);
}

/* NULL = the plate may move (down = the move goes down); else why not */
static const char *z_why_not(int down, double *pos_mm)
{
    double d;
    uint32_t p;
    if (!h_ok || !in_chitu)
        return "plate control not available";
    if (HW(H_PSTATE) == 10 || s_active)
        return "a print job is running";
    if (!(p = z_axis(&d)))
        return "Z axis not found";
    if (HB(p + SG_AX_STATE) != 3 || !HB(p + SG_AX_HOMED))
        return "Z is not homed";
    if (down && !HW(Z_ARMED))
        return "the foreign matter guard is not armed yet (about a minute after boot)";
    *pos_mm = HI(p + SG_AX_POS_STEPS) * d;
    if (*pos_mm < -1 || *pos_mm > HI(p + SG_AX_MAX_STEPS) * d + 1)
        return "Z position unknown";
    return NULL;
}

static void z_go(float mm, float speed, double from, int st)
{
    void (*move)(int, int, float, float) = (void (*)(int, int, float, float))(uintptr_t)Z_MOVE;
    double dist = from > mm ? from - mm : mm - from;
    if (z_late) {
        unsigned arr = lg_z_idle - z_late_c;
        z_late = arr >= z_late ? 0 : z_late - arr;
    }
    z_idle0 = lg_z_idle;
    z_need = 1 + z_late;
    z_trig0 = lg_z_trig;
    z_fb = now_us() + (uint64_t)((dist / speed * 1.1 + 3.0) * 1e6);
    z_dead = now_us() + (uint64_t)((dist / speed + 20.0) * 1e6);
    z_st = st;
    z_tgt = mm;
    z_lastdown = mm < from;
    if (st == 6)
        snprintf(z_msg, sizeof z_msg, "%s %.2f mm", mm > from ? "going up to" : "going down to", (double)mm);
    else
        snprintf(z_msg, sizeof z_msg, "%s %.0f mm", mm > from ? "going up to" : "going down to", (double)mm);
    move(0, 0, mm, speed);
}

/* Real (non-overridden) foreign matter limit, even while mixing or Wait Times Testing overrides live Z_LIMIT */
static int sg_zlim_real(void)
{
    int cur;
    pthread_mutex_lock(&zlim_lock);
    cur = (int)HI(Z_LIMIT);
    if (g_off && cur == g_val)
        cur = g_saved;
    else if (wt_graised && cur == wt_graised)
        cur = wt_gsave;
    pthread_mutex_unlock(&zlim_lock);
    return cur;
}

/* Real (non-spoofed) print temperature target, even while Warm-Up Plateau Guard temporarily spoofs RAM */
static int sg_tprint_real(void)
{
    int cur = 0;
    if (!h_heat)
        return 0;
    pthread_mutex_lock(&zlim_lock);
    cur = (int)HI(H_MACH + SG_MACH_TANK_PRINT);
    if (wup_spoof && cur == wup_val)
        cur = wup_saved;
    pthread_mutex_unlock(&zlim_lock);
    return cur;
}

static void sg_tprint_spoof(int val)
{
    if (!h_heat || SG_READONLY)
        return;
    pthread_mutex_lock(&zlim_lock);
    if (!wup_spoof)
        wup_saved = (int)HI(H_MACH + SG_MACH_TANK_PRINT);
    wup_val = val;
    HI(H_MACH + SG_MACH_TANK_PRINT) = (uint32_t)val;
    wup_spoof = 1;
    pthread_mutex_unlock(&zlim_lock);
}

static void sg_tprint_restore(void)
{
    pthread_mutex_lock(&zlim_lock);
    if (wup_spoof) {
        if (h_heat && !SG_READONLY && (int)HI(H_MACH + SG_MACH_TANK_PRINT) == wup_val)
            HI(H_MACH + SG_MACH_TANK_PRINT) = (uint32_t)wup_saved;
        wup_spoof = 0;
    }
    pthread_mutex_unlock(&zlim_lock);
}

static void sg_print_range_locked(int request)
{
#if SG_HAS_HEATER
    if (h_range_ok) {
        unsigned mode = HW(H_DEV + 0x114);
        pheat_range_update(&HI(H_MACH + SG_MACH_TANK_RANGE2), &h_range_saved,
                           request && (mode == 0 || mode == 2));
    }
#else
    (void)request;
#endif
}

static void sg_print_range(int request)
{
#if SG_HAS_HEATER
    if (!h_range_ok)
        return;
    pthread_mutex_lock(&zlim_lock);
    sg_print_range_locked(request);
    pthread_mutex_unlock(&zlim_lock);
#else
    (void)request;
#endif
}

/* Implemented in sgtilt.c (same translation unit, included after sgheat.c). */
static void sgtilt_mach_save_enter(int *sl_was, int *flat_was);
static void sgtilt_mach_save_leave(int sl_was, int flat_was);

/* Restore RAM overrides before the machine saver. The next 20 Hz print
 * tick re-applies range2 only if it still needs a pulse. */
static int sg_save_mach_raw(void)
{
    int rc, swapped = 0, t_swapped = 0;
    int32_t tmp_val = 0, real_val = 0, t_tmp = 0, t_real = 0;
    if (!h_ok)
        return -1;
    pthread_mutex_lock(&zlim_lock);
    tmp_val = HI(Z_LIMIT);
    if (g_off && tmp_val == g_val) {
        real_val = g_saved;
        HI(Z_LIMIT) = (uint32_t)real_val;
        swapped = 1;
    } else if (wt_graised && tmp_val == wt_graised) {
        real_val = wt_gsave;
        HI(Z_LIMIT) = (uint32_t)real_val;
        swapped = 1;
    }
    if (h_heat && wup_spoof) {
        t_tmp = HI(H_MACH + SG_MACH_TANK_PRINT);
        if (t_tmp == wup_val) {
            t_real = wup_saved;
            HI(H_MACH + SG_MACH_TANK_PRINT) = (uint32_t)t_real;
            t_swapped = 1;
        }
    }
    sg_print_range_locked(0);
    rc = ((int (*)(void))(uintptr_t)H_SAVEMACH)();
    if (swapped && HI(Z_LIMIT) == real_val)
        HI(Z_LIMIT) = tmp_val;
    if (t_swapped && HI(H_MACH + SG_MACH_TANK_PRINT) == t_real)
        HI(H_MACH + SG_MACH_TANK_PRINT) = t_tmp;
    pthread_mutex_unlock(&zlim_lock);
    return rc;
}

static int sg_save_mach(void)
{
    int rc, sl_was = 0, flat_was = 0;
    if (!h_ok)
        return -1;
    sgtilt_mach_save_enter(&sl_was, &flat_was);
    rc = sg_save_mach_raw();
    sgtilt_mach_save_leave(sl_was, flat_was);
    return rc;
}

/* raise foreign matter limit to bounded ceiling (SG_MS_FOREIGN_HI) after a clean slow descent; never 0x7fffffff */
static void guard_off(void)
{
    if (SG_READONLY)
        return;
    pthread_mutex_lock(&zlim_lock);
    if (!g_off) {
        g_saved = (int)HI(Z_LIMIT);
        g_val = g_saved < SG_MS_FOREIGN_HI ? SG_MS_FOREIGN_HI : g_saved;
        HI(Z_LIMIT) = (uint32_t)g_val;
        g_off = 1;
    }
    pthread_mutex_unlock(&zlim_lock);
}

static void guard_restore(void)
{
    pthread_mutex_lock(&zlim_lock);
    if (g_off) {
        if (!SG_READONLY && (int)HI(Z_LIMIT) == g_val) /* the user may have changed it meanwhile: then leave it */
            HI(Z_LIMIT) = (uint32_t)g_saved;
        g_off = 0;
    }
    pthread_mutex_unlock(&zlim_lock);
}

/* stop the mixing (or any plate move of ours) at once and send the plate up to Z_END */
static void mix_stop(const char *why)
{
    double pos;
    const char *w;
    struct timespec ts = {0, 300000000};
    int was = mix_ph || z_st;
    guard_restore();
    mix_ph = 0;
    z_st = 0;
    if (!was)
        return;
    ((void (*)(int))(uintptr_t)Z_STOP)(0);
    nanosleep(&ts, NULL);                      /* the idle line of the stopped move must not count for the next one */
    z_late = 0;
    if ((w = z_why_not(0, &pos))) {
        snprintf(z_msg, sizeof z_msg, "stopped: %s", w);
        return;
    }
    if (pos < Z_END - 0.1) {
        z_go(Z_END, Z_MIX_SPD, pos, 5);
        snprintf(z_msg, sizeof z_msg, "%s: going up to %.0f mm", why, (double)Z_END);
    } else {
        snprintf(z_msg, sizeof z_msg, "%s", why);
    }
}

/* "mix MIN": MIN minutes of mixing, 0 = stop */
static void sgheat_mix_cmd(const char *c, char *res, size_t len)
{
    int min;
    double pos, d;
    uint32_t p;
    const char *why;
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!h_ok) {
        snprintf(res, len, "error: plate control not available");
        return;
    }
    if (!parse_int(&c, &min)) {
        snprintf(res, len, "error: bad mix command");
        return;
    }
    if (min == 0) {
        if (mix_ph)
            mix_stop("mixing stopped");
        return;
    }
    if (wt_busy || vat_busy || lvl_busy) {
        snprintf(res, len, "error: a plate test is running");
        return;
    }
    if (mix_ph || z_st) {
        snprintf(res, len, "error: the plate is still moving");
        return;
    }
    if ((why = z_why_not(1, &pos)) || !(p = z_axis(&d))) {
        snprintf(res, len, "error: %s", why ? why : "Z axis not found");
        return;
    }
    if (z_pre_mm() + Z_MIX_SPAN > HI(p + SG_AX_MAX_STEPS) * d - 0.5) {
        snprintf(res, len, "error: Z high (%.0f mm) is beyond the travel of the Z axis", (double)(z_pre_mm() + Z_MIX_SPAN));
        return;
    }
    mix_n = 0;
    mix_end = 0;
    mix_chk = 0;
    mix_hit_stop = 0;
    mix_over_ticks = 0;
    z_late = 0;
    mix_hi = z_pre_mm() + Z_MIX_SPAN;
    mix_air_have = 0;
    mix_resin_have = 0;
    if (pos >= z_pre_mm() + Z_MIX_SPAN - 6.0) {
        double g;
        int ok;
        if (sg_mix_force(&g, &ok) && ok) {
            mix_air_g = g;
            mix_air_have = 1;
        }
    }
    mix_dur = (uint64_t)min * 60000000ull;
    if (pos > z_pre_mm() + 0.1 || pos < z_pre_mm() - 0.1) {
        mix_ph = 1;
        z_go(z_pre_mm(), pos > z_pre_mm() ? Z_CHK_SPD : Z_MIX_SPD, pos, 4);
    } else {
        mix_ph = 2;
        mix_end = now_us() + mix_dur;
        z_go(mix_hi, Z_MIX_SPD, pos, 4);
    }
}

/* "zmove top" | "zmove floor" | "zmove +N" | "zmove -N" | "zmove N" */
static void sgheat_zmove_cmd(const char *c, char *res, size_t len)
{
    double pos, d, max_z, tgt;
    uint32_t p;
    const char *why;
    int rel = 0;
    float spd;
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!h_ok) {
        snprintf(res, len, "error: plate control not available");
        return;
    }
    if (wt_busy || vat_busy || lvl_busy) {
        snprintf(res, len, "error: a plate test is running");
        return;
    }
    if (mix_ph || z_st) {
        snprintf(res, len, "error: the plate is still moving");
        return;
    }
    while (*c == ' ')
        c++;
    if (!(p = z_axis(&d))) {
        snprintf(res, len, "error: Z axis not found");
        return;
    }
    max_z = HI(p + SG_AX_MAX_STEPS) * d;
    if (max_z > SG_Z_MAX_MM)
        max_z = SG_Z_MAX_MM;
    if (strncmp(c, "top", 3) == 0 && (unsigned char)c[3] <= ' ') {
        tgt = max_z;
    } else if (strncmp(c, "floor", 5) == 0 && (unsigned char)c[5] <= ' ') {
        tgt = (double)z_pre_mm();
    } else {
        if (*c == '+') {
            rel = 1;
            c++;
        } else if (*c == '-') {
            rel = -1;
            c++;
        }
        if (*c < '0' || *c > '9') {
            snprintf(res, len, "error: zmove top|floor|[+-]MM");
            return;
        }
        tgt = parse_k(c);
    }
    if ((why = z_why_not(0, &pos))) {
        snprintf(res, len, "error: %s", why);
        return;
    }
    if (rel)
        tgt = pos + rel * tgt;
    if (tgt < 0.0)
        tgt = 0.0;
    if (tgt > max_z)
        tgt = max_z;
    if (tgt < pos - 0.01 && (why = z_why_not(1, &pos))) {
        snprintf(res, len, "error: %s", why);
        return;
    }
    if (tgt > pos - 0.01 && tgt < pos + 0.01) {
        snprintf(res, len, "ok: already at %.2f mm", pos);
        return;
    }
    if (tgt < pos && tgt < 50.0) {
        spd = Z_CHK_SPD;
    } else {
        float mspd = HF(H_MACH + SG_MACH_MIX_SPD);
        spd = (mspd >= 1.0f && mspd <= 12.0f) ? mspd : Z_MIX_SPD;
    }
    z_late = 0;
    z_go((float)tgt, spd, pos, 6);
    snprintf(res, len, "ok: moving to %.2f mm", tgt);
}

/* "zstop": halt Z axis motion immediately (manual move or mixing) */
static void sgheat_zstop_cmd(char *res, size_t len)
{
    if (!h_ok) {
        snprintf(res, len, "error: plate control not available");
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active) {
        snprintf(res, len, "error: a print job is running");
        return;
    }
    if (vat_busy)
        sgvat_abort("Stopped by user");
    if (lvl_busy)
        sglevel_abort("Stopped by user");
    if (z_st == 7 && home_tilt)
        ((void (*)(int))(uintptr_t)Z_STOP)(1);
    guard_restore();
    mix_ph = 0;
    z_st = 0;
    z_late = 0;
    home_tilt = 0;
    home_idle_n = 0;
    ((void (*)(int))(uintptr_t)Z_STOP)(0);
    snprintf(z_msg, sizeof z_msg, "stopped");
    snprintf(res, len, "ok: Z stopped");
}

static uint32_t xm_axis(double *dps);

/* "zhome": run stock homing sequence on Z (and tilt when available) to unlock unhomed axes */
static void sgheat_zhome_cmd(char *res, size_t len)
{
    double d, td, max_z;
    uint32_t p;
    int tilt_ok;
    float z_home;
    void (*move)(int, int, float, float);
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!h_ok || !in_chitu) {
        snprintf(res, len, "error: plate control not available");
        return;
    }
    if (HW(H_PSTATE) == 10 || s_active) {
        snprintf(res, len, "error: a print job is running");
        return;
    }
    if (wt_busy || vat_busy || lvl_busy) {
        snprintf(res, len, "error: a plate test is running");
        return;
    }
    if (mix_ph || z_st) {
        snprintf(res, len, "error: the plate is still moving");
        return;
    }
    if (!(p = z_axis(&d))) {
        snprintf(res, len, "error: Z axis not found");
        return;
    }
    max_z = HI(p + SG_AX_MAX_STEPS) * d;
    if (max_z > SG_Z_MAX_MM)
        max_z = SG_Z_MAX_MM;
    z_home = (float)(max_z * 2.0 + 20.0);
    tilt_ok = xm_axis(&td) != 0;
    move = (void (*)(int, int, float, float))(uintptr_t)Z_MOVE;
    /* Z axis (0): fast home to max stop using configured home_speed[0], back off 5 mm, slow final home */
    {
        float hspd = *(volatile float *)(uintptr_t)(p + SG_AX_HSPD);
        if (!(hspd >= 2.0f && hspd <= 10.0f))
            hspd = 4.5f;
        move(0, 0xd, z_home, hspd);
        move(0, 0x1, -5.0f, hspd);
        move(0, 0xd, z_home, 1.0f);
    }
    /* Tilt axis (1): fast home to max stop, back off 60 deg, final home, return flat to 0 deg */
    if (tilt_ok) {
        move(1, 0xd, 280.0f, 36.0f);
        move(1, 0x1, -60.0f, 36.0f);
        move(1, 0xd, 280.0f, 36.0f);
        move(1, 0x0, 0.0f, 36.0f);
    }
    z_st = 7;
    home_tilt = tilt_ok;
    home_idle_n = 0;
    z_dead = now_us() + 180000000ull;
    snprintf(z_msg, sizeof z_msg, "homing Z%s...", tilt_ok ? " & tilt" : "");
    snprintf(res, len, "ok: homing Z%s", tilt_ok ? " & tilt" : "");
}

/* 20 Hz active force overload guard during downward resin mixing strokes (called from sgwait.c while idle) */
static void sgheat_mix_guard_step(void)
{
    double g;
    int ok;
    if (!h_ok || !in_chitu || SG_READONLY)
        return;
    if (z_st != 4 || mix_ph != 3 || !z_lastdown || !mix_air_have || mix_hit_stop) {
        mix_over_ticks = 0;
        return;
    }
    if (sg_mix_force(&g, &ok) && ok) {
        double g_rel = g - mix_air_g;
        if (g_rel >= Z_MIX_PEAK_G || (g_rel >= Z_MIX_OVER_G && ++mix_over_ticks >= 2)) {
            ((void (*)(int))(uintptr_t)Z_STOP)(0);
            mix_hit_g = g_rel;
            mix_hit_stop = 1;
            mix_over_ticks = 0;
        } else if (g_rel < Z_MIX_OVER_G) {
            mix_over_ticks = 0;
        }
    }
}

/* every 0.5 s from the writer thread: next stroke when the app says the axis is idle */
static void sgheat_tick(void)
{
    double pos;
    const char *why;
    if (g_off && (!mix_ph || HW(H_PSTATE) == 10 || s_active))
        guard_restore();
    if (mix_hit_stop) {
        double hg = mix_hit_g;
        char amsg[96], araw[104];
        mix_hit_stop = 0;
        mix_over_ticks = 0;
        mix_stop("stopped: unexpected force in vat");
        snprintf(amsg, sizeof amsg, "Resin mixing stopped: unexpected %.0f g force — check vat for debris!", hg);
        snprintf(araw, sizeof araw, "mix_overload %.0f g above air tare (limit %.0f g)", hg, Z_MIX_OVER_G);
        alert_add(6, "debris", amsg, araw);
        return;
    }
    if (!z_st)
        return;
    if (z_st == 7) {
        if (HW(H_PSTATE) == 10 || s_active) {
            z_st = 0;
            home_tilt = 0;
            home_idle_n = 0;
            snprintf(z_msg, sizeof z_msg, "stopped: a print job started");
        } else if (now_us() > z_dead) {
            z_st = 0;
            home_tilt = 0;
            home_idle_n = 0;
            snprintf(z_msg, sizeof z_msg, "stopped: homing did not finish in time");
        } else {
            double d, td;
            uint32_t zp = z_axis(&d);
            uint32_t tp = home_tilt ? xm_axis(&td) : 0;
            int z_done = zp && HB(zp + SG_AX_STATE) == 3 && HB(zp + SG_AX_HOMED);
            int t_done = !home_tilt || (tp && HB(tp + SG_AX_STATE) == 3 && HB(tp + SG_AX_HOMED));
            if (z_done && t_done) {
                if (++home_idle_n >= 3) {      /* ~1.5 s both idle & homed: clears transient gaps between queued Z/tilt moves */
                    snprintf(z_msg, sizeof z_msg, "homed Z%s", home_tilt ? " & tilt" : "");
                    z_st = 0;
                    home_tilt = 0;
                    home_idle_n = 0;
                }
            } else {
                home_idle_n = 0;
            }
        }
        return;
    }
    if (lg_z_trig != z_trig0) {
        mix_ph = 0;
        z_st = 0;
        snprintf(z_msg, sizeof z_msg, "stopped: the foreign matter guard tripped");
    } else if (HW(H_PSTATE) == 10 || s_active) {
        mix_ph = 0;
        z_st = 0;
        snprintf(z_msg, sizeof z_msg, "stopped: a print job started");
    } else {
        int done = 0;
        if ((mix_ph == 1 || mix_ph == 2 || (mix_ph == 3 && mix_n == 0)) && !mix_resin_have) {
            double d_z, g;
            uint32_t pz = z_axis(&d_z);
            int ok;
            if (pz && sg_mix_force(&g, &ok) && ok) {
                double z_now = HI(pz + 0x50) * d_z;
                if (z_now >= z_pre_mm() + Z_MIX_SPAN - 6.0) {
                    if (!mix_air_have || g < mix_air_g) {
                        mix_air_g = g;
                        mix_air_have = 1;
                    }
                } else if (mix_ph != 2 && mix_air_have && z_now >= z_pre_mm() + 0.5 && z_now <= z_pre_mm() + Z_MIX_SPAN - 5.0 && (g - mix_air_g) > 12.0) {
                    float hi = (float)(z_now + 5.0);
                    float lo_min = z_pre_mm() + 8.0f;
                    float hi_max = z_pre_mm() + Z_MIX_SPAN;
                    if (hi < lo_min) hi = lo_min;
                    if (hi > hi_max) hi = hi_max;
                    mix_hi = hi;
                    mix_resin_have = 1;
                }
            }
        }
        if (lg_z_idle - z_idle0 >= z_need) {
            z_late = 0;
            done = 1;
        } else if (now_us() > z_fb) {
            double d;
            uint32_t p = z_axis(&d);
            if (p) {
                double z = HI(p + SG_AX_POS_STEPS) * d;
                if (z > (double)z_tgt - 0.05 && z < (double)z_tgt + 0.05) {
                    z_late++;
                    z_late_c = lg_z_idle;
                    done = 1;
                }
            }
        }
        if (done) {
            if (z_st == 5) {
                snprintf(z_msg, sizeof z_msg, "plate at %.0f mm", (double)z_tgt);
                z_st = 0;
            } else if (z_st == 6) {
                snprintf(z_msg, sizeof z_msg, "plate at %.2f mm", (double)z_tgt);
                z_st = 0;
            } else if ((why = z_why_not(1, &pos))) {
                mix_ph = 0;
                z_st = 0;
                snprintf(z_msg, sizeof z_msg, "stopped: %s", why);
            } else if (mix_ph == 1 || mix_ph == 3) {             /* at Z low */
                if (!mix_chk && z_lastdown) {                    /* the slow descent ended without a trip: no foreign matter */
                    mix_chk = 1;
                    guard_off();
                }
                if (mix_ph == 1)
                    mix_end = now_us() + mix_dur;
                else
                    mix_n++;
                if (now_us() >= mix_end) {
                    mix_ph = 0;
                    z_st = 0;
                    if (pos < Z_END - 0.1) {
                        z_go(Z_END, Z_MIX_SPD, pos, 5);
                        snprintf(z_msg, sizeof z_msg, "mixing done: going up to %.0f mm", (double)Z_END);
                    } else {
                        snprintf(z_msg, sizeof z_msg, "mixing done");
                    }
                } else {
                    mix_ph = 2;
                    z_go(mix_hi, Z_MIX_SPD, pos, 4);
                }
            } else {                                              /* at Z high */
                mix_ph = 3;
                z_go(z_pre_mm(), mix_chk ? Z_MIX_SPD : Z_CHK_SPD, pos, 4);
            }
        } else if (now_us() > z_dead) {
            mix_ph = 0;
            z_st = 0;
            snprintf(z_msg, sizeof z_msg, "stopped: the move did not finish in time");
        }
    }
}

/* vat temperature for the CSV: 1 = valid */
/* Emergency vat heater shutoff: called on stock power_detect events (before power_off_detect_routine
 * calls exit(0)) and from our shared-library destructor on process exit. Prevents the board-link MCU
 * from holding the 128 W heater MOSFET latched ON if chitu exits while heat_control is active. */
static void sgheat_emergency_off(void)
{
#if SG_HAS_HEATER
    if (!h_heat || SG_READONLY || !is_owner())
        return;
    ((void (*)(int))(uintptr_t)H_SETSTATE)(0);
    if (h_pwm_ok)
        ((int (*)(int, int))(uintptr_t)SG_DSP_PWM)(H_PWM_CH, 0);
    lg_heat_on = 0;
#endif
}

#if SG_HAS_HEATER
__attribute__((destructor)) static void sgheat_on_exit(void)
{
    sgheat_emergency_off();
}
#endif

/* 1 = the tank heater output is on right now (the app's "heat_control on" / "off" lines and a heater mode other than 0): the datalog columns heat_on */
static int sgheat_out(void)
{
    return h_heat && lg_heat_on && HW(H_DEV + 0x114) != 0;
}

static int sgheat_temp(double *c)
{
    float t;
    if (!h_heat || !HW(H_DEV))
        return 0;
    t = HF(H_DEV + 4);
    if (!(t > -40 && t < 150))
        return 0;
    *c = t;
    return 1;
}

/* "heat":{...} or "heat":null for live.json */
static int sgheat_json(char *buf, size_t len)
{
    double t;
    char ts[16] = "null";
    int mixleft;
    if (!h_ok)
        return snprintf(buf, len, ",\"heat\":null");
    mixleft = mix_ph == 1 ? -1 : mix_ph ? (int)(mix_end > now_us() ? (mix_end - now_us()) / 1000000 : 0) : 0;
    if (!h_heat)
        return snprintf(buf, len, ",\"heat\":{\"has_heater\":0,\"t\":null,\"sensor\":0,\"ready\":0,\"state\":0,\"on\":0,"
                        "\"printing\":%d,\"pre\":0,\"hp\":0,\"tpre\":0,\"tprint\":0,\"max\":0,"
                        "\"vboost\":0,\"boost\":0,\"eff_t\":0,"
                        "\"mixg\":%d,\"mix\":%d,\"mixleft\":%d,\"mixn\":%u,\"mixlo\":%.1f,\"mixhi\":%.1f,\"zmove\":%d,\"zmsg\":\"%s\"}",
                        HW(H_PSTATE) == 10, g_off, mix_ph, mixleft,
                        mix_n, (double)z_pre_mm(), (double)(mix_ph ? mix_hi : z_pre_mm() + Z_MIX_SPAN), z_st, z_msg);
    {
        int vb_en, vb_c, vb_eff, tpr = sg_tprint_real();
        pthread_mutex_lock(&zlim_lock);
        vb_en = h_vboost;
        vb_c = h_vboost_c;
        vb_eff = h_vboost_eff_t > 0 ? h_vboost_eff_t : tpr;
        pthread_mutex_unlock(&zlim_lock);
        if (sgheat_temp(&t))
            snprintf(ts, sizeof ts, "%.2f", t);
        return snprintf(buf, len, ",\"heat\":{\"has_heater\":1,\"t\":%s,\"sensor\":%u,\"ready\":%u,\"state\":%u,\"on\":%d,"
                        "\"printing\":%d,\"pre\":%u,\"hp\":%u,\"tpre\":%d,\"tprint\":%d,\"max\":%d,"
                        "\"vboost\":%d,\"boost\":%d,\"eff_t\":%d,"
                        "\"mixg\":%d,\"mix\":%d,\"mixleft\":%d,\"mixn\":%u,\"mixlo\":%.1f,\"mixhi\":%.1f,\"zmove\":%d,\"zmsg\":\"%s\"}",
                        ts, (unsigned)(HW(H_DEV) != 0), (unsigned)HB(H_DEV + 0x118),
                        (unsigned)HW(H_DEV + 0x114), lg_heat_on && HW(H_DEV + 0x114) != 0, HW(H_PSTATE) == 10, (unsigned)HB(H_UI + 0x15),
                        (unsigned)HB(H_UI + 0x14), (int)HI(H_MACH + SG_MACH_TANK_PRE), tpr,
                        (int)HI(H_MACH + SG_MACH_TANK_MAX), vb_en, vb_c, vb_eff, g_off, mix_ph, mixleft,
                        mix_n, (double)z_pre_mm(), (double)(mix_ph ? mix_hi : z_pre_mm() + Z_MIX_SPAN), z_st, z_msg);
    }
}

static int parse_int(const char **p, int *v)
{
    const char *s = *p;
    while (*s == ' ')
        s++;
    if (*s < '0' || *s > '9')
        return 0;
    *v = (int)parse_u(s);
    while (*s >= '0' && *s <= '9')
        s++;
    *p = s;
    return 1;
}

/* "P TPRE H TPRINT" -> res "ok" or "error: ..." */
static void sgheat_cmd(const char *c, char *res, size_t len)
{
    int pre, tpre, hp, tprint, max, cur_pre, zopt = -1;
    double t;
    void (*set_state)(int) = (void (*)(int))(uintptr_t)H_SETSTATE;
    int (*save_ui)(void) = (int (*)(void))(uintptr_t)H_SAVEUI;
    int save_u = 0;

    if (!h_heat) {
        snprintf(res, len, "error: heating not available (unknown app version or disabled)");
        return;
    }
    if (!parse_int(&c, &pre) || !parse_int(&c, &tpre) || !parse_int(&c, &hp) ||
        !parse_int(&c, &tprint) || pre > 1 || hp > 1) {
        snprintf(res, len, "error: bad heat command");
        return;
    }
    if (parse_int(&c, &zopt) && zopt > 1) {
        snprintf(res, len, "error: bad heat command");
        return;
    }
    max = HI(H_MACH + SG_MACH_TANK_MAX);
    if (tpre < H_TMIN || tpre > H_TPREMAX || tprint < H_TMIN || tprint > H_TPRTMAX ||
        tpre >= max || tprint >= max) {
        snprintf(res, len, "error: temperature out of range (pre-heat %d-%d C, print %d-%d C, "
                 "below the %d C limit)", H_TMIN, H_TPREMAX, H_TMIN, H_TPRTMAX, max);
        return;
    }
    cur_pre = HB(H_UI + 0x15);
    if (pre && !cur_pre) {                        /* the touch screen's checks */
        if (HW(H_PSTATE) == 10) {
            snprintf(res, len, "error: no pre-heat while printing");
            return;
        }
        if (!HW(H_DEV) || !sgheat_temp(&t)) {
            snprintf(res, len, "error: vat temperature sensor not found");
            return;
        }
        if (!HB(H_DEV + 0x118)) {
            snprintf(res, len, "error: vat heater not ready");
            return;
        }
        if (t >= max) {
            snprintf(res, len, "error: vat already at the %d C limit", max);
            return;
        }
    }
    /* all checked: apply */
    if (HI(H_MACH + SG_MACH_TANK_PRE) != tpre || sg_tprint_real() != tprint) {
        pthread_mutex_lock(&zlim_lock);
        wup_spoof = 0;
        h_vboost_c = 0;
        h_vboost_eff_t = tprint;
        h_vboost_reset_req = 1;
        HI(H_MACH + SG_MACH_TANK_PRE) = tpre;
        HI(H_MACH + SG_MACH_TANK_PRINT) = tprint;
        pthread_mutex_unlock(&zlim_lock);
        if (sg_save_mach() != 0)
            snprintf(res, len, "error: targets set, but saving machine_param_ref.bin failed");
    }
    if (HB(H_UI + 0x14) != hp) {
        HB(H_UI + 0x14) = (uint8_t)hp;
        if (!hp) {
            pthread_mutex_lock(&zlim_lock);
            h_vboost_c = 0;
            h_vboost_eff_t = 0;
            h_vboost_reset_req = 1;
            pthread_mutex_unlock(&zlim_lock);
        }
        save_u = 1;
    }
    if (pre && !cur_pre) {
        set_state(3);
        HB(H_UI + 0x15) = 1;
        save_u = 1;
    } else if (!pre && cur_pre) {
        if (HW(H_DEV + 0x114) == 3)               /* never stop the print heating */
            set_state(0);
        HB(H_UI + 0x15) = 0;
        save_u = 1;
    }
    if (!pre && mix_ph)                           /* pre-heat off ends the mixing */
        mix_stop("mixing stopped");
    if (save_u && save_ui() != 0)
        snprintf(res, len, "error: set, but saving ui_param_ref.bin failed");
}
