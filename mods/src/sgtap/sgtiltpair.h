#ifndef SG_TILT_PAIR_H
#define SG_TILT_PAIR_H
#include <stdint.h>

/* chitu can interrupt a two-stage return with a new return-to-zero
 * measured from the ORIGINAL position. Only rebase an exact replay of
 * the whole stroke, never a normal remainder or a direction change.
 * Driver coordinates can have an arbitrary offset from the app's zero. */
static inline int32_t sg_tilt_pair_target(int32_t x0, int32_t t1, int32_t step,
                                          int32_t stroke)
{
    if (stroke > 0 && step == -stroke && t1 < x0 && (int64_t)x0 - t1 <= stroke)
        return x0 + step;
    return t1 + step;
}

static inline int sg_tilt_sw_release(int32_t step, double rel1_ds, double rel2_ds,
                                     double rel_ang_deg, double deg_per_step,
                                     uint32_t *out_start_speed,
                                     uint32_t *out_sw_v2, int32_t *out_sw_steps)
{
    if (out_sw_v2) *out_sw_v2 = 0;
    if (out_sw_steps) *out_sw_steps = 0;
    if (step <= 200 || rel_ang_deg < 10.0 || rel_ang_deg > 120.0 ||
        rel1_ds < 10.0 || rel2_ds < 10.0 || deg_per_step <= 0.0)
        return 0;
    if (out_start_speed)
        *out_start_speed = (uint32_t)(rel1_ds / deg_per_step + 0.5);
    int32_t sw_steps = (int32_t)(rel_ang_deg / deg_per_step + 0.5);
    if (sw_steps > 0 && sw_steps < step &&
        (rel2_ds - rel1_ds > 0.5 || rel1_ds - rel2_ds > 0.5)) {
        if (out_sw_v2)
            *out_sw_v2 = (uint32_t)(rel2_ds / deg_per_step + 0.5);
        if (out_sw_steps)
            *out_sw_steps = sw_steps;
    }
    return 1;
}

static inline int sg_tilt_sw_return(int32_t step, uint32_t stock_speed,
                                    double ret1_ds, double ret_ang_deg,
                                    double eff_t2_ds, double fallback_ang_deg,
                                    double deg_per_step,
                                    uint32_t *out_start_speed,
                                    uint32_t *out_sw_v2, int32_t *out_sw_soft)
{
    if (out_start_speed) *out_start_speed = stock_speed;
    if (out_sw_v2) *out_sw_v2 = 0;
    if (out_sw_soft) *out_sw_soft = 0;
    if (step >= 0 || deg_per_step <= 0.0)
        return 0;
    if (ret_ang_deg >= 10.0 && ret_ang_deg <= 120.0 && ret1_ds >= 10.0 && eff_t2_ds >= 10.0) {
        int32_t soft = (int32_t)(ret_ang_deg / deg_per_step + 0.5);
        uint32_t v2 = (uint32_t)(eff_t2_ds / deg_per_step + 0.5);
        if (-(int64_t)step > (int64_t)soft + 500) {
            if (out_start_speed)
                *out_start_speed = (uint32_t)(ret1_ds / deg_per_step + 0.5);
            if (ret1_ds - eff_t2_ds > 0.5 || eff_t2_ds - ret1_ds > 0.5) {
                if (out_sw_v2) *out_sw_v2 = v2;
                if (out_sw_soft) *out_sw_soft = soft;
                return 1;
            }
            return 0;
        }
        if (out_start_speed) *out_start_speed = v2;
        return 0;
    }
    if (ret_ang_deg < 10.0) {
        double spd_ds = (double)stock_speed * deg_per_step;
        if (eff_t2_ds >= 10.0 && eff_t2_ds + 0.5 < spd_ds) {
            double ang = (fallback_ang_deg >= 10.0 && fallback_ang_deg <= 60.0) ? fallback_ang_deg : 28.0;
            int32_t soft = (int32_t)(ang / deg_per_step + 0.5);
            uint32_t v2 = (uint32_t)(eff_t2_ds / deg_per_step + 0.5);
            if (-(int64_t)step > (int64_t)soft + 500) {
                if (out_start_speed) *out_start_speed = stock_speed;
                if (out_sw_v2) *out_sw_v2 = v2;
                if (out_sw_soft) *out_sw_soft = soft;
                return 1;
            }
            if (out_start_speed) *out_start_speed = v2;
            return 0;
        }
    }
    return 0;
}

static inline int sg_tilt_seq_s2_match(int wait, int32_t step, int sp_armed,
                                       int sp_await_s2, int pair_any,
                                       int32_t s1_steps, double tot)
{
    int64_t total = (int64_t)s1_steps + (int64_t)step;
    return !wait && step > 0 && sp_armed && sp_await_s2 && pair_any &&
           s1_steps > 200 && tot >= 5000.0 &&
           (double)total >= 0.85 * tot && (double)total <= 1.10 * tot;
}
#endif
