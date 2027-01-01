/*
 * sgcpl.c - Custom Print Loop v1 runtime glue on chitu's RAM FSM table (P + SG_FSM_S2/S3_OFF).
 * #included by sgtap.c after sglumen_rt.c (or sglookahead_rt.c when AA=0).
 *
 * Zero .text patching: swaps aligned 32-bit handler pointers inside heap print struct P
 * (STAGE2 = P+0xa0, STAGE3 = P+0xb0) ONLY when:
 *   - SG_HAS_CPL == 1, !SG_READONLY, /customer/mod/sgcpl_disable absent
 *   - every word in cpl_sig_target[] matches the running chitu binary
 *   - opt-in setting <csvdir>/CPL == "1" (default 0 = OFF)
 *   - stock handler pointers match SG_FSM_S2_FN / SG_FSM_S3_FN
 *
 * Commands (sgweb.c): "cpl on" | "cpl off" | "cpl status"
 * Kill switch: /customer/mod/sgcpl_disable
 * live.json key: "cpl"
 */
#include "sgcpl_fsm.h"
#include "sgzctrl.h"

#define CPL_FILE    "CPL"
#define CPL_DISABLE "/customer/mod/sgcpl_disable"
#define ZC_FILE     "ZCTRL"
#define ZC_DISABLE  "/customer/mod/sgzctrl_disable"

#if SG_HAS_CPL

typedef int (*cpl_fsm_fn)(void *, void *);

static int cpl_inited;
static int cpl_ok;
static volatile int cpl_on;          /* default 0 (opt-in) */
static uintptr_t cpl_hooked_P;
static sgcpl_state_t cpl_st;

static int zc_ok;
static sgzc_cfg_t zc_cfg;
static sgzc_state_t zc_st;
static double zc_prev_f;
static uint64_t zc_prev_ms;
static int zc_s1_active;

static void cpl_save(void)
{
    char path[160], line[16];
    int n = snprintf(line, sizeof line, "%d\n", cpl_on ? 1 : 0);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, CPL_FILE);
    write_small(path, line, n);
}

static void zc_save(void)
{
    char path[160], line[96];
    int n = snprintf(line, sizeof line, "%d %d %.0f %.2f %.2f\n",
                     zc_cfg.squish_on ? 1 : 0, zc_cfg.hybrid_on ? 1 : 0,
                     zc_cfg.f_cap_g, zc_cfg.cushion_mm, zc_cfg.hybrid_lift_mm);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, ZC_FILE);
    write_small(path, line, n);
}

static int zc_tilt_is_zero(void)
{
    int32_t x;
    if (!t_ok)
        return 0;
    t_lock_spi();
    x = t_read(R_XACTUAL);
    t_unlock_spi();
    return (x >= -2 && x <= 2);
}

static void zc_read_gauge(double *force_g, double *df_dt_gs, uint64_t *age_ms)
{
    double raw = 0.0, k = s_active ? s_k : w_k, zraw = 0.0;
    uint64_t now = raw_us() / 1000u;
    *force_g = 0.0;
    *df_dt_gs = 0.0;
    *age_ms = 9999u;
    if (k == 0.0 || !sg_hist_mean(1, &raw))
        return;
    {
        uint64_t last_us = 0u;
        pthread_mutex_lock(&glock);
        if (hpos > 0u)
            last_us = hist[(hpos - 1u) % HIST].ts;
        pthread_mutex_unlock(&glock);
        uint64_t nu = now_us();
        *age_ms = (last_us > 0u && nu >= last_us) ? ((nu - last_us) / 1000u) : 9999u;
    }
    if (tare.have)
        zraw = tare.raw;
    /* Compression is positive force into the vat */
    *force_g = (raw - zraw) / k;
    if (*force_g < 0.0)
        *force_g = -(*force_g);
    if (zc_prev_ms > 0u && now > zc_prev_ms && (now - zc_prev_ms) < 500u)
        *df_dt_gs = (*force_g - zc_prev_f) * 1000.0 / (double)(now - zc_prev_ms);
    zc_prev_f = *force_g;
    zc_prev_ms = now;
}

static int cpl_stage1_hook(void *fsm, void *msg)
{
    cpl_fsm_fn orig = (cpl_fsm_fn)(uintptr_t)SG_FSM_S1_FN;
    uintptr_t P;
    int ev;

    if (!cpl_ok || !cpl_on || !zc_ok || !zc_cfg.squish_on || SG_READONLY || !fsm || !msg)
        return orig(fsm, msg);
    P = (uintptr_t)HW((uintptr_t)fsm + 20u);
    if (!P || (P & 3u))
        return orig(fsm, msg);
    ev = HI((uintptr_t)msg);

    if (ev == CPL_EV_ENTER) {
        zc_s1_active = 0;
        zc_prev_ms = 0u;
        sgzc_reset(&zc_st);
        return orig(fsm, msg);
    }
    if (ev == CPL_EV_STOP || ev == CPL_EV_EXIT) {
        if (zc_s1_active) {
            ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
            zc_s1_active = 0;
        }
        sgzc_reset(&zc_st);
        return orig(fsm, msg);
    }
    if (ev != CPL_EV_TICK)
        return orig(fsm, msg);

    /* Run closed-loop Z-Squish only when descending from above z_target */
    {
        int zok = 0;
        double z_now = zm_now_mm(&zok);
        double z_zero = 0.0;
        double z_tgt = (double)HF(P + SG_PO_ZT);
        if (!zok || !zm_zero_mm(&z_zero) || !(z_tgt >= z_zero - 0.05 && z_tgt < SG_Z_MAX_MM))
            return orig(fsm, msg);
        if (!zc_s1_active && z_now <= z_tgt + 0.05)
            return orig(fsm, msg);

        sgzc_in_t in;
        sgzc_cmd_t cmd;
        double fg = 0.0, df = 0.0;
        uint64_t age = 9999u;
        double d_step = 0.0;
        uint32_t zp = z_axis(&d_step);

        zc_read_gauge(&fg, &df, &age);
        memset(&in, 0, sizeof in);
        in.now_ms = raw_us() / 1000u;
        in.is_40hz = (sg_gauge_hz() >= 20);
        in.z_homed = zp ? (HB(zp + SG_AX_HOMED) != 0) : 0;
        in.z_armed = (HI(SG_Z_ARMED) != 0);
        in.z_idle = 1;
        in.tilt_is_zero = zc_tilt_is_zero();
        in.z_now_mm = z_now;
        in.z_zero_mm = z_zero;
        in.z_target_mm = z_tgt;
        in.z_max_mm = SG_Z_MAX_MM;
        in.foreign_cap_g = (double)HF(SG_MACH + SG_MS_FOREIGN);
        in.gauge_fresh = (age <= 100u);
        in.gauge_age_ms = age;
        in.force_comp_g = fg;
        in.df_dt_gs = df;

        sgzc_phase_t ph = sgzc_squish_step(&zc_st, &zc_cfg, &in, &cmd);
        if (cmd.do_stop)
            ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
        if (cmd.do_move)
            ((void (*)(int, int, float, float))(uintptr_t)SG_Z_MOVE)(0, 0, (float)cmd.target_mm, (float)cmd.speed_mms);

        if (ph == SGZC_FAST || ph == SGZC_CLOSED || ph == SGZC_HOLD || ph == SGZC_SETTLE) {
            zc_s1_active = 1;
            return 0;
        }
        zc_s1_active = 0;
        return orig(fsm, msg);
    }
}

static uint64_t cpl_h_now_ms(void *ctx)
{
    (void)ctx;
    return raw_us() / 1000u;
}

static int cpl_h_wait_ready(void *ctx, uint64_t el, uint32_t min_ms, uint32_t max_ms)
{
    int settled = 0;
    (void)ctx;
    pthread_mutex_lock(&wlock);
    settled = wstat.settled;
    pthread_mutex_unlock(&wlock);
    if (settled && el >= (uint64_t)min_ms)
        return 1;
    return el >= (uint64_t)max_ms;
}

static int cpl_h_heater_ready(void *ctx)
{
    (void)ctx;
#if SG_HAS_HEATER
    return !sgheat_out();
#else
    return 1;
#endif
}

static int cpl_h_plan_layer(void *ctx, int layer0, sgcpl_plan_t *out)
{
    uintptr_t P = (uintptr_t)ctx;
    char dry_path[160];
    int dry;
    float expo_ms, uv_f, wait_ms, extra_ms;

    if (!P || (P & 3u) || !out)
        return -1;
    snprintf(dry_path, sizeof dry_path, "%s/DRYRUN", sg_csvdir);
    dry = (access(dry_path, F_OK) == 0);

    wait_ms = HF(P + SG_PO_WAIT);
    extra_ms = HF(P + SG_PO_EXTRA);
    if (!(wait_ms >= 0.0f && wait_ms < 3.6e6f)) wait_ms = 0.0f;
    if (!(extra_ms >= 0.0f && extra_ms < 3.6e6f)) extra_ms = 0.0f;

    memset(out, 0, sizeof *out);
    out->min_wait_ms = 0u;
    out->max_wait_ms = (uint32_t)(wait_ms + extra_ms);

#ifdef SGTAP_AA
    /* Native .lumen MULTI_SECTOR plan without hacking P+SG_PO_EXPO */
    if (lum_active && lum_cur_plan.valid && lum_cur_plan.layer == layer0 &&
        lum_cur_plan.nsec >= 2 && lum_cur_plan.nsec <= CPL_MAX_PASS) {
        out->valid = 1;
        out->n_pass = lum_cur_plan.nsec;
        for (int s = 0; s < lum_cur_plan.nsec; s++) {
            out->pass[s].dur_ms = lum_cur_plan.exp_ms[s];
            out->pass[s].pwm = dry ? 0u : lum_cur_plan.pwm[s];
            out->pass[s].need_stream = (uint8_t)(s > 0 ? 1u : 0u);
        }
        return 0;
    }
#endif
    (void)layer0;
    expo_ms = HF(P + SG_PO_EXPO);
    uv_f = HF(P + SG_PO_UV);
    if (!(expo_ms >= 0.0f && expo_ms < 3.6e6f))
        return -1;
    if (!(uv_f >= 0.0f && uv_f <= 255.0f))
        uv_f = 255.0f;
    out->valid = 1;
    out->n_pass = 1;
    out->pass[0].dur_ms = (uint32_t)expo_ms;
    out->pass[0].pwm = dry ? 0u : (uint8_t)(unsigned)uv_f;
    out->pass[0].need_stream = 0u;
    return 0;
}

static int cpl_h_stream_pass(void *ctx, int layer0, int pass_idx)
{
    (void)ctx;
    (void)layer0;
#ifdef SGTAP_AA
    if (lum_active && pass_idx > 0 && pass_idx < CPL_MAX_PASS) {
        char spath[128];
        snprintf(spath, sizeof spath, "%s.s%d", LUM_CUR_RLE, pass_idx);
        return lum_inject_file(spath, 0);
    }
#endif
    (void)pass_idx;
    return 0;
}

static void cpl_h_lcd_commit(void *ctx)
{
    (void)ctx;
    ((int (*)(uint8_t))(uintptr_t)SG_LCD_CMD)(8u);
}

static void cpl_h_fan_set(void *ctx, int mode)
{
    (void)ctx;
    ((void (*)(int))(uintptr_t)SG_FAN_CTRL)(mode);
}

static void cpl_h_uv_on(void *ctx, uint8_t pwm)
{
    (void)ctx;
    ((void (*)(int, int))(uintptr_t)SG_MX_UVON)(2, (int)pwm);
}

static void cpl_h_uv_off(void *ctx)
{
    (void)ctx;
    ((void (*)(int, int))(uintptr_t)SG_MX_UVON)(1, 0);
}

static void cpl_h_set_flags(void *ctx, int wait_st, int expo_flag, uint64_t xstart_ms)
{
    uintptr_t P = (uintptr_t)ctx;
    if (!P || (P & 3u) || SG_READONLY)
        return;
    HB(P + SG_PO_STATE) = (uint8_t)wait_st;
    HB(P + SG_PO_FLAG) = (uint8_t)expo_flag;
    if (xstart_ms) {
        HW(P + SG_PO_XSTART) = (uint32_t)(xstart_ms & 0xFFFFFFFFu);
        HW(P + SG_PO_XSTART + 4u) = (uint32_t)(xstart_ms >> 32);
    }
    __sync_synchronize();
}

static double cpl_h_uv_temp_c(void *ctx)
{
    (void)ctx;
    float t = HF(SG_UV_TEMP);
    return (t > -40.0f && t < 150.0f) ? (double)t : 0.0;
}

static const sgcpl_hal_t cpl_hal = {
    cpl_h_now_ms,
    cpl_h_wait_ready,
    cpl_h_heater_ready,
    cpl_h_plan_layer,
    cpl_h_stream_pass,
    cpl_h_lcd_commit,
    cpl_h_fan_set,
    cpl_h_uv_on,
    cpl_h_uv_off,
    cpl_h_set_flags,
    cpl_h_uv_temp_c
};

static int cpl_stage2_hook(void *fsm, void *msg)
{
    cpl_fsm_fn orig = (cpl_fsm_fn)(uintptr_t)SG_FSM_S2_FN;
    uintptr_t P;
    int ev, emode, layer0;
    uint64_t wt0;
    sgcpl_act_t act;

    if (!cpl_ok || !cpl_on || SG_READONLY || !fsm || !msg)
        return orig(fsm, msg);
    P = (uintptr_t)HW((uintptr_t)fsm + 20u);
    if (!P || (P & 3u))
        return orig(fsm, msg);

    ev = HI((uintptr_t)msg);
    emode = HI(SG_UI + SG_UI_EMODE);
    layer0 = HI(P + SG_PO_LAYER);
    wt0 = read_u64(P + SG_PO_START);

    act = sgcpl_on_stage2(&cpl_st, &cpl_hal, (void *)P, ev, layer0, emode, wt0);
    if (act == CPL_ACT_HANDLED)
        return 0;
    if (act == CPL_ACT_HANDOFF_STOCK_END) {
        /* Let stock STAGE2 run its exact end-of-exposure accounting, Power-Loss save & STAGE3 transition */
        HB(P + SG_PO_STATE) = 0u;
        HB(P + SG_PO_FLAG) = 1u;
        HF(P + SG_PO_EXPO) = 0.0f;
        __sync_synchronize();
        return orig(fsm, msg);
    }
    return orig(fsm, msg);
}

static int cpl_stage3_hook(void *fsm, void *msg)
{
    cpl_fsm_fn orig = (cpl_fsm_fn)(uintptr_t)SG_FSM_S3_FN;
    uintptr_t P = fsm ? (uintptr_t)HW((uintptr_t)fsm + 20u) : 0u;
    int ev = msg ? HI((uintptr_t)msg) : 0;
    if (P && !(P & 3u)) {
        (void)sgcpl_on_stage3(&cpl_st, &cpl_hal, (void *)P, ev);
        /* Conditional Hybrid Z-Lift on STAGE3 ENTER (clamped to SG_Z_MAX_MM - 2.0) */
        if (ev == CPL_EV_ENTER && zc_ok && zc_cfg.hybrid_on && !SG_READONLY) {
            int layer0 = HI(P + SG_PO_LAYER);
            int bot = 0, tr = 0;
            double z_zero = 0.0, z_tgt = (double)HF(P + SG_PO_ZT), lift_dst = 0.0;
            struct lp_geom lg;
            unsigned la_fl = 0u;
            int cav_p = (sgla_window_for_layer(layer0, &la_fl, NULL) && (la_fl & 8u)) ? 1 : 0;
            int have_g = sgla_geom_for_layer(layer0, &lg) || sglayer_geom(&lg);
            sgexpo_eff_layers(P, &bot, &tr);
            if (zm_zero_mm(&z_zero) &&
                sgzc_plan_hybrid_lift(&zc_cfg, layer0 < bot + tr, 0, cav_p,
                                      have_g ? lg.cm2 : 0.0, 0.0,
                                      z_tgt, z_zero, SG_Z_MAX_MM, &lift_dst)) {
                HF(P + ZL_LIFTP) = (float)lift_dst;
                HF(P + ZL_LSPD) = (float)zc_cfg.v_fast_mms;
                zc_st.hybrid_lifts++;
            }
        }
    }
    return orig(fsm, msg);
}

static void sgcpl_init(void)
{
    char path[160], buf[96];
    double v[5];
    if (cpl_inited)
        return;
    cpl_inited = 1;
    sgzc_cfg_defaults(&zc_cfg);
    sgzc_reset(&zc_st);
    if (!in_chitu || !w_ok || access(CPL_DISABLE, F_OK) == 0)
        return;
    for (unsigned i = 0; i < sizeof cpl_sig_target / sizeof cpl_sig_target[0]; i++)
        if (HW(cpl_sig_target[i].a) != cpl_sig_target[i].w)
            return;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, CPL_FILE);
    if (read_small(path, buf, sizeof buf) > 0 && parse_nums(buf, v, 1) == 1)
        cpl_on = (v[0] != 0.0);
    if (access(ZC_DISABLE, F_OK) != 0) {
        snprintf(path, sizeof path, "%s/%s", sg_csvdir, ZC_FILE);
        if (read_small(path, buf, sizeof buf) > 0) {
            int n = parse_nums(buf, v, 5);
            if (n >= 2) {
                zc_cfg.squish_on = (v[0] != 0.0);
                zc_cfg.hybrid_on = (v[1] != 0.0);
                if (n >= 3 && v[2] >= 200.0 && v[2] <= 1200.0) zc_cfg.f_cap_g = v[2];
                if (n >= 4 && v[3] >= 0.20 && v[3] <= 1.50) zc_cfg.cushion_mm = v[3];
                if (n >= 5 && v[4] >= 1.0 && v[4] <= 6.0) zc_cfg.hybrid_lift_mm = v[4];
            }
        }
        zc_ok = 1;
    }
    sgcpl_reset(&cpl_st);
    cpl_ok = 1;
}

static void sgcpl_tick(void)
{
    uintptr_t P;
    if (!cpl_inited)
        sgcpl_init();
    if (!cpl_ok || SG_READONLY || !is_owner())
        return;
    P = HW(SG_PPTR);
    if (!P || (P & 3u)) {
        cpl_hooked_P = 0u;
        zc_s1_active = 0;
        return;
    }
    if (cpl_on && cpl_hooked_P != P) {
        if (HW(P + SG_FSM_S1_OFF) == SG_FSM_S1_FN &&
            HW(P + SG_FSM_S2_OFF) == SG_FSM_S2_FN &&
            HW(P + SG_FSM_S3_OFF) == SG_FSM_S3_FN) {
            sgcpl_reset(&cpl_st);
            sgzc_reset(&zc_st);
            if (zc_ok)
                HW(P + SG_FSM_S1_OFF) = (uint32_t)(uintptr_t)cpl_stage1_hook;
            HW(P + SG_FSM_S2_OFF) = (uint32_t)(uintptr_t)cpl_stage2_hook;
            HW(P + SG_FSM_S3_OFF) = (uint32_t)(uintptr_t)cpl_stage3_hook;
            __sync_synchronize();
            cpl_hooked_P = P;
        }
    } else if (!cpl_on && cpl_hooked_P == P && cpl_st.s2_phase != CPL_S2_EXPO && !zc_s1_active) {
        if (HW(P + SG_FSM_S1_OFF) == (uint32_t)(uintptr_t)cpl_stage1_hook)
            HW(P + SG_FSM_S1_OFF) = SG_FSM_S1_FN;
        if (HW(P + SG_FSM_S2_OFF) == (uint32_t)(uintptr_t)cpl_stage2_hook)
            HW(P + SG_FSM_S2_OFF) = SG_FSM_S2_FN;
        if (HW(P + SG_FSM_S3_OFF) == (uint32_t)(uintptr_t)cpl_stage3_hook)
            HW(P + SG_FSM_S3_OFF) = SG_FSM_S3_FN;
        __sync_synchronize();
        cpl_hooked_P = 0u;
    }
}

static int sgcpl_is_active(void)
{
    return cpl_ok && cpl_on && cpl_hooked_P != 0u;
}

static void sgcpl_cmd(const char *c, char *res, size_t len)
{
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!cpl_ok) {
        snprintf(res, len, "error: custom print loop not available on this target");
        return;
    }
    while (*c == ' ') c++;
    if (strncmp(c, "on", 2) == 0) {
        cpl_on = 1;
        cpl_save();
        snprintf(res, len, "cpl on (applies immediately / next print)");
    } else if (strncmp(c, "off", 3) == 0) {
        cpl_on = 0;
        cpl_save();
        snprintf(res, len, "cpl off (stock restored)");
    } else if (strncmp(c, "status", 6) == 0) {
        snprintf(res, len, "cpl on=%d hook=%d ph=%d done=%u pass=%u fb=%u ab=%u err=%d",
                 cpl_on, cpl_hooked_P != 0u, (int)cpl_st.s2_phase,
                 (unsigned)cpl_st.layers_done, (unsigned)cpl_st.passes_done,
                 (unsigned)cpl_st.fallbacks, (unsigned)cpl_st.aborts, cpl_st.last_err);
    } else {
        snprintf(res, len, "error: usage cpl on|off|status");
    }
}

static void sgzctrl_cmd(const char *c, char *res, size_t len)
{
    double v[5];
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!cpl_ok || !zc_ok) {
        snprintf(res, len, "error: zctrl not available on this target");
        return;
    }
    while (*c == ' ') c++;
    if (strncmp(c, "off", 3) == 0) {
        zc_cfg.squish_on = 0;
        zc_cfg.hybrid_on = 0;
        zc_save();
        snprintf(res, len, "zctrl off");
    } else if (strncmp(c, "status", 6) == 0) {
        snprintf(res, len, "zctrl sq=%d hyb=%d fcap=%.0f cush=%.2f hlift=%.1f done=%u hyb_n=%u stops=%u ab=%u",
                 zc_cfg.squish_on, zc_cfg.hybrid_on, zc_cfg.f_cap_g, zc_cfg.cushion_mm, zc_cfg.hybrid_lift_mm,
                 (unsigned)zc_st.layers_squished, (unsigned)zc_st.hybrid_lifts,
                 (unsigned)zc_st.stops_n, (unsigned)zc_st.aborts);
    } else {
        int n = parse_nums(c, v, 5);
        if (n < 2) {
            snprintf(res, len, "error: usage zctrl off|status | zctrl SQUISH HYBRID [FCAP CUSHION HLIFT]");
            return;
        }
        zc_cfg.squish_on = (v[0] != 0.0);
        zc_cfg.hybrid_on = (v[1] != 0.0);
        if (n >= 3 && v[2] >= 200.0 && v[2] <= 1200.0) zc_cfg.f_cap_g = v[2];
        if (n >= 4 && v[3] >= 0.20 && v[3] <= 1.50) zc_cfg.cushion_mm = v[3];
        if (n >= 5 && v[4] >= 1.0 && v[4] <= 6.0) zc_cfg.hybrid_lift_mm = v[4];
        zc_save();
        snprintf(res, len, "zctrl sq=%d hyb=%d fcap=%.0f cush=%.2f hlift=%.1f",
                 zc_cfg.squish_on, zc_cfg.hybrid_on, zc_cfg.f_cap_g, zc_cfg.cushion_mm, zc_cfg.hybrid_lift_mm);
    }
}

static int sgcpl_json(char *buf, size_t len)
{
    if (!cpl_ok)
        return snprintf(buf, len, ",\"cpl\":null");
    return snprintf(buf, len,
                    ",\"cpl\":{\"on\":%d,\"hook\":%d,\"ph\":%d,\"l\":%d,"
                    "\"done\":%u,\"pass\":%u,\"fb\":%u,\"ab\":%u,\"err\":%d,"
                    "\"zc\":{\"ok\":%d,\"sq\":%d,\"hyb\":%d,\"fcap\":%.0f,\"cush\":%.2f,"
                    "\"hlift\":%.1f,\"ph\":%d,\"done\":%u,\"hyb_n\":%u,\"stops\":%u,\"ab\":%u}}",
                    cpl_on, sgcpl_is_active(), (int)cpl_st.s2_phase, cpl_st.layer0,
                    (unsigned)cpl_st.layers_done, (unsigned)cpl_st.passes_done,
                    (unsigned)cpl_st.fallbacks, (unsigned)cpl_st.aborts, cpl_st.last_err,
                    zc_ok, zc_cfg.squish_on, zc_cfg.hybrid_on, zc_cfg.f_cap_g, zc_cfg.cushion_mm,
                    zc_cfg.hybrid_lift_mm, (int)zc_st.phase, (unsigned)zc_st.layers_squished,
                    (unsigned)zc_st.hybrid_lifts, (unsigned)zc_st.stops_n, (unsigned)zc_st.aborts);
}

#else /* !SG_HAS_CPL */

static void sgcpl_tick(void) {}
static int sgcpl_is_active(void) { return 0; }
static void sgcpl_cmd(const char *c, char *res, size_t len)
{
    (void)c;
    snprintf(res, len, "error: custom print loop not ported to this target yet");
}
static void sgzctrl_cmd(const char *c, char *res, size_t len)
{
    (void)c;
    snprintf(res, len, "error: zctrl not ported to this target yet");
}
static int sgcpl_json(char *buf, size_t len)
{
    (void)sgcpl_is_active();
    return snprintf(buf, len, ",\"cpl\":null");
}

#endif /* SG_HAS_CPL */
