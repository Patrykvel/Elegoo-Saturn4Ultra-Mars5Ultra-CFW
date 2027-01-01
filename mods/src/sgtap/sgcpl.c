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
#define CPL_FILE    "CPL"
#define CPL_DISABLE "/customer/mod/sgcpl_disable"
#define ZC_FILE     "ZCTRL"
#define ZC_DISABLE  "/customer/mod/sgzctrl_disable"

static volatile pid_t cpl_swap_tid;  /* CPL SPI swap self-write filter (sgtap.c write hook) */

#if SG_HAS_CPL

#include "sgcpl_fsm.h"
#include "sgzctrl.h"

typedef int (*cpl_fsm_fn)(void *, void *);

typedef enum {
    CPL_MP_NONE = 0,
    CPL_MP_LUMEN = 1,
    CPL_MP_MX = 2,
    CPL_MP_AW = 3,
    CPL_MP_EFC = 4
} cpl_mp_kind_t;

static struct {
    cpl_mp_kind_t kind;
    int           layer0;
    uint64_t      ref_us;
#ifdef SGTAP_AA
    /* Multi Exposure telemetry */
    int           mx_nz;
    double        mx_got[8];
    /* Anti-Warp snapshot (copied from aw_pre_* under efc_lock) */
    int           aw_npass, aw_stages, aw_dwell_ms, aw_use_prev, aw_pre_ms;
    int           aw_xy_x, aw_xy_y, aw_xy_aa;
    unsigned      aw_cw, aw_ch, aw_phase, aw_passes[3];
    const uint8_t *aw_src;
    size_t        aw_src_len, aw_bytes;
    uint64_t      aw_tx_us;
    float         aw_got[3];
    /* EFC 2-Stage snapshot */
    int           efc_nlay, efc_core_first, efc_ms;
    int           efc_xy_x, efc_xy_y, efc_xy_aa;
    const uint8_t *efc_s2_buf;
    size_t        efc_s2_len;
    float         efc_got[2];
#endif
} cpl_mp;

static int cpl_inited;
static int cpl_ok;
static volatile int cpl_on;          /* default 0 (opt-in) */
static volatile int cpl_dry_skip;    /* dev-only: bypass PROBE/LEVEL when DRYRUN active (default 0) */
static volatile int cpl_dry_cached;  /* cached DRYRUN flag refreshed at 4 Hz in sgcpl_tick() */
static volatile int cpl_fsm_busy;    /* 1 while STAGE1 Z-Squish, STAGE2, or STAGE3 is mid-layer */
static uintptr_t cpl_hooked_P;
static sgcpl_state_t cpl_st;

static int zc_ok;
static sgzc_cfg_t zc_cfg;
static sgzc_state_t zc_st;
static double zc_prev_f;
static uint64_t zc_prev_ms;
static int zc_s1_active;
static int zc_s1_wait_tilt;
static int zc_s1_aborted;
static int cpl_uv_duty0;

static inline void cpl_sync_busy(void)
{
    cpl_fsm_busy = (zc_s1_active || zc_s1_wait_tilt ||
                    cpl_st.s2_phase == CPL_S2_WAIT ||
                    cpl_st.s2_phase == CPL_S2_EXPO ||
                    cpl_st.s2_phase == CPL_S2_DWELL ||
                    cpl_st.s3_phase == CPL_S3_WAIT_CURE ||
                    cpl_st.s3_phase == CPL_S3_PEEL ||
                    cpl_st.s3_phase == CPL_S3_LIFT ||
                    cpl_st.s3_phase == CPL_S3_WAIT_LIFT);
}

static void cpl_save(void)
{
    char path[160], line[32];
    int n = snprintf(line, sizeof line, "%d %d\n", cpl_on ? 1 : 0, cpl_dry_skip ? 1 : 0);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, CPL_FILE);
    write_small(path, line, n);
}

static int cpl_dryrun_active(void)
{
#ifdef SG_RELEASE_BUILD
    return 0;
#else
    return cpl_dry_cached;
#endif
}

static int cpl_probe_hook(void *fsm, void *msg)
{
    cpl_fsm_fn orig = (cpl_fsm_fn)(uintptr_t)SG_FSM_PROBE_FN;
    uintptr_t P;
    int ev;
    if (!cpl_ok || !cpl_on || !cpl_dry_skip || SG_READONLY || !fsm || !msg || !cpl_dryrun_active())
        return orig(fsm, msg);
    P = (uintptr_t)HW((uintptr_t)fsm + 20u);
    ev = HI((uintptr_t)msg);
    if (P && !(P & 3u) && ev == CPL_EV_ENTER) {
        ((void (*)(void *, void *))(uintptr_t)SG_FSM_TRANS)(fsm, (void *)(P + SG_FSM_S1_SLOT));
        return 1;
    }
    return orig(fsm, msg);
}

static int cpl_level_hook(void *fsm, void *msg)
{
    cpl_fsm_fn orig = (cpl_fsm_fn)(uintptr_t)SG_FSM_LEVEL_FN;
    uintptr_t P;
    int ev;
    if (!cpl_ok || !cpl_on || !cpl_dry_skip || SG_READONLY || !fsm || !msg || !cpl_dryrun_active())
        return orig(fsm, msg);
    P = (uintptr_t)HW((uintptr_t)fsm + 20u);
    ev = HI((uintptr_t)msg);
    if (P && !(P & 3u) && ev == CPL_EV_ENTER) {
        ((void (*)(void *, void *))(uintptr_t)SG_FSM_TRANS)(fsm, (void *)(P + SG_FSM_S1_SLOT));
        return 1;
    }
    return orig(fsm, msg);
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

static int zc_tilt_deg(double *out_deg)
{
    uint32_t p = HW(SG_Z_PTR + 4u);
    double d, deg;
    if (p < 0x100000u || p > 0x10000000u || (p & 3u))
        return 0;
    d = *(volatile double *)(uintptr_t)(p + SG_AX_MM_PER_STEP);
    if (!(d > 1e-5 && d < 1.0) || !HB(p + SG_AX_HOMED))
        return 0;
    deg = (double)HI(p + SG_AX_POS_STEPS) * d;
    if (!(deg >= -30.0 && deg <= 360.0))
        return 0;
    if (out_deg)
        *out_deg = deg;
    return 1;
}

static int zc_tilt_is_zero(void)
{
    double deg = 0.0;
    if (!zc_tilt_deg(&deg))
        return 0;
    return (deg >= -1.5 && deg <= 1.5);
}

static uint64_t cpl_s1_t0_ms = 0u;
static double   cpl_s1_cur_pk_g = 0.0;
static int      cpl_s1_obs = 0;
static uint32_t cpl_s1_last_ms = 0u;
static double   cpl_s1_last_pk_g = 0.0;
static double   cpl_s1_prev_isl = 0.0;
static int      zc_s1_watch = 0;

static void zc_peek_comp_g(double *force_g, uint64_t *age_ms)
{
    double raw = 0.0, k = s_active ? s_k : w_k, zraw = 0.0;
    const char *rsrc = NULL;
    *force_g = 0.0;
    *age_ms = 9999u;
    if (k == 0.0 || !sg_hist_mean(1, &raw) || !cur_ref(&zraw, &rsrc))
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
    /* Compression into the vat is positive; clamp negative tension/buoyancy to 0 */
    *force_g = (raw - zraw) / k;
    if (*force_g < 0.0)
        *force_g = 0.0;
}

static void zc_read_gauge(double *force_g, double *df_dt_gs, uint64_t *age_ms)
{
    uint64_t now = raw_us() / 1000u;
    *df_dt_gs = 0.0;
    zc_peek_comp_g(force_g, age_ms);
    if (*age_ms >= 9999u)
        return;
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

    if (!cpl_ok || SG_READONLY || !fsm || !msg)
        return orig(fsm, msg);
    P = (uintptr_t)HW((uintptr_t)fsm + 20u);
    if (!P || (P & 3u) || cpl_hooked_P != P)
        return orig(fsm, msg);
    ev = HI((uintptr_t)msg);

    /* Passive STAGE1 telemetry (runs even with Z-Squish OFF, zero motion impact) */
    if (ev == CPL_EV_ENTER) {
        double fg = 0.0;
        uint64_t age = 9999u;
        cpl_s1_t0_ms = raw_us() / 1000u;
        cpl_s1_cur_pk_g = 0.0;
        cpl_s1_obs = 1;
        zc_peek_comp_g(&fg, &age);
        if (age <= 200u && fg > cpl_s1_cur_pk_g)
            cpl_s1_cur_pk_g = fg;
    } else if (ev == CPL_EV_TICK && cpl_s1_obs) {
        double fg = 0.0;
        uint64_t age = 9999u;
        zc_peek_comp_g(&fg, &age);
        if (age <= 200u && fg > cpl_s1_cur_pk_g)
            cpl_s1_cur_pk_g = fg;
    } else if (ev == CPL_EV_EXIT && cpl_s1_obs) {
        uint64_t now_ms = raw_us() / 1000u;
        cpl_s1_last_ms = (now_ms >= cpl_s1_t0_ms && (now_ms - cpl_s1_t0_ms) < 600000u)
                         ? (uint32_t)(now_ms - cpl_s1_t0_ms) : 0u;
        cpl_s1_last_pk_g = cpl_s1_cur_pk_g;
        cpl_s1_obs = 0;
    } else if (ev == CPL_EV_STOP) {
        cpl_s1_obs = 0;
    }

    if (!zc_ok || (!zc_cfg.squish_on && !zc_s1_active && !zc_s1_wait_tilt && !zc_s1_aborted && !zc_s1_watch))
        return orig(fsm, msg);

    if (ev == CPL_EV_ENTER) {
        int r;
        zc_s1_active = 0;
        zc_s1_wait_tilt = 0;
        zc_s1_aborted = 0;
        zc_s1_watch = 0;
        zc_prev_ms = 0u;
        sgzc_reset_layer(&zc_st);
        r = orig(fsm, msg);
        if (sg_gauge_hz() >= 20) {
            int zok = 0, ebot = 0, etrans = 0, have_g = 0;
            int layer0 = HI(P + SG_PO_LAYER);
            struct lp_geom lg;
            double z_now = zm_live_mm(&zok);
            double z_zero = 0.0;
            double z_tgt = (double)HF(P + SG_PO_ZT);
            memset(&lg, 0, sizeof lg);
            have_g = sgla_geom_for_layer(layer0, &lg) || sglayer_geom(&lg);
            sgexpo_eff_layers(P, &ebot, &etrans);
            if (zok && zm_zero_mm(&z_zero) &&
                z_now > z_tgt + 0.05 && z_tgt >= z_zero - 0.05 && z_tgt < SG_Z_MAX_MM) {
                if (sgzc_should_squish(&zc_cfg, layer0 < ebot,
                                       cpl_st.last_wait_ms, cpl_s1_last_pk_g,
                                       have_g, lg.max_isl_cm2, cpl_s1_prev_isl)) {
                    /* Heavy/slow-wait layer: stop stock Z so Tilt Return finishes to 0 deg before Z-Squish */
                    ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
                    zc_s1_wait_tilt = 1;
                } else {
                    /* Light/fast-wait layer: 0.0 s overhead stock descent with 40 Hz reactive safety brake */
                    zc_st.layers_skipped++;
                    zc_s1_watch = 1;
                }
            }
            if (have_g && lg.max_isl_cm2 > 0.0)
                cpl_s1_prev_isl = lg.max_isl_cm2;
        }
        cpl_sync_busy();
        return r;
    }
    if (ev == CPL_EV_STOP || ev == CPL_EV_EXIT) {
        if (zc_s1_active || zc_s1_wait_tilt || zc_s1_aborted) {
            ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
            zc_s1_active = 0;
            zc_s1_wait_tilt = 0;
            zc_s1_aborted = 0;
        }
        zc_s1_watch = 0;
        sgzc_reset_layer(&zc_st);
        cpl_sync_busy();
        return orig(fsm, msg);
    }
    if (ev != CPL_EV_TICK)
        return orig(fsm, msg);

    if (zc_s1_aborted)
        return 0; /* hold Z safely until user pauses/stops */

    if (zc_s1_wait_tilt) {
        if (!((int (*)(int))(uintptr_t)SG_AXIS_IDLE)(1) || !zc_tilt_is_zero())
            return 0; /* wait for Tilt Return to settle at 0 deg */
        zc_s1_wait_tilt = 0;
        zc_s1_active = 1;
        cpl_sync_busy();
    }

    if (!zc_s1_active) {
        /* Reactive 40 Hz brake on skipped light layers (only triggers if force unexpectedly spikes) */
        if (zc_s1_watch && zc_cfg.squish_on && cpl_s1_cur_pk_g >= zc_cfg.f_cap_g * 0.80) {
            int zok = 0, z0ok = 0;
            double z_now = zm_live_mm(&zok), z_zero = 0.0;
            double z_tgt = (double)HF(P + SG_PO_ZT);
            z0ok = zm_zero_mm(&z_zero);
            if (zok && z0ok && z_tgt >= z_zero - 0.05 && z_tgt < SG_Z_MAX_MM) {
                sgzc_in_t in;
                sgzc_cmd_t cmd;
                double fg = 0.0, df = 0.0, d_step = 0.0;
                uint64_t age = 9999u;
                uint32_t zp = z_axis(&d_step);
                double fk = s_active ? s_k : w_k;
                int32_t fths = HI(SG_MACH + SG_MS_FOREIGN);
                zc_read_gauge(&fg, &df, &age);
                memset(&in, 0, sizeof in);
                in.now_ms = raw_us() / 1000u;
                in.is_40hz = (sg_gauge_hz() >= 20);
                in.z_homed = zp ? (HB(zp + SG_AX_HOMED) != 0) : 0;
                in.z_armed = (HI(SG_Z_ARMED) != 0);
                in.z_idle = ((int (*)(int))(uintptr_t)SG_AXIS_IDLE)(0);
                in.tilt_is_zero = zc_tilt_is_zero();
                in.z_now_mm = z_now;
                in.z_zero_mm = z_zero;
                in.z_target_mm = z_tgt;
                in.z_max_mm = SG_Z_MAX_MM;
                in.foreign_cap_g = (fk > 0.0 && fths > 0) ? ((double)fths * 100.0 / fk) : 0.0;
                in.gauge_fresh = (age <= 100u);
                in.gauge_age_ms = age;
                in.force_comp_g = fg;
                in.df_dt_gs = df;
                sgzc_phase_t rph = sgzc_reactive_brake(&zc_st, &zc_cfg, &in, &cmd);
                if (rph == SGZC_ABORT_FORCE) {
                    int l1 = HI(P + SG_PO_LAYER) + 1;
                    char amsg[96], araw[96];
                    ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
                    zc_s1_watch = 0;
                    zc_s1_aborted = 0;
                    cpl_sync_busy();
                    snprintf(amsg, sizeof amsg, "Z-Squish force limit exceeded on layer %d (%.0f g) — paused", l1, fg);
                    snprintf(araw, sizeof araw, "zc_rbrk_abort L%d fg=%.0f", l1, fg);
                    alert_add(6, "cpl", amsg, araw);
                    sg_sdcp_action("pause", l1, "zc_force_abort");
                    return orig(fsm, msg);
                }
                if (rph == SGZC_HOLD) {
                    ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
                    zc_s1_watch = 0;
                    zc_s1_active = 1;
                    cpl_sync_busy();
                    return 0;
                }
            }
        }
        return orig(fsm, msg);
    }

    /* Run closed-loop Z-Squish only when descending from above z_target */
    {
        int zok = 0, z0ok = 0;
        double z_now = zm_live_mm(&zok);
        double z_zero = 0.0;
        double z_tgt = (double)HF(P + SG_PO_ZT);
        z0ok = zm_zero_mm(&z_zero);
        if (!zok || !z0ok || !(z_tgt >= z_zero - 0.05 && z_tgt < SG_Z_MAX_MM)) {
            if (z0ok && z_tgt >= z_zero - 0.02 && z_tgt < SG_Z_MAX_MM - 2.0)
                ((void (*)(int, int, float, float))(uintptr_t)SG_Z_MOVE)(0, 0, (float)z_tgt, 0.5f);
            zc_s1_active = 0;
            cpl_sync_busy();
            return orig(fsm, msg);
        }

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
        in.z_idle = ((int (*)(int))(uintptr_t)SG_AXIS_IDLE)(0);
        in.tilt_is_zero = zc_tilt_is_zero();
        in.z_now_mm = z_now;
        in.z_zero_mm = z_zero;
        in.z_target_mm = z_tgt;
        in.z_max_mm = SG_Z_MAX_MM;
        {
            double fk = s_active ? s_k : w_k;
            int32_t fths = HI(SG_MACH + SG_MS_FOREIGN);
            in.foreign_cap_g = (fk > 0.0 && fths > 0) ? ((double)fths * 100.0 / fk) : 0.0;
        }
        in.gauge_fresh = (age <= 100u);
        in.gauge_age_ms = age;
        in.force_comp_g = fg;
        in.df_dt_gs = df;

        sgzc_phase_t ph = sgzc_squish_step(&zc_st, &zc_cfg, &in, &cmd);
        if (cmd.do_stop)
            ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
        if (cmd.do_move)
            ((void (*)(int, int, float, float))(uintptr_t)SG_Z_MOVE)(0, 0, (float)cmd.target_mm, (float)cmd.speed_mms);

        if (ph == SGZC_ABORT_FORCE) {
            int l1 = HI(P + SG_PO_LAYER) + 1;
            ((void (*)(int))(uintptr_t)SG_Z_STOP)(0);
            zc_s1_active = 0;
            zc_s1_aborted = 0;
            cpl_sync_busy();
            alert_add(6, "zctrl", "Z-Squish hard force cap exceeded — Z stopped, pause requested", "zctrl_force_cap");
            sg_sdcp_action("pause", l1, "zctrl_force_cap");
            return orig(fsm, msg);
        }
        if (ph == SGZC_FALLBACK) {
            zc_s1_active = 0;
            cpl_sync_busy();
            /* Ensure Z finishes descending to z_tgt instead of exposing in mid-air */
            if (z_now > z_tgt + 0.01 && z_tgt >= z_zero - 0.02 && z_tgt < SG_Z_MAX_MM - 2.0)
                ((void (*)(int, int, float, float))(uintptr_t)SG_Z_MOVE)(0, 0, (float)z_tgt, 0.5f);
            return orig(fsm, msg);
        }
        if (ph == SGZC_FAST || ph == SGZC_CLOSED || ph == SGZC_HOLD || ph == SGZC_SETTLE)
            return 0;
        zc_s1_active = 0;
        cpl_sync_busy();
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
    uintptr_t P = (uintptr_t)ctx;
    (void)el;
    (void)min_ms;
    (void)max_ms;
#ifdef SGTAP_AA
    /* Never start exposure while efc_thread is pre-swapping EFC/AW/XY Pass 0 */
    if (efc_swapping)
        return 0;
    /* Short grace window so efc_thread (10 ms poll) can pick up a fresh SPI burst when Wait=0 */
    if (efc_cap && el < 50u) {
        int pending = 0;
        pthread_mutex_lock(&efc_lock);
        pending = (efc_ready >= 0 && efc_ready_seq != efc_used_seq);
        pthread_mutex_unlock(&efc_lock);
        if (pending)
            return 0;
    }
#endif
    /* Direct 40+ Hz Dynamic Wait evaluation inside STAGE2 tick (zero 20 Hz polling lag) */
    return sgwait_cpl_step(P, raw_us() / 1000u);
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

static void cpl_h_on_layer_done(void *ctx, int layer0, int ok);

#ifdef SGTAP_AA
static uint8_t cpl_read_uv_pwm(uintptr_t P)
{
    float pf = HF(P + SG_PO_UV);
    return (uint8_t)(pf > 0.0f ? (pf >= 4294967040.0f ? 0xffu : (uint32_t)pf & 0xffu) : 0u);
}

static int cpl_plan_mx(uintptr_t P, int layer0, int dry, sgcpl_plan_t *out)
{
    int bot = HI(P + E_BOT), trans = (int)(HW(P + E_TRANS) & 0xffffu);
    if (!mx_on || !mx_avail || SG_READONLY)
        return 0;
    if (bot < 0 || bot > 1000 || trans < 0 || trans > 1000 || layer0 < bot + trans)
        return 0;
    if (layer0 + 1 < mx_from)
        return 0;
    if (HW(E_MODE) != 0xffffffffu || !mx_uvcode_ok())
        return 0;

    /* Reuse already-committed plan on WAIT -> EXPO refresh */
    if (!(cpl_mp.kind == CPL_MP_MX && cpl_mp.layer0 == layer0 && mxp.valid && mxp.layer == layer0)) {
        double tq[8], dtf[8];
        unsigned litf[8];
        if (!mx_prep())
            return 0;
        if (mxp.nz == 8) {
            for (int i = 0; i < 8; i++)
                tq[mx_stream_zone(i, 8)] = mx_t[i];
            mxp.n = mxm_plan8(tq, mxp.content, mxp.dt, mxp.lit);
            mxp.nfull = mxm_plan8(tq, 0xffu, dtf, litf);
        } else if (mxp.nz == 6) {
            for (int i = 0; i < 6; i++)
                tq[mx_stream_zone(i, 6)] = mx_t[i];
            mxp.n = mxm_plan6(tq, mxp.content, mxp.dt, mxp.lit);
            mxp.nfull = mxm_plan6(tq, 0x3fu, dtf, litf);
        } else {
            for (int i = 0; i < 4; i++)
                tq[mx_stream_zone(i, 4)] = mx_t[i];
            mxp.n = mxm_plan(tq, mxp.content, mxp.dt, mxp.lit);
            mxp.nfull = mxm_plan(tq, 0x0fu, dtf, litf);
        }
        mxp.used_seq = mxp.seq;
        mxp.prep = 0;
        if (mxp.n < 1 || mxp.n > CPL_MAX_PASS) {
            mx_busy = -1;
            mx_seterr("layer is empty (file time)");
            return 0;
        }
        mxp.orig = HF(P + E_EXPO);
        mxp.layer = layer0;
        mxp.pwm = cpl_read_uv_pwm(P);
        mxp.valid = 1;
        mx_st = 1;
        mx_k = 1;
        mx_n = mxp.n;
        mx_planned++;
        mx_seterr("");
        cpl_mp.kind = CPL_MP_MX;
        cpl_mp.layer0 = layer0;
        cpl_mp.mx_nz = mxp.nz;
        memset(cpl_mp.mx_got, 0, sizeof cpl_mp.mx_got);
    }

    if (cpl_st.s2_phase == CPL_S2_WAIT) {
        mx_st = 2;
        cpl_mp.ref_us = mx_raw_us();
    }
    out->valid = 1;
    out->n_pass = mxp.n;
    for (int k = 0; k < mxp.n; k++) {
        out->pass[k].dur_ms = (uint32_t)(mxp.dt[k] * 1000.0 + 0.5);
        out->pass[k].dwell_ms = 0u;
        out->pass[k].pwm = dry ? 0u : mxp.pwm;
        out->pass[k].need_stream = (uint8_t)(k > 0 ? 1u : 0u);
    }
    return 1;
}

static int cpl_plan_aw(uintptr_t P, int layer0, int dry, sgcpl_plan_t *out)
{
    float orig = HF(P + E_EXPO);
    int npass, expo_pct;
    double pass_ms;
    uint8_t pwm;

    if (!aw_avail || SG_READONLY || HW(E_MODE) != 0xffffffffu || !mx_uvcode_ok())
        return 0;
    if (!(orig >= 200.0f && orig < 3.6e6f))
        return 0;

    pthread_mutex_lock(&efc_lock);
    if (aw_pre_layer != layer0 || !aw_pre_src || !aw_pre_len || aw_pre_npass < 2 || aw_pre_npass > 3) {
        pthread_mutex_unlock(&efc_lock);
        return 0;
    }
    npass = aw_pre_npass;
    expo_pct = aw_pre_expo_pct;
    if (expo_pct < 50 || expo_pct > 100)
        expo_pct = 100;
    cpl_mp.kind = CPL_MP_AW;
    cpl_mp.layer0 = layer0;
    cpl_mp.aw_npass = npass;
    cpl_mp.aw_stages = aw_pre_stages;
    cpl_mp.aw_dwell_ms = aw_pre_dwell_ms;
    cpl_mp.aw_use_prev = aw_pre_use_prev;
    cpl_mp.aw_pre_ms = aw_pre_ms;
    cpl_mp.aw_tx_us = (uint64_t)aw_pre_tx0_ms * 1000u;
    cpl_mp.aw_xy_x = aw_pre_xy_x;
    cpl_mp.aw_xy_y = aw_pre_xy_y;
    cpl_mp.aw_xy_aa = aw_pre_xy_aa;
    cpl_mp.aw_cw = aw_pre_cw;
    cpl_mp.aw_ch = aw_pre_ch;
    cpl_mp.aw_phase = aw_pre_phase;
    cpl_mp.aw_passes[0] = aw_pre_passes[0];
    cpl_mp.aw_passes[1] = aw_pre_passes[1];
    cpl_mp.aw_passes[2] = aw_pre_passes[2];
    cpl_mp.aw_src = aw_pre_src;
    cpl_mp.aw_src_len = aw_pre_len;
    cpl_mp.aw_bytes = aw_pre_bytes;
    cpl_mp.aw_got[0] = cpl_mp.aw_got[1] = cpl_mp.aw_got[2] = 0.0f;
    if (cpl_st.s2_phase == CPL_S2_WAIT) {
        aw_st = 2;
        aw_cur_layer = layer0 + 1;
        aw_cur_pass = 1;
    }
    pthread_mutex_unlock(&efc_lock);

    pass_ms = (double)orig * ((double)expo_pct / 100.0);
    if (pass_ms < 100.0)
        pass_ms = 100.0;
    pwm = dry ? 0u : cpl_read_uv_pwm(P);

    out->valid = 1;
    out->n_pass = npass;
    for (int k = 0; k < npass; k++) {
        out->pass[k].dur_ms = (uint32_t)(pass_ms + 0.5);
        out->pass[k].dwell_ms = (k + 1 < npass && cpl_mp.aw_dwell_ms > 0) ? (uint32_t)cpl_mp.aw_dwell_ms : 0u;
        out->pass[k].pwm = pwm;
        out->pass[k].need_stream = (uint8_t)(k > 0 ? 1u : 0u);
    }
    return 1;
}

static int cpl_plan_efc(uintptr_t P, int layer0, int dry, sgcpl_plan_t *out)
{
    float orig = HF(P + E_EXPO);
    int mode, edge_pct, cal_on, nlay, core_first, fb_ready;
    int xy_x = 10000, xy_y = 10000, xy_aa = 1;
    double t_core_ms = 0.0, t_edge_ms = 0.0;
    uint8_t pwm;

    if (!efc_avail || !efc_on || SG_READONLY || HW(E_MODE) != 0xffffffffu || !mx_uvcode_ok())
        return 0;
    nlay = efc_target_layers(P);
    if (layer0 < 0 || layer0 >= nlay)
        return 0;

    pthread_mutex_lock(&efc_lock);
    mode = efc_mode;
    edge_pct = efc_edge_pct;
    cal_on = efc_cal_on;
    core_first = (efc_pre_layer == layer0 && efc_pre_idx >= 0 && efc_buf[efc_pre_idx] && efc_pre_len > 0);
    fb_ready = (!core_first && efc_fb_layer == layer0 && efc_fb_len > 0 && efc_out);
    pthread_mutex_unlock(&efc_lock);

    if (!cal_on) {
        int rm, ri, re, rd, rt;
        if (sgexpo_rp_efc(&rm, &ri, &re, &rd, &rt)) {
            mode = rm;
            edge_pct = re;
        }
    }
    if (mode != 0 || (!core_first && !fb_ready))
        return 0;
    if (!efc_calc_2stage_ms(orig, edge_pct, &t_core_ms, &t_edge_ms))
        return 0;
    if (xy_avail)
        (void)sgexpo_rp_xy(&xy_x, &xy_y, &xy_aa);

    cpl_mp.kind = CPL_MP_EFC;
    cpl_mp.layer0 = layer0;
    cpl_mp.efc_nlay = nlay;
    cpl_mp.efc_core_first = core_first;
    cpl_mp.efc_xy_x = xy_x;
    cpl_mp.efc_xy_y = xy_y;
    cpl_mp.efc_xy_aa = xy_aa;
    cpl_mp.efc_s2_buf = core_first ? efc_buf[efc_pre_idx] : efc_out;
    cpl_mp.efc_s2_len = core_first ? efc_pre_len : efc_fb_len;
    cpl_mp.efc_ms = core_first ? efc_pre_ms : efc_fb_ms;
    cpl_mp.efc_got[0] = cpl_mp.efc_got[1] = 0.0f;
    if (cpl_st.s2_phase == CPL_S2_WAIT) {
        pthread_mutex_lock(&efc_lock);
        efc_st = 2;
        efc_cur_layer = layer0 + 1;
        efc_cur_nlay = nlay;
        pthread_mutex_unlock(&efc_lock);
    }

    pwm = dry ? 0u : cpl_read_uv_pwm(P);
    out->valid = 1;
    out->n_pass = 2;
    out->pass[0].dur_ms = (uint32_t)((core_first ? t_core_ms : t_edge_ms) + 0.5);
    out->pass[0].dwell_ms = 0u;
    out->pass[0].pwm = pwm;
    out->pass[0].need_stream = 0u;
    out->pass[1].dur_ms = (uint32_t)((core_first ? t_edge_ms : t_core_ms) + 0.5);
    out->pass[1].dwell_ms = 0u;
    out->pass[1].pwm = pwm;
    out->pass[1].need_stream = 1u;
    return 1;
}
#endif

static int cpl_h_plan_layer(void *ctx, int layer0, sgcpl_plan_t *out)
{
    uintptr_t P = (uintptr_t)ctx;
    int dry = cpl_dry_cached;
    float expo_ms, uv_f, wait_ms, extra_ms;

    if (!P || (P & 3u) || !out)
        return -1;
    if (cpl_mp.kind != CPL_MP_NONE && cpl_mp.layer0 != layer0)
        cpl_h_on_layer_done(ctx, cpl_mp.layer0, 0);

    wait_ms = HF(P + SG_PO_WAIT);
    extra_ms = HF(P + SG_PO_EXTRA);
    if (!(wait_ms >= 0.0f && wait_ms < 3.6e6f)) wait_ms = 0.0f;
    if (!(extra_ms >= 0.0f && extra_ms < 3.6e6f)) extra_ms = 0.0f;

    memset(out, 0, sizeof *out);
    out->min_wait_ms = 0u;
    out->max_wait_ms = (uint32_t)(wait_ms + extra_ms);
    if (cpl_st.s2_phase == CPL_S2_IDLE) {
        /* Apply Resin Profiles / Manual Exposure synchronously before reading P+SG_PO_EXPO/UV (even when Wait=0) */
        uint64_t now_ms = raw_us() / 1000u;
        sgexpo_step(P, now_ms);
        /* Start 40+ Hz Dynamic Wait directly on STAGE2 entry */
        sgwait_cpl_begin(P, cpl_st.wait_t0_ms, now_ms, &out->min_wait_ms, &out->max_wait_ms);
    } else if (cpl_st.s2_phase == CPL_S2_WAIT) {
        /* Wait finished -> finalize Dynamic Wait stats/tare before Pass 0 UV ON */
        sgwait_cpl_finish(P, raw_us() / 1000u);
    }

#ifdef SGTAP_AA
    /* 1. Native .lumen MULTI_SECTOR plan without hacking P+SG_PO_EXPO */
    if (lum_active && lum_cur_plan.valid && lum_cur_plan.layer == layer0 &&
        lum_cur_plan.nsec >= 2 && lum_cur_plan.nsec <= CPL_MAX_PASS) {
        cpl_mp.kind = CPL_MP_LUMEN;
        cpl_mp.layer0 = layer0;
        out->valid = 1;
        out->n_pass = lum_cur_plan.nsec;
        for (int s = 0; s < lum_cur_plan.nsec; s++) {
            out->pass[s].dur_ms = lum_cur_plan.exp_ms[s];
            out->pass[s].dwell_ms = 0u;
            out->pass[s].pwm = dry ? 0u : lum_cur_plan.pwm[s];
            out->pass[s].need_stream = (uint8_t)(s > 0 ? 1u : 0u);
        }
        return 0;
    }
    /* 2. Native Multi Exposure 4/6/8-zone */
    if (cpl_plan_mx(P, layer0, dry, out))
        return 0;
    /* 3. Native Anti-Warp 2/3-pass */
    if (cpl_plan_aw(P, layer0, dry, out))
        return 0;
    /* 4. Native EFC 2-Stage */
    if (cpl_plan_efc(P, layer0, dry, out))
        return 0;
#endif
    cpl_mp.kind = CPL_MP_NONE;
    cpl_mp.layer0 = layer0;
    expo_ms = HF(P + SG_PO_EXPO);
    uv_f = HF(P + SG_PO_UV);
    if (!(expo_ms >= 0.0f && expo_ms < 3.6e6f))
        return -1;
    if (!(uv_f >= 0.0f && uv_f <= 255.0f))
        uv_f = 255.0f;
    out->valid = 1;
    out->n_pass = 1;
    out->pass[0].dur_ms = (uint32_t)expo_ms;
    out->pass[0].dwell_ms = 0u;
    out->pass[0].pwm = dry ? 0u : (uint8_t)(unsigned)uv_f;
    out->pass[0].need_stream = 0u;
    return 0;
}

static int cpl_h_stream_pass(void *ctx, int layer0, int pass_idx)
{
    uintptr_t P = (uintptr_t)ctx;
#ifdef SGTAP_AA
    if (cpl_mp.kind == CPL_MP_LUMEN && pass_idx > 0 && pass_idx < CPL_MAX_PASS) {
        char spath[128];
        snprintf(spath, sizeof spath, "%s.s%d", LUM_CUR_RLE, pass_idx);
        return lum_inject_file(spath, 0);
    }
    if (cpl_mp.kind == CPL_MP_MX && pass_idx > 0 && pass_idx < mxp.n) {
        int nz = cpl_mp.mx_nz;
        size_t olen = nz == 8 ? mxm_build8(mx_buf[mxp.buf], mxp.len, mx_off, mxp.lit[pass_idx], mx_out)
                    : nz == 6 ? mxm_build6(mx_buf[mxp.buf], mxp.len, mx_off, mxp.lit[pass_idx], mx_out)
                              : mxm_build(mx_buf[mxp.buf], mxp.len, mx_off, mxp.lit[pass_idx], mx_out);
        int rc;
        mx_k = pass_idx + 1;
        cpl_swap_tid = (pid_t)syscall(SYS_gettid);
        rc = mx_swap(mx_out, olen);
        cpl_swap_tid = 0;
        if (rc != 0) {
            char amsg[96], araw[104];
            mx_seterr("writing to the display board failed (UV off, pause requested)");
            snprintf(amsg, sizeof amsg, "Multi Exposure LCD swap failed on layer %d — UV off, pause requested", layer0 + 1);
            snprintf(araw, sizeof araw, "mx_swap_fail L%d stage=%d/%d (len=%u)", layer0 + 1, pass_idx + 1, mxp.n, (unsigned)olen);
            alert_add(6, "mx", amsg, araw);
            sg_sdcp_action("pause", layer0 + 1, "mx_swap_fail");
            return -1;
        }
        return 0;
    }
    if (cpl_mp.kind == CPL_MP_AW && pass_idx > 0 && pass_idx < cpl_mp.aw_npass) {
        const uint8_t *prev_ptr = NULL;
        size_t prev_len = 0;
        uint64_t tx0, tx1;
        int rc;
        pthread_mutex_lock(&efc_lock);
        aw_cur_pass = pass_idx + 1;
        if (cpl_mp.aw_use_prev && aw_prev_buf && aw_prev_len > 0 && aw_prev_layer == layer0 - 1) {
            prev_ptr = aw_prev_buf;
            prev_len = aw_prev_len;
        }
        pthread_mutex_unlock(&efc_lock);
        tx0 = mx_raw_us();
        cpl_swap_tid = (pid_t)syscall(SYS_gettid);
        rc = aw_swap_pass(prev_ptr, prev_len, cpl_mp.aw_src, cpl_mp.aw_src_len,
                          cpl_mp.aw_cw, cpl_mp.aw_ch, cpl_mp.aw_phase,
                          (unsigned)cpl_mp.aw_stages, cpl_mp.aw_passes[pass_idx], 0);
        cpl_swap_tid = 0;
        tx1 = mx_raw_us();
        cpl_mp.aw_tx_us += (tx1 - tx0);
        if (rc != 0) {
            char amsg[96], araw[104];
            pthread_mutex_lock(&efc_lock);
            snprintf(aw_err, sizeof aw_err, "L%d: pass %d swap failed (UV off, paused)", layer0 + 1, pass_idx + 1);
            pthread_mutex_unlock(&efc_lock);
            snprintf(amsg, sizeof amsg, "Anti-Warp pass %d swap failed on layer %d — UV off, pause requested", pass_idx + 1, layer0 + 1);
            snprintf(araw, sizeof araw, "aw_swap_fail L%d p%d", layer0 + 1, pass_idx + 1);
            alert_add(6, "aw", amsg, araw);
            sg_sdcp_action("pause", layer0 + 1, "aw_swap_fail");
            return -1;
        }
        return 0;
    }
    if (cpl_mp.kind == CPL_MP_EFC && pass_idx == 1 && cpl_mp.efc_s2_buf && cpl_mp.efc_s2_len > 0) {
        int rc;
        cpl_swap_tid = (pid_t)syscall(SYS_gettid);
        rc = mx_swap(cpl_mp.efc_s2_buf, cpl_mp.efc_s2_len);
        cpl_swap_tid = 0;
        if (rc != 0) {
            char amsg[96], araw[104];
            pthread_mutex_lock(&efc_lock);
            snprintf(efc_err, sizeof efc_err, "L%d: Stage 2 swap failed (UV off, paused)", layer0 + 1);
            pthread_mutex_unlock(&efc_lock);
            snprintf(amsg, sizeof amsg, "EFC Stage 2 LCD swap failed on layer %d — UV off, pause requested", layer0 + 1);
            snprintf(araw, sizeof araw, "efc_s2_swap_fail L%d (len=%u)", layer0 + 1, (unsigned)cpl_mp.efc_s2_len);
            alert_add(6, "efc", amsg, araw);
            sg_sdcp_action("pause", layer0 + 1, "efc_swap_fail");
            return -1;
        }
        if (cpl_mp.efc_core_first && P && !(P & 3u)) {
            int ebot = 0, etrans = 0;
            sgexpo_eff_layers(P, &ebot, &etrans);
            aw_save_prev_if_needed(layer0, ebot, etrans, cpl_mp.efc_s2_buf, cpl_mp.efc_s2_len,
                                   cpl_mp.efc_xy_x, cpl_mp.efc_xy_y, cpl_mp.efc_xy_aa);
        } else {
            aw_clear_prev();
        }
        return 0;
    }
#endif
    (void)P;
    (void)layer0;
    (void)pass_idx;
    return 0;
}

static void cpl_h_on_pass_done(void *ctx, int layer0, int pass_idx, uint32_t actual_ms)
{
    (void)ctx;
    (void)layer0;
#ifdef SGTAP_AA
    if (cpl_mp.kind == CPL_MP_MX && pass_idx >= 0 && pass_idx < mxp.n) {
        double s = (double)actual_ms / 1000.0;
        for (int q = 0; q < cpl_mp.mx_nz; q++)
            if (mxp.lit[pass_idx] >> q & 1u)
                cpl_mp.mx_got[q] += s;
    } else if (cpl_mp.kind == CPL_MP_AW && pass_idx >= 0 && pass_idx < 3) {
        cpl_mp.aw_got[pass_idx] = (float)actual_ms / 1000.0f;
    } else if (cpl_mp.kind == CPL_MP_EFC && pass_idx >= 0 && pass_idx < 2) {
        cpl_mp.efc_got[pass_idx] = (float)actual_ms / 1000.0f;
    }
#else
    (void)pass_idx;
    (void)actual_ms;
#endif
}

static void cpl_h_on_layer_done(void *ctx, int layer0, int ok)
{
    uintptr_t P = (uintptr_t)ctx;
    sgwait_cpl_finish(P, raw_us() / 1000u);
#ifdef SGTAP_AA
    if (cpl_mp.kind == CPL_MP_MX) {
        mx_record(layer0, mxp.n, cpl_mp.mx_got, cpl_mp.ref_us, ok);
        mx_plan_done();
    } else if (cpl_mp.kind == CPL_MP_AW) {
        if (ok && cpl_mp.aw_src && cpl_mp.aw_src_len > 0)
            aw_save_prev(layer0, cpl_mp.aw_src, cpl_mp.aw_src_len,
                         cpl_mp.aw_xy_x, cpl_mp.aw_xy_y, cpl_mp.aw_xy_aa);
        aw_clear_pre();
        pthread_mutex_lock(&efc_lock);
        aw_st = 0;
        if (ok) {
            aw_cnt_ok++;
            aw_last_ms = cpl_mp.aw_pre_ms;
            aw_last_tx_ms = (int)(cpl_mp.aw_tx_us / 1000u);
            aw_last_bytes = (unsigned)cpl_mp.aw_bytes;
            aw_last_t[0] = cpl_mp.aw_got[0];
            aw_last_t[1] = cpl_mp.aw_got[1];
            aw_last_t[2] = cpl_mp.aw_got[2];
            aw_err[0] = 0;
        } else {
            aw_cnt_fail++;
            if (!aw_err[0])
                snprintf(aw_err, sizeof aw_err, "L%d: aborted", layer0 + 1);
        }
        pthread_mutex_unlock(&efc_lock);
    } else if (cpl_mp.kind == CPL_MP_EFC) {
        efc_clear_pre();
        pthread_mutex_lock(&efc_lock);
        efc_st = 0;
        if (ok) {
            efc_cnt_ok++;
            efc_last_ms = cpl_mp.efc_ms;
            efc_last_t1 = cpl_mp.efc_got[0];
            efc_last_t2 = cpl_mp.efc_got[1];
        } else {
            efc_sk_fail++;
            if (!efc_err[0])
                snprintf(efc_err, sizeof efc_err, "L%d: aborted", layer0 + 1);
        }
        pthread_mutex_unlock(&efc_lock);
    }
#else
    (void)layer0;
    (void)ok;
#endif
    cpl_mp.kind = CPL_MP_NONE;
}

static void cpl_h_lcd_commit(void *ctx)
{
    (void)ctx;
#if SG_SPI_RAW_STREAM
    ((int (*)(uint8_t))(uintptr_t)SG_LCD_CMD)((uint8_t)SG_LCD_COMMIT_CMD);
#else
    ((int (*)(void))(uintptr_t)SG_LCD_CMD)();
#endif
}

static void cpl_h_fan_set(void *ctx, int mode)
{
    (void)ctx;
    ((void (*)(int))(uintptr_t)SG_FAN_CTRL)(mode);
}

static void cpl_h_uv_off(void *ctx)
{
    (void)ctx;
    ((void (*)(int, int))(uintptr_t)SG_MX_UVON)(1, 0);
#ifdef SGTAP_AA
    if (dsp_uv_duty_now() > 0)
        dsp_uvpwm(0);
#endif
}

static void cpl_h_uv_on(void *ctx, uint8_t pwm)
{
    {
        double tdeg = 0.0;
        if (zc_tilt_deg(&tdeg) && (tdeg < -2.0 || tdeg > 2.0)) {
            int l1 = ctx ? (HI((uintptr_t)ctx + SG_PO_LAYER) + 1) : 0;
            char amsg[96], araw[96];
            cpl_h_uv_off(ctx);
            snprintf(amsg, sizeof amsg, "CPL UV blocked on L%d: tilt at %.1f deg (not 0) — paused", l1, tdeg);
            snprintf(araw, sizeof araw, "cpl_uv_tilt_guard L%d deg=%.1f", l1, tdeg);
            alert_add(6, "cpl", amsg, araw);
            sg_sdcp_action("pause", l1, "cpl_tilt_not_zero");
            return;
        }
    }
    ((void (*)(int, int))(uintptr_t)SG_MX_UVON)(2, (int)pwm);
#ifdef SGTAP_AA
    {
        int duty = dsp_uv_duty_now();
        if (cpl_st.pass_idx == 0) {
            cpl_uv_duty0 = duty;
        } else if (cpl_mp.kind == CPL_MP_LUMEN) {
            if (pwm > 0u && duty <= 0) {
                alert_add(6, "cpl", "CPL UV failed to ignite on .lumen sector", "cpl_uv_dark");
                cpl_h_uv_off(ctx);
            }
        } else if (cpl_uv_duty0 > 0 && pwm == cpl_st.plan.pass[0].pwm &&
                   !sgexpo_uv_override_active() && duty != cpl_uv_duty0) {
            alert_add(6, "cpl", "CPL UV PWM mismatch after swap", "cpl_pwm_mismatch");
            cpl_h_uv_off(ctx);
        }
    }
#else
    (void)ctx;
#endif
}

static void cpl_h_set_flags(void *ctx, int wait_st, int expo_flag, uint64_t xstart_ms)
{
    uintptr_t P = (uintptr_t)ctx;
    if (!P || (P & 3u) || SG_READONLY)
        return;
    HB(P + SG_PO_STATE) = (uint8_t)wait_st;
    HB(P + SG_PO_FLAG) = (uint8_t)expo_flag;
    if (expo_flag)
        set_phase("exposure");
    else if (wait_st == 2)
        set_phase("wait");
    else
        set_phase("rest");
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

static int cpl_h_plan_stage3(void *ctx, int layer0, sgcpl_s3_plan_t *out)
{
    uintptr_t P = (uintptr_t)ctx;
    double deg = 0.0, spd = 0.0, ret_spd = 0.0, z_zero = 0.0;
    int tmode = 0;
    float wac, wal, z_dst, z_spd;

    if (!P || (P & 3u) || !out)
        return -1;
    if (!sgtilt_cpl_plan_release(layer0, &deg, &spd, &ret_spd, &tmode))
        return -1;
    if ((tmode != 0 && tmode != 1) || !zc_ok || !zc_cfg.hybrid_on)
        return 1; /* Delegate rare Z-first mode (tmode=2) and non-Hybrid prints to stock STAGE3 + t_ops[3] 100 Hz Tilt Physics */

    wac = HF(P + SG_PO_WAC);
    wal = HF(P + SG_PO_WAL);
    if (!(wac >= 0.0f && wac < 3.6e6f)) wac = 0.0f;
    if (!(wal >= 0.0f && wal < 3.6e6f)) wal = 0.0f;
    z_dst = HF(P + ZL_LIFTP);
    z_spd = HF(P + ZL_LSPD);
    if (!(z_dst >= -5.0f && z_dst < (float)SG_Z_MAX_MM)) z_dst = 0.0f;
    if (!(z_spd > 0.0f && z_spd <= 30.0f)) z_spd = 0.0f;

    memset(out, 0, sizeof *out);
    out->valid = 1;
    out->wait_after_cure_ms = (uint32_t)wac;
    out->wait_after_lift_ms = (uint32_t)wal;
    out->tilt_deg = deg;
    out->tilt_spd_ds = spd;
    out->ret_spd_ds = ret_spd;
    out->z_dst_mm = (double)z_dst;
    out->z_spd_mms = (double)z_spd;
    out->z_after_tilt = (tmode == 1) ? 1 : 0;
    out->tilt_return_in_s3 = (tmode == 1) ? 1 : 0;

    /* Conditional sequential Hybrid Z-Lift (clamped to SG_Z_MAX_MM - 2.0, zero P+ZL_LIFTP mutation) */
    if (zc_ok && zc_cfg.hybrid_on && !SG_READONLY && zm_zero_mm(&z_zero)) {
        int bot = 0, tr = 0;
        double z_tgt = (double)HF(P + SG_PO_ZT), lift_dst = 0.0;
        struct lp_geom lg;
        unsigned la_fl = 0u;
        int suc_st = sgtilt_suction_protect_active() ? 2 : 0;
        double prev_pk = sgtilt_last_peel_peak_g();
        int cav_p = (sgla_window_for_layer(layer0, &la_fl, NULL) && (la_fl & 8u)) ? 1 : 0;
        int have_g = sgla_geom_for_layer(layer0, &lg) || sglayer_geom(&lg);
        sgexpo_eff_layers(P, &bot, &tr);
        if (sgzc_plan_hybrid_lift(&zc_cfg, layer0 < bot + tr, suc_st, cav_p,
                                  have_g ? lg.cm2 : 0.0, prev_pk,
                                  z_tgt, z_zero, SG_Z_MAX_MM, &lift_dst)) {
            out->z_dst_mm = lift_dst;
            out->z_spd_mms = zc_cfg.v_fast_mms;
            out->z_after_tilt = 1;
            out->is_hybrid = 1;
            zc_st.hybrid_lifts++;
        }
    }
    if (!out->is_hybrid)
        return 1; /* Non-hybrid layers use stock STAGE3 + t_ops[3] 100 Hz Tilt Physics + native 0x7ad68 peel recorder */
    if (out->z_spd_mms > 0.0 && zm_zero_mm(&z_zero)) {
        double lo = out->is_hybrid ? z_zero : (z_zero - 0.05);
        if (out->z_dst_mm < lo)
            out->z_dst_mm = lo;
        if (out->z_dst_mm > SG_Z_MAX_MM - 2.0)
            out->z_dst_mm = SG_Z_MAX_MM - 2.0;
    }
    return 0;
}

static void cpl_h_tilt_move(void *ctx, double deg, double spd_ds)
{
    (void)ctx;
    set_phase("lift");
    ((void (*)(int, int, float, float))(uintptr_t)SG_Z_MOVE)(1, 0, (float)deg, (float)spd_ds);
}

static void cpl_h_tilt_return(void *ctx, double deg, double spd_ds)
{
    (void)ctx;
    set_phase("rest");
    ((void (*)(int, int, float, float))(uintptr_t)SG_Z_MOVE)(1, 29, (float)(-2.0 * deg), (float)spd_ds);
}

static int cpl_h_tilt_idle(void *ctx)
{
    (void)ctx;
    return ((int (*)(int))(uintptr_t)SG_AXIS_IDLE)(1);
}

static void cpl_h_z_move(void *ctx, double dst_mm, double spd_mms)
{
    (void)ctx;
    ((void (*)(int, int, float, float))(uintptr_t)SG_Z_MOVE)(0, 0, (float)dst_mm, (float)spd_mms);
}

static int cpl_h_z_idle(void *ctx)
{
    (void)ctx;
    return ((int (*)(int))(uintptr_t)SG_AXIS_IDLE)(0);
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
    cpl_h_uv_temp_c,
    cpl_h_on_pass_done,
    cpl_h_on_layer_done,
    cpl_h_plan_stage3,
    cpl_h_tilt_move,
    cpl_h_tilt_return,
    cpl_h_tilt_idle,
    cpl_h_z_move,
    cpl_h_z_idle
};

static int cpl_stage2_hook(void *fsm, void *msg)
{
    cpl_fsm_fn orig = (cpl_fsm_fn)(uintptr_t)SG_FSM_S2_FN;
    uintptr_t P;
    int ev, emode, layer0;
    uint64_t wt0;
    sgcpl_act_t act;

    if (!cpl_ok || SG_READONLY || !fsm || !msg)
        return orig(fsm, msg);
    P = (uintptr_t)HW((uintptr_t)fsm + 20u);
    if (!P || (P & 3u) || cpl_hooked_P != P)
        return orig(fsm, msg);

    ev = HI((uintptr_t)msg);
    if (ev == CPL_EV_ENTER && cpl_s1_obs) {
        uint64_t now_ms = raw_us() / 1000u;
        cpl_s1_last_ms = (now_ms >= cpl_s1_t0_ms && (now_ms - cpl_s1_t0_ms) < 600000u)
                         ? (uint32_t)(now_ms - cpl_s1_t0_ms) : 0u;
        cpl_s1_last_pk_g = cpl_s1_cur_pk_g;
        cpl_s1_obs = 0;
    }
    emode = HI(SG_UI + SG_UI_EMODE);
    layer0 = HI(P + SG_PO_LAYER);
    wt0 = read_u64(P + SG_PO_START);

    act = sgcpl_on_stage2(&cpl_st, &cpl_hal, (void *)P, ev, layer0, emode, wt0);
    cpl_sync_busy();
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
    uintptr_t P;
    int ev, emode, layer0;

    if (!cpl_ok || SG_READONLY || !fsm || !msg)
        return orig(fsm, msg);
    P = (uintptr_t)HW((uintptr_t)fsm + 20u);
    if (!P || (P & 3u) || cpl_hooked_P != P)
        return orig(fsm, msg);

    ev = HI((uintptr_t)msg);
    emode = HI(SG_UI + SG_UI_EMODE);
    layer0 = HI(P + SG_PO_LAYER);

    /* Apply Hybrid Z-Lift natively via stock STAGE3 (P+ZL_LIFTP/ZL_LSPD) so stock chitu runs
     * its exact Tilt Release + Hybrid Z-Lift + 2-stage Tilt Return + 0x7ad68 peel recorder
     * identically in both Normal (tmode=1) and Fast (tmode=0) modes. */
    if (ev == CPL_EV_ENTER && emode == -1 && zc_ok && zc_cfg.hybrid_on) {
        double z_zero = 0.0;
        if (zm_zero_mm(&z_zero)) {
            int bot = 0, tr = 0;
            double z_tgt = (double)HF(P + SG_PO_ZT), lift_dst = 0.0;
            struct lp_geom lg;
            unsigned la_fl = 0u;
            int suc_st = sgtilt_suction_protect_active() ? 2 : 0;
            double prev_pk = sgtilt_last_peel_peak_g();
            int cav_p = (sgla_window_for_layer(layer0, &la_fl, NULL) && (la_fl & 8u)) ? 1 : 0;
            int have_g = sgla_geom_for_layer(layer0, &lg) || sglayer_geom(&lg);
            float z_spd2 = HF(P + ZL_LSPD2);
            sgexpo_eff_layers(P, &bot, &tr);
            if (!(z_spd2 > 0.0f) &&
                sgzc_plan_hybrid_lift(&zc_cfg, layer0 < bot + tr, suc_st, cav_p,
                                      have_g ? lg.cm2 : 0.0, prev_pk,
                                      z_tgt, z_zero, SG_Z_MAX_MM, &lift_dst)) {
                if (lift_dst < z_zero)
                    lift_dst = z_zero;
                if (lift_dst > SG_Z_MAX_MM - 2.0)
                    lift_dst = SG_Z_MAX_MM - 2.0;
                HF(P + ZL_LIFTP) = (float)lift_dst;
                HF(P + ZL_LSPD) = (float)zc_cfg.v_fast_mms;
                __sync_synchronize();
                zc_st.hybrid_lifts++;
                cpl_st.s3_peels_done++;
            }
        }
    }
    cpl_st.s3_phase = (ev == CPL_EV_ENTER) ? CPL_S3_WAIT_CURE :
                      (ev == CPL_EV_EXIT || ev == CPL_EV_STOP) ? CPL_S3_IDLE : cpl_st.s3_phase;
    cpl_sync_busy();
    return orig(fsm, msg);
}

static void sgcpl_init(void)
{
    char path[160], buf[96];
    double v[5];
    if (cpl_inited)
        return;
    if (!in_chitu) {
        cpl_inited = 1;
        return;
    }
    if (!w_ok)
        return; /* wait_init() runs asynchronously on wait_thread; retry on next 4 Hz tick */
    cpl_inited = 1;
    sgzc_cfg_defaults(&zc_cfg);
    zc_cfg.max_settle_ms = 0u; /* STAGE2 40 Hz Dynamic Wait handles post-arrival settling (no double-wait) */
    sgzc_reset(&zc_st);
    if (access(CPL_DISABLE, F_OK) == 0)
        return;
    for (unsigned i = 0; i < sizeof cpl_sig_target / sizeof cpl_sig_target[0]; i++)
        if (HW(cpl_sig_target[i].a) != cpl_sig_target[i].w)
            return;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, CPL_FILE);
    if (read_small(path, buf, sizeof buf) > 0) {
        int n = parse_nums(buf, v, 2);
        if (n >= 1) cpl_on = (v[0] != 0.0);
#ifndef SG_RELEASE_BUILD
        if (n >= 2) cpl_dry_skip = (v[1] != 0.0);
#endif
    }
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
#ifndef SG_RELEASE_BUILD
    {
        char dry_path[160];
        snprintf(dry_path, sizeof dry_path, "%s/DRYRUN", sg_csvdir);
        cpl_dry_cached = (access(dry_path, F_OK) == 0);
    }
#endif
    P = HW(SG_PPTR);
    if (!P || (P & 3u)) {
        if (cpl_mp.kind != CPL_MP_NONE)
            cpl_h_on_layer_done(NULL, cpl_mp.layer0, 0);
        sgwait_cpl_finish(0u, raw_us() / 1000u);
        cpl_hooked_P = 0u;
        zc_s1_active = 0;
        zc_s1_wait_tilt = 0;
        zc_s1_aborted = 0;
        zc_s1_watch = 0;
        cpl_s1_obs = 0;
        cpl_s1_last_ms = 0u;
        cpl_s1_last_pk_g = 0.0;
        cpl_s1_prev_isl = 0.0;
        cpl_fsm_busy = 0;
        return;
    }
    if (cpl_on && cpl_hooked_P != P) {
        /* Attach only at the start of a fresh print (never mid-layer) to avoid double-exposing an active layer */
        if (HB(P + SG_PO_STATE) == 0 && HB(P + SG_PO_FLAG) == 0 &&
            HB(P + SG_PO_S3_SUB) == 0 && HI(P + SG_PO_LAYER) == 0 &&
            HW(P + SG_FSM_S1_OFF) == SG_FSM_S1_FN &&
            HW(P + SG_FSM_S2_OFF) == SG_FSM_S2_FN &&
            HW(P + SG_FSM_S3_OFF) == SG_FSM_S3_FN) {
            sgcpl_reset(&cpl_st);
            sgzc_reset(&zc_st);
            cpl_mp.kind = CPL_MP_NONE;
            cpl_uv_duty0 = 0;
            cpl_fsm_busy = 0;
            cpl_hooked_P = P;
            __sync_synchronize();
            if (HW(P + SG_FSM_PROBE_OFF) == SG_FSM_PROBE_FN)
                HW(P + SG_FSM_PROBE_OFF) = (uint32_t)(uintptr_t)cpl_probe_hook;
            if (HW(P + SG_FSM_LEVEL_OFF) == SG_FSM_LEVEL_FN)
                HW(P + SG_FSM_LEVEL_OFF) = (uint32_t)(uintptr_t)cpl_level_hook;
            if (zc_ok)
                HW(P + SG_FSM_S1_OFF) = (uint32_t)(uintptr_t)cpl_stage1_hook;
            HW(P + SG_FSM_S2_OFF) = (uint32_t)(uintptr_t)cpl_stage2_hook;
            HW(P + SG_FSM_S3_OFF) = (uint32_t)(uintptr_t)cpl_stage3_hook;
            __sync_synchronize();
        }
    } else if (!cpl_on && cpl_hooked_P == P && !cpl_fsm_busy) {
        if (HW(P + SG_FSM_PROBE_OFF) == (uint32_t)(uintptr_t)cpl_probe_hook)
            HW(P + SG_FSM_PROBE_OFF) = SG_FSM_PROBE_FN;
        if (HW(P + SG_FSM_LEVEL_OFF) == (uint32_t)(uintptr_t)cpl_level_hook)
            HW(P + SG_FSM_LEVEL_OFF) = SG_FSM_LEVEL_FN;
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
    return cpl_ok && cpl_hooked_P != 0u;
}

static int sgcpl_z_motion_active(void)
{
    return sgcpl_is_active() && (zc_s1_active || cpl_st.s3_phase == CPL_S3_LIFT);
}

static void sgcpl_last_s1_stats(uint32_t *s1_ms, double *s1_pk_g, uint32_t *w_ms)
{
    int act = sgcpl_is_active();
    if (s1_ms)  *s1_ms  = act ? cpl_s1_last_ms : 0u;
    if (s1_pk_g) *s1_pk_g = act ? cpl_s1_last_pk_g : 0.0;
    if (w_ms)   *w_ms   = act ? cpl_st.last_wait_ms : 0u;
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
    } else if (strncmp(c, "dryskip ", 8) == 0) {
#ifdef SG_RELEASE_BUILD
        snprintf(res, len, "error: dryskip not available in release build");
#else
        cpl_dry_skip = (c[8] == '1') ? 1 : 0;
        cpl_save();
        snprintf(res, len, "cpl dryskip=%d (active only with DRYRUN)", cpl_dry_skip);
#endif
    } else if (strncmp(c, "status", 6) == 0) {
        snprintf(res, len, "cpl on=%d hook=%d ph=%d s3=%d mp=%d dsk=%d done=%u pass=%u peel=%u fb=%u ab=%u err=%d",
                 cpl_on, cpl_hooked_P != 0u, (int)cpl_st.s2_phase, (int)cpl_st.s3_phase,
                 (int)cpl_mp.kind, cpl_dry_skip,
                 (unsigned)cpl_st.layers_done, (unsigned)cpl_st.passes_done, (unsigned)cpl_st.s3_peels_done,
                 (unsigned)cpl_st.fallbacks, (unsigned)cpl_st.aborts, cpl_st.last_err);
    } else {
        snprintf(res, len, "error: usage cpl on|off|status|dryskip 0|1");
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
        snprintf(res, len, "zctrl sq=%d hyb=%d fcap=%.0f cush=%.2f hlift=%.1f done=%u skip=%u rbrk=%u hyb_n=%u stops=%u ab=%u",
                 zc_cfg.squish_on, zc_cfg.hybrid_on, zc_cfg.f_cap_g, zc_cfg.cushion_mm, zc_cfg.hybrid_lift_mm,
                 (unsigned)zc_st.layers_squished, (unsigned)zc_st.layers_skipped, (unsigned)zc_st.reactive_brakes,
                 (unsigned)zc_st.hybrid_lifts, (unsigned)zc_st.stops_n, (unsigned)zc_st.aborts);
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
    double tdeg = 0.0;
    if (!cpl_ok)
        return snprintf(buf, len, ",\"cpl\":null");
    (void)zc_tilt_deg(&tdeg);
    return snprintf(buf, len,
                    ",\"cpl\":{\"on\":%d,\"hook\":%d,\"ph\":%d,\"s3\":%d,\"mp\":%d,\"l\":%d,\"tdeg\":%.1f,\"w_ms\":%u,\"s1_ms\":%u,\"s1_pk\":%.1f,"
                    "\"done\":%u,\"pass\":%u,\"peel\":%u,\"fb\":%u,\"ab\":%u,\"err\":%d,"
                    "\"zc\":{\"ok\":%d,\"sq\":%d,\"hyb\":%d,\"fcap\":%.0f,\"cush\":%.2f,"
                    "\"hlift\":%.1f,\"ph\":%d,\"done\":%u,\"skip\":%u,\"rbrk\":%u,\"hyb_n\":%u,\"stops\":%u,\"ab\":%u}}",
                    cpl_on, sgcpl_is_active(), (int)cpl_st.s2_phase, (int)cpl_st.s3_phase,
                    (int)cpl_mp.kind, cpl_st.layer0, tdeg, (unsigned)cpl_st.last_wait_ms,
                    (unsigned)cpl_s1_last_ms, cpl_s1_last_pk_g,
                    (unsigned)cpl_st.layers_done, (unsigned)cpl_st.passes_done,
                    (unsigned)cpl_st.s3_peels_done,
                    (unsigned)cpl_st.fallbacks, (unsigned)cpl_st.aborts, cpl_st.last_err,
                    zc_ok, zc_cfg.squish_on, zc_cfg.hybrid_on, zc_cfg.f_cap_g, zc_cfg.cushion_mm,
                    zc_cfg.hybrid_lift_mm, (int)zc_st.phase, (unsigned)zc_st.layers_squished,
                    (unsigned)zc_st.layers_skipped, (unsigned)zc_st.reactive_brakes,
                    (unsigned)zc_st.hybrid_lifts, (unsigned)zc_st.stops_n, (unsigned)zc_st.aborts);
}

#else /* !SG_HAS_CPL */

static void sgcpl_tick(void) {}
static int sgcpl_is_active(void) { return 0; }
static int sgcpl_z_motion_active(void) { return 0; }
static void sgcpl_last_s1_stats(uint32_t *s1_ms, double *s1_pk_g, uint32_t *w_ms)
{
    if (s1_ms) *s1_ms = 0u;
    if (s1_pk_g) *s1_pk_g = 0.0;
    if (w_ms) *w_ms = 0u;
}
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
