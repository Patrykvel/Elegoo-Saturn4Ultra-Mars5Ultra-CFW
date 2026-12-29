/*
 * sgfan.c - Smart Auto / Manual UV cooling fan PWM controller (#included by sgtap.c).
 *
 * Drives the printer's hardware PWM cooling fan (12K/M5U: SoC PWM1 ch 2; 16K: FPGA SPI PWM ch 3)
 * using 25 kHz ultrasonic PWM (where SG_DSP_PWM_FREQ != 0) to eliminate 200 Hz coil whine, and
 * mirrors the duty (0..255) into live RAM SG_MACH + SG_MS_FAN_PWM (never saved to flash) so
 * chitu's per-layer fan_ctrl() calls never fight our speed setting.
 *
 * OFF by default. Disabled completely if /customer/mod/sgfan_disable exists or if any
 * machine-code signature word in fan_sig_target[] differs from the running chitu binary.
 *
 * Modes (fan_en):
 *   - 0 (OFF / stock): stock chitu fan control (100% during print, 0% idle). Switching OFF
 *     cleanly restores SG_MACH + SG_MS_FAN_PWM, stock PWM frequency, and stock duty via
 *     0 -> period -> duty so the PWM hardware never glitches or whines.
 *   - 1 (Manual): fixed fan_speed (35..100%) while printing, 0% while idle, plus hard
 *     40 C thermal safety override (raw temp >= 40 C for 2 s -> 100% until <= 36 C) and
 *     sensor fail-safe (< 5 C, > 95 C, or NaN -> 100%).
 *   - 2 (Auto): fixed 30..40 C temperature curve (35% at <= 30 C linearly to 100% at >= 40 C)
 *     driven by a symmetric EMA (tau = 25 s) on SG_UV_TEMP with +/-0.7% fractional hysteresis
 *     and a 1% / 1.5 s slew-rate ramp (no jarring multi-percent jumps), plus hard 40 C thermal
 *     safety override, sensor fail-safe, and post-print cool-down
 *     (if > 33 C at print end, runs at 40% until <= 30 C or 60 s max).
 *
 * Kickstart: drives 100% for 1 tick (0.5 s) when spinning up from rest to < 60%.
 * Idle test: 10 s auto-off manual test while not printing.
 */

#define FAN_DIS          "/customer/mod/sgfan_disable"
#define FAN_PWM_HZ       25000                  /* 25 kHz ultrasonic PWM: eliminates 200 Hz coil whine */
#define FAN_STOCK_MACH   255                    /* stock SG_MACH + SG_MS_FAN_PWM = 255 (100%) */
#define FAN_TEST_US      (10ULL * 1000000ULL)   /* 10 s auto-off idle fan test */
#define FAN_COOL_US      (60ULL * 1000000ULL)   /* 60 s max post-print cool-down in Auto mode */

#define FAN_MIN_PCT      35                     /* minimum fan duty % (guarantees reliable startup) */
#define FAN_AUTO_TLOW    30.0f                  /* Auto curve start temp (C -> 35%) */
#define FAN_AUTO_THIGH   40.0f                  /* Auto curve full-speed temp (C -> 100%) */

#define FAN_T_CRIT       40.0f                  /* hard thermal safety override -> 100% (C) */
#define FAN_T_SAFE       36.0f                  /* hysteresis release for thermal override (C) */
#define FAN_HOT_TICKS    4                      /* 4 x 0.5 s = 2.0 s confirm before tripping hot */
#define FAN_T_MIN_OK     5.0f                   /* sensor sanity low bound (C) */
#define FAN_T_MAX_OK     95.0f                  /* sensor sanity high bound (C) */
#define FAN_COOL_START   33.0f                  /* start post-print cool-down if UV > 33 C */
#define FAN_COOL_STOP    30.0f                  /* stop post-print cool-down when UV <= 30 C */
#define FAN_COOL_PCT     40                     /* post-print cool-down duty % */
#define FAN_EMA_ALPHA    0.02f                  /* symmetric EMA: dt=0.5s / tau=25s */
#define FAN_HYST_PCT     0.7f                   /* +/-0.7% (~0.11 C) hysteresis to prevent 1% chatter */
#define FAN_SLEW_TICKS   3                      /* max 1% step every 3 ticks (1.5 s) for smooth ramp */
#define FAN_KICK_TICKS   1                      /* 1 x 0.5 s = 0.5 s at 100% kickstart from rest */

static int fan_ok = -1;            /* -1 unchecked, 0 disabled/mismatch, 1 ready */
static int fan_en = 0;             /* 0 = OFF (stock), 1 = Manual, 2 = Auto (30..40 C curve) */
static int fan_speed = 60;         /* manual speed % (35..100) */

#if SG_DSP_PWM_FREQ
static int fan_orig_hz = -1;       /* saved stock fan PWM frequency Hz (typically 200) */
#endif
static int fan_hz_set = 0;         /* 1 = ultrasonic FAN_PWM_HZ currently applied */
static int fan_mach_dirty = 0;     /* 1 = we modified live SG_MACH + SG_MS_FAN_PWM */
static int fan_healed = 0;         /* 1 = verified/healed poisoned SG_MACH + SG_MS_FAN_PWM */
static int fan_we_drove = 0;       /* 1 = we actively drove fan PWM */
static int fan_applied = -1;       /* last PWM % we applied */
static int fan_cur_pct = 0;        /* live PWM % read from pwm_get() */
static int fan_kick_ticks = 0;     /* remaining kickstart ticks at 100% */
static int fan_test_pct = 0;       /* idle test PWM % (0 = inactive) */
static uint64_t fan_test_until = 0;/* monotonic us deadline for idle test */
static int fan_prev_printing = 0;  /* previous tick printing state (edge detect for cool-down) */
static uint64_t fan_cool_until = 0;/* monotonic us deadline for post-print cool-down */
static float fan_ema = 0.0f;       /* symmetric EMA filtered UV LED temperature (C) */
static int fan_ema_valid = 0;      /* 1 = fan_ema initialized with valid sensor reading */
static int fan_hot = 0;            /* 1 = hard thermal safety override active */
static int fan_hot_cnt = 0;        /* consecutive ticks >= FAN_T_CRIT */
static int fan_slew_cnt = 0;       /* ticks accumulated toward next 1% Auto ramp step */
static const char *fan_state = "off";

static int fan_check_sig(void)
{
    if (fan_ok >= 0)
        return fan_ok;
    if (!in_chitu || access(FAN_DIS, F_OK) == 0) {
        fan_ok = 0;
        return 0;
    }
    for (size_t i = 0; i < sizeof fan_sig_target / sizeof fan_sig_target[0]; i++) {
        if (*(const volatile uint32_t *)(uintptr_t)fan_sig_target[i].a != fan_sig_target[i].w) {
            fan_ok = 0;
            return 0;
        }
    }
    fan_ok = 1;
    return 1;
}

static int fan_parse_int(const char **sp, int *out)
{
    const char *p = *sp;
    int neg = 0, val = 0, any = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '-') {
        neg = 1;
        p++;
    } else if (*p == '+') {
        p++;
    }
    while (*p >= '0' && *p <= '9') {
        if (val < 100000)
            val = val * 10 + (*p - '0');
        any = 1;
        p++;
    }
    if (!any)
        return 0;
    *out = neg ? -val : val;
    *sp = p;
    return 1;
}

static void fan_clamp_cfg(void)
{
    if (fan_en < 0) fan_en = 0;
    if (fan_en > 2) fan_en = 2;
    if (fan_speed < FAN_MIN_PCT) fan_speed = FAN_MIN_PCT;
    if (fan_speed > 100) fan_speed = 100;
}

static int fan_read_uv_temp(float *out)
{
    float t = *(const volatile float *)(uintptr_t)SG_UV_TEMP;
    if (!(t == t) || t < FAN_T_MIN_OK || t > FAN_T_MAX_OK)
        return 0;
    *out = t;
    return 1;
}

static void fan_load_cfg(void)
{
    char path[160], buf[128];
    const char *p;
    int en, spd;
    snprintf(path, sizeof path, "%s/FAN", sg_csvdir);
    if (read_small(path, buf, sizeof buf) < 0)
        return;
    p = buf;
    /* Reads both "en speed" and legacy multi-int FAN files */
    if (!fan_parse_int(&p, &en) || !fan_parse_int(&p, &spd))
        return;
    fan_en = en;
    fan_speed = spd;
    fan_clamp_cfg();
}

static void fan_save_cfg(void)
{
    char path[160], tmp[168], line[48];
    int fd, n;
    snprintf(path, sizeof path, "%s/FAN", sg_csvdir);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    mkdir(sg_csvdir, 0755);
    n = snprintf(line, sizeof line, "%d %d\n", fan_en, fan_speed);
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

static int fan_hw_get(void)
{
    if (!fan_check_sig())
        return 0;
    return ((int (*)(int))(uintptr_t)SG_DSP_PWM_GET)(SG_PWM_FAN_CH);
}

static void fan_hw_set(int pct)
{
    if (!fan_check_sig() || SG_READONLY)
        return;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    ((int (*)(int, int))(uintptr_t)SG_DSP_PWM)(SG_PWM_FAN_CH, pct);
}

#if SG_DSP_PWM_FREQ
/*
 * Read live PWM period (Hz) from sysfs. On SigmaStar sstar_pwm, period holds
 * frequency in Hz rather than nanoseconds; returns -1 if unreadable.
 */
static int fan_sysfs_read_hz(void)
{
    char buf[32];
    const char *p;
    int hz = -1;
    if (read_small("/sys/class/pwm/pwmchip0/pwm1/period", buf, sizeof buf) < 0)
        return -1;
    p = buf;
    if (!fan_parse_int(&p, &hz))
        return -1;
    return hz;
}

/*
 * Atomically switch PWM frequency and duty via 0 -> period -> duty.
 * On SigmaStar sstar_pwm, changing period while duty > 0 leaves REG_PWM_DUTY
 * holding the old tick count against the new period (and if new_pct == old_pct,
 * sysfs skips reprogramming duty_cycle), causing loud 200 Hz whine.
 */
static void fan_hw_set_freq_duty(int hz, int pct)
{
    if (!fan_check_sig() || SG_READONLY)
        return;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    fan_hw_set(0);
    ((int (*)(int, int))(uintptr_t)SG_DSP_PWM_FREQ)(SG_PWM_FAN_CH, hz);
    fan_hw_set(pct);
}
#endif

static void fan_hw_ensure_ultrasonic(int pct)
{
#if SG_DSP_PWM_FREQ
    if (!fan_check_sig() || SG_READONLY)
        return;
    if (!fan_hz_set) {
        if (fan_orig_hz < 0) {
            int32_t h = *(const volatile int32_t *)(uintptr_t)(SG_MACH + SG_MS_FAN_FREQ);
            fan_orig_hz = (h >= 50 && h <= 50000) ? (int)h : 200;
        }
        fan_hw_set_freq_duty(FAN_PWM_HZ, pct);
        fan_hz_set = 1;
        return;
    }
#endif
    fan_hw_set(pct);
}

static void fan_mach_set(int pct)
{
    volatile int32_t *mp;
    if (!fan_check_sig() || SG_READONLY)
        return;
    mp = (volatile int32_t *)(uintptr_t)(SG_MACH + SG_MS_FAN_PWM);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    *mp = (int32_t)((pct * 255 + 50) / 100);
    fan_mach_dirty = 1;
}

static void fan_save_stock_mach(void)
{
    if (SG_READONLY)
        return;
    *(volatile int32_t *)(uintptr_t)(SG_MACH + SG_MS_FAN_PWM) = FAN_STOCK_MACH;
    if (h_ok)
        sg_save_mach();
}

static void fan_restore_stock(int printing)
{
    int stock_pct = printing ? 100 : 0;
    int need_save = fan_mach_dirty;

    if (!SG_READONLY) {
        volatile int32_t *mp = (volatile int32_t *)(uintptr_t)(SG_MACH + SG_MS_FAN_PWM);
        if (*mp != FAN_STOCK_MACH)
            need_save = 1;
        *mp = FAN_STOCK_MACH;
        fan_mach_dirty = 0;
        if (need_save && h_ok)
            sg_save_mach();
    }

#if SG_DSP_PWM_FREQ
    if (fan_hz_set) {
        int hz = fan_orig_hz > 0 ? fan_orig_hz : 200;
        fan_hw_set_freq_duty(hz, stock_pct);
        fan_hz_set = 0;
        fan_cur_pct = stock_pct;
        fan_we_drove = 0;
    } else
#endif
    if (fan_we_drove || (printing && fan_cur_pct != 100)) {
        fan_hw_set(stock_pct);
        fan_cur_pct = stock_pct;
        fan_we_drove = 0;
    }

    fan_applied = -1;
    fan_kick_ticks = 0;
    fan_slew_cnt = 0;
    fan_healed = 1;
}

static int fan_loaded;

static void sgfan_init(void)
{
    fan_check_sig();
    if (access(sg_csvdir, F_OK) == 0) {
        fan_load_cfg();
        fan_loaded = 1;
    }
}

static void sgfan_tick(void)
{
    uint64_t now;
    int printing, cur, tgt, apply;

    if (!fan_loaded && access(sg_csvdir, F_OK) == 0) {
        fan_load_cfg();
        fan_loaded = 1;
    }
    if (!fan_check_sig()) {
        fan_state = "disabled";
        return;
    }

    now = now_us();
    cur = fan_hw_get();
    if (cur < 0) cur = 0;
    if (cur > 100) cur = 100;
    fan_cur_pct = cur;
    /* Use s_active (logger job session), not SG_PSTATE == 10: chitu keeps SG_PSTATE == 10
     * on the "Print Finished" screen until confirmed, and keeps s_active == 1 for ~36 s
     * after last-layer Z lift while blocked cloud reporting times out. Once chitu turns the
     * fan off after "last layer" (or logs print complete), stay off so the fan never restarts. */
    if (lg_last_layer && cur == 0)
        lg_print_done = 1;
    printing = s_active && !lg_print_done;

    /* Idle 10 s manual test takes precedence only while not printing */
    if (fan_test_pct > 0) {
        if (printing || now >= fan_test_until) {
            fan_test_pct = 0;
            fan_test_until = 0;
            if (!fan_en) {
                fan_restore_stock(printing);
            } else {
                fan_applied = -1;
            }
        } else {
            fan_state = "test";
            if (fan_kick_ticks == 0 && fan_test_pct < 60 && !fan_we_drove && cur < 60) {
                fan_kick_ticks = FAN_KICK_TICKS;
                fan_hw_ensure_ultrasonic(100);
                fan_cur_pct = 100;
                fan_applied = 100;
                fan_we_drove = 1;
            } else {
                int t_apply = fan_test_pct;
                if (fan_kick_ticks > 0) {
                    fan_kick_ticks--;
                    if (fan_kick_ticks > 0)
                        t_apply = 100;
                }
                if (!fan_hz_set || fan_applied != t_apply || cur != t_apply) {
                    fan_hw_ensure_ultrasonic(t_apply);
                    fan_cur_pct = t_apply;
                    fan_applied = t_apply;
                    fan_we_drove = 1;
                }
            }
            return;
        }
    }

    if (!fan_en) {
        fan_state = "off";
        fan_hot = 0;
        fan_hot_cnt = 0;
        fan_cool_until = 0;
        fan_prev_printing = printing;
        if (fan_mach_dirty || fan_we_drove || fan_hz_set) {
            fan_restore_stock(printing);
        } else if (!fan_healed && !SG_READONLY) {
            /* Heal machine_param_ref.bin if a previous build saved a dimmed SG_MS_FAN_PWM to flash */
            volatile int32_t *mp = (volatile int32_t *)(uintptr_t)(SG_MACH + SG_MS_FAN_PWM);
            if (*mp != FAN_STOCK_MACH) {
                fan_save_stock_mach();
                if (printing) {
                    fan_hw_set(100);
                    fan_cur_pct = 100;
                }
            }
            fan_healed = 1;
        }
        return;
    }

#if SG_DSP_PWM_FREQ
    /* Verify live sysfs period instead of trusting only the cached fan_hz_set flag. */
    if (fan_hz_set) {
        int hz = fan_sysfs_read_hz();
        if (hz >= 50 && hz <= 50000 && hz != FAN_PWM_HZ)
            fan_hz_set = 0;
    }
#endif

    /* Read UV LED temperature, update symmetric EMA and hard 40 C thermal safety latch */
    float uv_t = 0.0f;
    int t_ok = fan_read_uv_temp(&uv_t);
    if (t_ok) {
        if (!fan_ema_valid) {
            fan_ema = uv_t;
            fan_ema_valid = 1;
        } else {
            fan_ema += FAN_EMA_ALPHA * (uv_t - fan_ema);
        }
        if (uv_t >= FAN_T_CRIT) {
            if (fan_hot_cnt < FAN_HOT_TICKS)
                fan_hot_cnt++;
            if (fan_hot_cnt >= FAN_HOT_TICKS)
                fan_hot = 1;
        } else {
            fan_hot_cnt = 0;
            if (fan_hot && uv_t <= FAN_T_SAFE)
                fan_hot = 0;
        }
    } else {
        /* Sensor fault: fail-safe to 100% while printing */
        fan_ema_valid = 0;
        fan_hot = printing ? 1 : 0;
        fan_hot_cnt = 0;
    }

    /* Post-print cool-down (Auto mode only): triggered on printing 1 -> 0 edge if UV LED is warm */
    int was_printing = fan_prev_printing;
    if (fan_en != 2 || printing) {
        fan_cool_until = 0;
    } else {
        if (was_printing && (!t_ok || uv_t > FAN_COOL_START))
            fan_cool_until = now + FAN_COOL_US;
        if (fan_cool_until && (now >= fan_cool_until || (t_ok && uv_t <= FAN_COOL_STOP && !fan_hot)))
            fan_cool_until = 0;
    }
    fan_prev_printing = printing;

    /* Compute target duty % */
    if (printing) {
        if (fan_hot || !t_ok) {
            tgt = 100;
            fan_state = "hot";
        } else if (fan_en == 1) {
            tgt = fan_speed;
            fan_state = "manual";
        } else {
            float raw_pct;
            if (fan_ema <= FAN_AUTO_TLOW) {
                raw_pct = (float)FAN_MIN_PCT;
            } else if (fan_ema >= FAN_AUTO_THIGH) {
                raw_pct = 100.0f;
            } else {
                float frac = (fan_ema - FAN_AUTO_TLOW) / (FAN_AUTO_THIGH - FAN_AUTO_TLOW);
                raw_pct = (float)FAN_MIN_PCT + frac * (float)(100 - FAN_MIN_PCT);
            }
            /* Smooth 1%-step ramp with +/-0.7% fractional hysteresis (no jarring 3% jumps) */
            if (fan_applied >= FAN_MIN_PCT && fan_applied <= 100 && fan_kick_ticks == 0) {
                if (raw_pct >= (float)fan_applied + FAN_HYST_PCT)
                    tgt = fan_applied + 1;
                else if (raw_pct <= (float)fan_applied - FAN_HYST_PCT)
                    tgt = fan_applied - 1;
                else
                    tgt = fan_applied;
                if (tgt != fan_applied) {
                    if (++fan_slew_cnt < FAN_SLEW_TICKS)
                        tgt = fan_applied;
                    else
                        fan_slew_cnt = 0;
                } else {
                    fan_slew_cnt = 0;
                }
            } else {
                tgt = (int)(raw_pct + 0.5f);
                fan_slew_cnt = 0;
            }
            if (tgt < FAN_MIN_PCT) tgt = FAN_MIN_PCT;
            if (tgt > 100) tgt = 100;
            fan_state = "auto";
        }
    } else if (fan_cool_until) {
        if (fan_hot || !t_ok) {
            tgt = 100;
            fan_state = "hot";
        } else {
            tgt = FAN_COOL_PCT;
            fan_state = "cool";
        }
    } else {
        tgt = 0;
        fan_state = "idle";
    }

    if (tgt == 0) {
        /* Keep SG_MS_FAN_PWM at 100% while idle so chitu's print-start pwm_set()
         * naturally kickstarts the blower at 100% instead of stalling it at 35%. */
        fan_mach_set(100);
        fan_kick_ticks = 0;
        fan_slew_cnt = 0;
        if (fan_we_drove || cur != 0) {
            fan_hw_set(0);
            fan_cur_pct = 0;
            fan_we_drove = 0;
        }
#if SG_DSP_PWM_FREQ
        /* Pre-arm 25 kHz while idle and duty == 0 so chitu's print-start pwm_set()
         * runs at ultrasonic frequency immediately without a period-change race. */
        if (!fan_hz_set)
            fan_hw_ensure_ultrasonic(0);
#endif
        fan_applied = 0;
        return;
    }

    /* Kickstart when spinning up from rest to a low duty cycle (< 60%).
     * Trigger on !fan_we_drove (not cur == 0) so even if chitu writes pwm_set()
     * before our first tick, the fan still gets a 0.5 s 100% spin-up. */
    apply = tgt;
    if (fan_kick_ticks == 0 && tgt < 60 && !fan_we_drove &&
        (cur < 60 || !was_printing)) {
        fan_kick_ticks = FAN_KICK_TICKS;
        apply = 100;
        fan_state = "kick";
    } else if (fan_kick_ticks > 0) {
        fan_kick_ticks--;
        if (fan_kick_ticks > 0) {
            apply = 100;
            fan_state = "kick";
        }
    }

    /* Keep SG_MACH + SG_MS_FAN_PWM synced with active duty so chitu's layer hooks never fight us */
    fan_mach_set(apply);

    if (!fan_hz_set || fan_applied != apply || cur != apply) {
        fan_hw_ensure_ultrasonic(apply);
        fan_cur_pct = apply;
        fan_applied = apply;
        fan_we_drove = 1;
    }
}

static void sgfan_cmd(const char *arg, char *res, size_t rlen)
{
    if (!fan_check_sig()) {
        snprintf(res, rlen, "error: fan control unavailable");
        return;
    }
    if (strncmp(arg, "set ", 4) == 0) {
        const char *p = arg + 4;
        int en, spd;
        /* Accepts "fan set <0|1|2> <35..100>" and legacy multi-int snapshot format */
        if (!fan_parse_int(&p, &en) || !fan_parse_int(&p, &spd)) {
            snprintf(res, rlen, "error: fan set <0|1|2> <35..100>");
            return;
        }
        fan_en = en;
        fan_speed = spd;
        fan_clamp_cfg();
        fan_loaded = 1;
        fan_save_cfg();
        if (!fan_en) {
            fan_hot = 0;
            fan_hot_cnt = 0;
            fan_cool_until = 0;
            fan_restore_stock(s_active && !lg_print_done);
        } else {
            if (fan_en != 2)
                fan_cool_until = 0;
            fan_applied = -1;
        }
        if (fan_en == 2)
            snprintf(res, rlen, "ok: fan auto (35..100%%, 30..40C)");
        else if (fan_en == 1)
            snprintf(res, rlen, "ok: fan manual (%d%%)", fan_speed);
        else
            snprintf(res, rlen, "ok: fan off (stock)");
    } else if (strncmp(arg, "test ", 5) == 0) {
        const char *p = arg + 5;
        int pct = 0;
        int printing = (*(const volatile uint32_t *)(uintptr_t)SG_PSTATE == 10u) || s_active;
        if (!fan_parse_int(&p, &pct) || pct < 0 || pct > 100) {
            snprintf(res, rlen, "error: fan test 0..100");
            return;
        }
        if (printing) {
            snprintf(res, rlen, "error: cannot test fan while printing");
            return;
        }
        if (pct == 0) {
            fan_test_pct = 0;
            fan_test_until = 0;
            if (!fan_en) {
                fan_restore_stock(0);
            } else {
                fan_hw_set(0);
                fan_cur_pct = 0;
                fan_we_drove = 0;
                fan_applied = 0;
            }
            snprintf(res, rlen, "ok: fan test stopped");
        } else {
            fan_test_pct = pct;
            fan_test_until = now_us() + FAN_TEST_US;
            fan_applied = -1;
            snprintf(res, rlen, "ok: fan test %d%% (10s)", pct);
        }
    } else {
        snprintf(res, rlen, "error: unknown fan command");
    }
}

static void sgfan_get(int v[7])
{
    v[0] = fan_en;
    v[1] = fan_speed;
    v[2] = 100;
    v[3] = (int)FAN_AUTO_TLOW;
    v[4] = (int)FAN_AUTO_THIGH;
    v[5] = (int)FAN_T_CRIT;
    v[6] = fan_en == 2 ? 1 : 0;
}

static int sgfan_json(char *buf, size_t len)
{
    int test_rem = 0;
    if (fan_test_pct > 0) {
        uint64_t now = now_us();
        if (fan_test_until > now)
            test_rem = (int)((fan_test_until - now + 999999ULL) / 1000000ULL);
    }
    return snprintf(buf, len,
                    ",\"fan\":{\"ok\":%d,\"en\":%d,\"pct\":%d,\"speed\":%d,\"ema\":%.1f,\"hot\":%d,\"state\":\"%s\",\"test\":%d}",
                    fan_ok == 1 ? 1 : 0, fan_en, fan_cur_pct, fan_speed,
                    fan_ema_valid ? (double)fan_ema : 0.0,
                    fan_hot, fan_state, test_rem);
}
