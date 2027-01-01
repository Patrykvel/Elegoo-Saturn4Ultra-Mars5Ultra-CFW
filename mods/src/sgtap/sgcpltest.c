/*
 * sgcpltest.c - Host ASan/UBSan unit tests for sgcpl_fsm.h (Custom Print Loop FSM).
 * Compile & run:
 *   gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgcpltest mods/src/sgtap/sgcpltest.c && /tmp/sgcpltest
 */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "sgcpl_fsm.h"

typedef struct {
    uint64_t now;
    int      wait_ok;
    int      heat_ok;
    double   uv_temp;
    int      fail_stream_pass;
    uint64_t stream_cost_ms;
    sgcpl_plan_t plan;
    sgcpl_plan_t refresh_plan;
    int      use_refresh_plan;
    int      n_plan_calls;
    /* Recorded HAL calls */
    int      n_stream;
    int      stream_idx[16];
    int      n_commit;
    int      n_uv_on;
    uint8_t  last_pwm;
    int      n_uv_off;
    int      uv_live;
    int      last_fan;
    int      last_expo_flag;
    int      n_flags;
    uint64_t xstart_log[16];
    int      uv_on_pass_idx[16];
    sgcpl_state_t *st_ref;
    int      s3_delegate_rc;
    int      n_pass_done;
    uint32_t pass_done_ms[16];
    int      n_layer_done;
    int      last_layer_ok;
    /* STAGE3 mock state */
    sgcpl_s3_plan_t s3_plan;
    int      tilt_idle_val;
    int      z_idle_val;
    int      n_tilt_move;
    double   last_tilt_deg, last_tilt_spd;
    int      n_tilt_ret;
    double   last_ret_deg, last_ret_spd;
    int      n_z_move;
    double   last_z_dst, last_z_spd;
    int      seq_log[8]; /* 1=tilt_move, 2=z_move, 3=tilt_return */
    int      seq_n;
} mock_hal_t;

static uint64_t m_now(void *c) { return ((mock_hal_t *)c)->now; }
static int m_wait(void *c, uint64_t el, uint32_t mn, uint32_t mx)
{
    mock_hal_t *m = (mock_hal_t *)c;
    if (m->wait_ok) return el >= mn;
    return el >= mx;
}
static int m_heat(void *c) { return ((mock_hal_t *)c)->heat_ok; }
static int m_plan(void *c, int layer0, sgcpl_plan_t *out)
{
    mock_hal_t *m = (mock_hal_t *)c;
    (void)layer0;
    m->n_plan_calls++;
    if (m->use_refresh_plan && m->n_plan_calls >= 2) {
        *out = m->refresh_plan;
        return m->refresh_plan.valid ? 0 : -1;
    }
    *out = m->plan;
    return m->plan.valid ? 0 : -1;
}
static int m_stream(void *c, int layer0, int pass_idx)
{
    mock_hal_t *m = (mock_hal_t *)c;
    (void)layer0;
    if (m->n_stream < 16) m->stream_idx[m->n_stream] = pass_idx;
    m->n_stream++;
    m->now += m->stream_cost_ms;
    return (m->fail_stream_pass == pass_idx) ? -1 : 0;
}
static void m_commit(void *c) { ((mock_hal_t *)c)->n_commit++; }
static void m_fan(void *c, int mode) { ((mock_hal_t *)c)->last_fan = mode; }
static void m_uv_on(void *c, uint8_t pwm)
{
    mock_hal_t *m = (mock_hal_t *)c;
    assert(m->uv_live == 0); /* never double-enable without off */
    if (m->st_ref && m->n_uv_on < 16)
        m->uv_on_pass_idx[m->n_uv_on] = m->st_ref->pass_idx;
    m->n_uv_on++;
    m->last_pwm = pwm;
    m->uv_live = 1;
}
static void m_uv_off(void *c)
{
    mock_hal_t *m = (mock_hal_t *)c;
    m->n_uv_off++;
    m->uv_live = 0;
}
static void m_flags(void *c, int ws, int ef, uint64_t xs)
{
    mock_hal_t *m = (mock_hal_t *)c;
    (void)ws;
    if (m->n_flags < 16)
        m->xstart_log[m->n_flags] = xs;
    m->n_flags++;
    m->last_expo_flag = ef;
}
static double m_temp(void *c) { return ((mock_hal_t *)c)->uv_temp; }
static void m_pass_done(void *c, int layer0, int pass_idx, uint32_t actual_ms)
{
    mock_hal_t *m = (mock_hal_t *)c;
    (void)layer0;
    (void)pass_idx;
    if (m->n_pass_done < 16) m->pass_done_ms[m->n_pass_done] = actual_ms;
    m->n_pass_done++;
}
static void m_layer_done(void *c, int layer0, int ok)
{
    mock_hal_t *m = (mock_hal_t *)c;
    (void)layer0;
    m->n_layer_done++;
    m->last_layer_ok = ok;
}

static int m_plan_s3(void *c, int layer0, sgcpl_s3_plan_t *out)
{
    mock_hal_t *m = (mock_hal_t *)c;
    (void)layer0;
    if (m->s3_delegate_rc > 0)
        return m->s3_delegate_rc;
    *out = m->s3_plan;
    return m->s3_plan.valid ? 0 : -1;
}
static void m_tilt_move(void *c, double deg, double spd)
{
    mock_hal_t *m = (mock_hal_t *)c;
    m->n_tilt_move++;
    m->last_tilt_deg = deg;
    m->last_tilt_spd = spd;
    m->tilt_idle_val = 0;
    if (m->seq_n < 8) m->seq_log[m->seq_n++] = 1;
}
static void m_tilt_ret(void *c, double deg, double spd)
{
    mock_hal_t *m = (mock_hal_t *)c;
    m->n_tilt_ret++;
    m->last_ret_deg = deg;
    m->last_ret_spd = spd;
    m->tilt_idle_val = 0;
    if (m->seq_n < 8) m->seq_log[m->seq_n++] = 3;
}
static int m_tilt_idle(void *c) { return ((mock_hal_t *)c)->tilt_idle_val; }
static void m_z_move(void *c, double dst, double spd)
{
    mock_hal_t *m = (mock_hal_t *)c;
    m->n_z_move++;
    m->last_z_dst = dst;
    m->last_z_spd = spd;
    m->z_idle_val = 0;
    if (m->seq_n < 8) m->seq_log[m->seq_n++] = 2;
}
static int m_z_idle(void *c) { return ((mock_hal_t *)c)->z_idle_val; }

static const sgcpl_hal_t MOCK_HAL = {
    m_now, m_wait, m_heat, m_plan, m_stream, m_commit, m_fan, m_uv_on, m_uv_off, m_flags, m_temp,
    m_pass_done, m_layer_done,
    m_plan_s3, m_tilt_move, m_tilt_ret, m_tilt_idle, m_z_move, m_z_idle
};

static void init_mock(mock_hal_t *m)
{
    memset(m, 0, sizeof *m);
    m->now = 1000u;
    m->wait_ok = 1;
    m->heat_ok = 1;
    m->uv_temp = 35.0;
    m->fail_stream_pass = -1;
}

static void test_single_pass_happy_path(void)
{
    sgcpl_state_t st;
    mock_hal_t m;
    sgcpl_reset(&st);
    init_mock(&m);
    m.plan.valid = 1;
    m.plan.n_pass = 1;
    m.plan.min_wait_ms = 500u;
    m.plan.max_wait_ms = 2000u;
    m.plan.pass[0].dur_ms = 2500u;
    m.plan.pass[0].pwm = 255u;
    m.plan.pass[0].need_stream = 0;

    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 5, -1, 1000u) == CPL_ACT_DELEGATE);
    /* Wait 300ms < min 500ms */
    m.now = 1300u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 5, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 0);
    /* Heater gate holds UV even after wait elapsed */
    m.now = 1600u;
    m.heat_ok = 0;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 5, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 0);
    /* Heater clears -> pass 0 starts */
    m.heat_ok = 1;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 5, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1 && m.n_commit == 1 && m.last_fan == 2 && m.last_pwm == 255u);
    /* Mid exposure */
    m.now = 3000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 5, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1);
    /* Exposure done at 1600 + 2500 = 4100ms */
    m.now = 4100u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 5, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && m.n_uv_off == 1 && m.last_fan == 1 && st.layers_done == 1 && st.passes_done == 1);
    printf("  [ok] single-pass wait + heater gate + UV + stock handoff\n");
}

static void test_multi_pass_lumen_and_efc(void)
{
    sgcpl_state_t st;
    mock_hal_t m;
    sgcpl_reset(&st);
    init_mock(&m);
    m.st_ref = &st;
    m.plan.valid = 1;
    m.plan.n_pass = 3;
    m.plan.min_wait_ms = 0u;
    m.plan.max_wait_ms = 0u;
    m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 0u, 200u, 1u };
    m.plan.pass[1] = (sgcpl_pass_t){ 1500u, 0u, 220u, 1u };
    m.plan.pass[2] = (sgcpl_pass_t){ 2000u, 0u, 255u, 1u };

    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 10, -1, 1000u) == CPL_ACT_DELEGATE);
    /* Pass 0 starts immediately */
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1 && m.last_pwm == 200u && m.n_stream == 1 && m.stream_idx[0] == 0);
    /* Pass 0 ends -> UV off (E_FLAG stays 1 across passes) -> Pass 1 streams & turns UV on */
    m.now = 2000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1 && m.last_expo_flag == 1 && m.last_pwm == 220u && m.n_uv_off == 1 && m.n_stream == 2 && m.stream_idx[1] == 1);
    /* Pass 1 ends -> Pass 2 */
    m.now = 3500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1 && m.last_expo_flag == 1 && m.last_pwm == 255u && m.n_uv_off == 2 && m.n_stream == 3 && m.stream_idx[2] == 2);
    /* Pass 2 ends -> handoff (E_FLAG stays 1 for stock end-of-exposure accounting) */
    m.now = 5500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && m.last_expo_flag == 1 && m.n_uv_off == 3 && m.n_commit == 0 && st.passes_done == 3 && st.layers_done == 1);
    /* Regression checks: pass_idx updated BEFORE uv_on; xstart_ms set ONLY on pass 0; no duplicate lcd_commit after stream_pass */
    assert(m.n_uv_on == 3 && m.uv_on_pass_idx[0] == 0 && m.uv_on_pass_idx[1] == 1 && m.uv_on_pass_idx[2] == 2);
    assert(m.n_flags == 3 && m.xstart_log[0] == 1000u && m.xstart_log[1] == 0u && m.xstart_log[2] == 0u);
    printf("  [ok] 3-pass MULTI_SECTOR/EFC (UV off between swaps, exact per-pass PWM/ms)\n");
}

static void test_pause_stop_overheat_stream_fail_and_emode(void)
{
    sgcpl_state_t st;
    mock_hal_t m;

    /* 1. STOP mid-exposure cuts UV immediately */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 5000u, 0u, 255u, 0u };
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 1, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 1, -1, 1000u);
    assert(m.uv_live == 1);
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_STOP, 1, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(m.uv_live == 0 && m.last_expo_flag == 0 && m.n_uv_off == 1 && st.last_err == 4 && m.n_layer_done == 1 && m.last_layer_ok == 0);

    /* 2. PAUSE delegates to stock without breaking exposure */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 2000u, 0u, 255u, 0u };
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 2, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 2, -1, 1000u);
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_PAUSE, 2, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(st.pause_req == 1 && m.uv_live == 1);
    m.now = 3000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 2, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && m.n_layer_done == 1 && m.last_layer_ok == 1);

    /* 3. Overheat >= 65 C cuts UV immediately */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 5000u, 0u, 255u, 0u };
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 3, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 3, -1, 1000u);
    m.uv_temp = 66.5;
    m.now = 1500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 3, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && m.last_expo_flag == 0 && st.last_err == 3 && st.aborts == 1 && m.n_layer_done == 1 && m.last_layer_ok == 0);

    /* 4. SPI stream failure on pass 1 cuts UV safely */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 2;
    m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 0u, 255u, 1u };
    m.plan.pass[1] = (sgcpl_pass_t){ 1000u, 0u, 255u, 1u };
    m.fail_stream_pass = 1;
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 4, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 4, -1, 1000u);
    m.now = 2000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 4, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && m.last_expo_flag == 0 && st.last_err == 2 && st.aborts == 1 && m.n_layer_done == 1 && m.last_layer_ok == 0);

    /* 5. Stock calibration mode (emode != -1) delegates immediately */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 0u, 255u, 0u };
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 5, 1, 1000u) == CPL_ACT_DELEGATE);
    assert(m.n_uv_on == 0 && st.fallbacks == 1);

    printf("  [ok] STOP, PAUSE, overheat (>=65C), stream fail, stock emode fallback\n");
}

static void test_antiwarp_dwell_and_stream_cost(void)
{
    sgcpl_state_t st;
    mock_hal_t m;
    sgcpl_reset(&st);
    init_mock(&m);
    m.stream_cost_ms = 300u; /* simulate 300 ms SPI swap time */
    m.plan.valid = 1;
    m.plan.n_pass = 3;
    m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 500u, 255u, 0u }; /* pass 0 pre-swapped */
    m.plan.pass[1] = (sgcpl_pass_t){ 1000u, 500u, 255u, 1u };
    m.plan.pass[2] = (sgcpl_pass_t){ 1000u,   0u, 255u, 1u };

    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 12, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s2_phase == CPL_S2_EXPO && m.uv_live == 1 && m.n_stream == 0);

    /* Pass 0 ends at 2000 -> enters CPL_S2_DWELL (UV off, E_FLAG stays 1) */
    m.now = 2000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s2_phase == CPL_S2_DWELL && m.uv_live == 0 && m.last_expo_flag == 1 && m.n_pass_done == 1 && m.pass_done_ms[0] == 1000u);

    /* Mid-dwell (2300 < 2500): stays dark */
    m.now = 2300u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s2_phase == CPL_S2_DWELL && m.uv_live == 0 && m.n_stream == 0);

    /* Dwell finishes at 2500 -> streams pass 1 (+300ms -> t_on = 2800) -> UV on */
    m.now = 2500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s2_phase == CPL_S2_EXPO && m.uv_live == 1 && m.n_stream == 1 && m.stream_idx[0] == 1);
    assert(m.now == 2800u && st.pass_t0_ms == 2800u);

    /* At 3500 (700ms after t_on=2800): still exposing! (not cut short by 300ms SPI cost) */
    m.now = 3500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1);

    /* Pass 1 ends at 3800 -> enters CPL_S2_DWELL */
    m.now = 3800u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s2_phase == CPL_S2_DWELL && m.uv_live == 0 && m.n_pass_done == 2 && m.pass_done_ms[1] == 1000u);

    /* Dwell finishes at 4300 -> streams pass 2 (+300ms -> t_on = 4600) */
    m.now = 4300u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s2_phase == CPL_S2_EXPO && m.uv_live == 1 && m.n_stream == 2 && m.stream_idx[1] == 2);

    /* Pass 2 ends at 5600 -> handoff */
    m.now = 5600u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 12, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && m.n_pass_done == 3 && m.n_layer_done == 1 && m.last_layer_ok == 1);

    /* STOP during dwell calls on_layer_done(ok=0) */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 2;
    m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 500u, 255u, 0u };
    m.plan.pass[1] = (sgcpl_pass_t){ 1000u,   0u, 255u, 1u };
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 13, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 13, -1, 1000u);
    m.now = 2000u;
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 13, -1, 1000u);
    assert(st.s2_phase == CPL_S2_DWELL);
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_STOP, 13, -1, 2000u) == CPL_ACT_DELEGATE);
    assert(m.uv_live == 0 && m.n_layer_done == 1 && m.last_layer_ok == 0);
    printf("  [ok] Anti-Warp 3-pass dwell + SPI stream cost compensation + STOP during dwell\n");
}

static void test_plan_refresh_after_wait(void)
{
    sgcpl_state_t st;
    mock_hal_t m;
    sgcpl_reset(&st);
    init_mock(&m);
    /* Initial plan during WAIT is 1-pass stock (EFC pre-swap still in flight) */
    m.plan.valid = 1;
    m.plan.n_pass = 1;
    m.plan.min_wait_ms = 400u;
    m.plan.max_wait_ms = 1000u;
    m.plan.pass[0] = (sgcpl_pass_t){ 3000u, 0u, 255u, 0u };
    /* Refreshed plan after WAIT completes is 2-stage EFC */
    m.use_refresh_plan = 1;
    m.refresh_plan.valid = 1;
    m.refresh_plan.n_pass = 2;
    m.refresh_plan.pass[0] = (sgcpl_pass_t){ 2200u, 0u, 255u, 0u };
    m.refresh_plan.pass[1] = (sgcpl_pass_t){  800u, 0u, 255u, 1u };

    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 0, -1, 1000u) == CPL_ACT_DELEGATE);
    /* During WAIT (el=200 < 400): only initial plan called */
    m.now = 1200u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 0, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_plan_calls == 1 && st.s2_phase == CPL_S2_WAIT && m.uv_live == 0);
    /* Wait clears at 1500 -> refreshes plan -> gets 2-stage EFC -> runs pass 0 (2200ms) */
    m.now = 1500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 0, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_plan_calls == 2 && st.s2_phase == CPL_S2_EXPO && st.plan.n_pass == 2 && st.last_wait_ms == 500u && m.uv_live == 1);
    /* Pass 0 ends at 3700 -> streams pass 1 (800ms) */
    m.now = 3700u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 0, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_stream == 1 && m.stream_idx[0] == 1 && m.uv_live == 1);
    /* Pass 1 ends at 4500 -> handoff */
    m.now = 4500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 0, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.n_pass_done == 2 && m.pass_done_ms[0] == 2200u && m.pass_done_ms[1] == 800u && m.n_layer_done == 1 && m.last_layer_ok == 1);
    printf("  [ok] plan refresh on WAIT -> EXPO transition (1-pass -> EFC 2-stage)\n");
}

static void test_stage3_direct_tilt_and_hybrid_z(void)
{
    sgcpl_state_t st;
    mock_hal_t m;

    /* 1. Parallel mode (standard Tilt + Z simultaneous) */
    sgcpl_reset(&st); init_mock(&m);
    m.tilt_idle_val = 1; m.z_idle_val = 1;
    m.s3_plan = (sgcpl_s3_plan_t){ 1, 200u, 150u, 140.0, 48.0, 60.0, 5.0, 3.0, 0, 0, 0 };
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 7, -1, 1000u) == CPL_ACT_DELEGATE);
    /* Wait After Cure (100 < 200) */
    m.now = 1100u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 7, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_tilt_move == 0 && m.n_z_move == 0 && st.s3_phase == CPL_S3_WAIT_CURE);
    /* Wait After Cure elapsed -> both tilt and Z launch simultaneously */
    m.now = 1200u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 7, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_tilt_move == 1 && m.n_z_move == 1 && m.last_tilt_deg == 140.0 && m.last_tilt_spd == 48.0);
    assert(st.s3_phase == CPL_S3_PEEL);
    /* Tilt still moving */
    m.now = 2000u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 7, -1, 1000u) == CPL_ACT_HANDLED);
    /* Tilt finishes -> moves to CPL_S3_LIFT (waits for Z) */
    m.tilt_idle_val = 1;
    m.now = 2500u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 7, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s3_phase == CPL_S3_LIFT && m.n_z_move == 1);
    /* Z finishes -> enters CPL_S3_WAIT_LIFT */
    m.z_idle_val = 1;
    m.now = 2700u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 7, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s3_phase == CPL_S3_WAIT_LIFT);
    /* Wait After Lift elapsed (2850 >= 2700 + 150) -> handoff to stock end-of-layer */
    m.now = 2850u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 7, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(st.s3_peels_done == 1 && st.s3_phase == CPL_S3_DONE);

    /* 2. Sequential Hybrid Z-Lift in Normal mode (Tilt Release -> Z-Lift -> Tilt Return -> Handoff) */
    sgcpl_reset(&st); init_mock(&m);
    m.tilt_idle_val = 1; m.z_idle_val = 1;
    m.s3_plan = (sgcpl_s3_plan_t){ 1, 0u, 0u, 140.0, 24.0, 64.0, 8.5, 4.0, 1, 1, 1 };
    sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 8, -1, 1000u);
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 8, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_tilt_move == 1 && m.n_z_move == 0 && m.n_tilt_ret == 0 && st.s3_phase == CPL_S3_PEEL);
    /* Tilt finishes -> Z launches now! */
    m.tilt_idle_val = 1;
    m.now = 3000u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 8, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_z_move == 1 && m.last_z_dst == 8.5 && m.last_z_spd == 4.0 && st.s3_phase == CPL_S3_LIFT);
    /* Z finishes -> Normal mode launches Tilt Return (140 -> 0 deg)! */
    m.z_idle_val = 1;
    m.now = 3500u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 8, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.n_tilt_ret == 1 && m.last_ret_deg == 140.0 && m.last_ret_spd == 64.0 && st.s3_phase == CPL_S3_RETURN);
    assert(m.seq_n == 3 && m.seq_log[0] == 1 && m.seq_log[1] == 2 && m.seq_log[2] == 3);
    /* Tilt Return finishes -> Wait After Lift (0ms) -> handoff */
    m.tilt_idle_val = 1;
    m.now = 5500u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 8, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s3_phase == CPL_S3_WAIT_LIFT);
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 8, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(st.s3_peels_done == 1);

    /* 3. Watchdog timeout in CPL_S3_PEEL (30000 ms) */
    sgcpl_reset(&st); init_mock(&m);
    m.tilt_idle_val = 1; m.z_idle_val = 1;
    m.s3_plan = (sgcpl_s3_plan_t){ 1, 0u, 0u, 140.0, 24.0, 60.0, 5.0, 3.0, 0, 0, 0 };
    sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 9, -1, 1000u);
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 9, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s3_phase == CPL_S3_PEEL);
    m.now = 1000u + CPL_S3_MOVE_TIMEOUT_MS - 1u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 9, -1, 1000u) == CPL_ACT_HANDLED);
    m.now = 1000u + CPL_S3_MOVE_TIMEOUT_MS;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 9, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(st.last_err == 5 && st.aborts == 1 && st.s3_phase == CPL_S3_DONE);

    /* 4. Watchdog timeout in CPL_S3_LIFT (30000 ms) */
    sgcpl_reset(&st); init_mock(&m);
    m.tilt_idle_val = 1; m.z_idle_val = 1;
    m.s3_plan = (sgcpl_s3_plan_t){ 1, 0u, 0u, 140.0, 24.0, 60.0, 8.5, 4.0, 1, 0, 1 };
    sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 10, -1, 1000u);
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    m.tilt_idle_val = 1;
    m.now = 2000u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    assert(st.s3_phase == CPL_S3_LIFT);
    m.now = 2000u + CPL_S3_MOVE_TIMEOUT_MS - 1u;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    m.now = 2000u + CPL_S3_MOVE_TIMEOUT_MS;
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(st.last_err == 5 && st.aborts == 1 && st.s3_phase == CPL_S3_DONE);

    /* 5. Clean STAGE3 delegation (plan_stage3 returns 1) keeps fallbacks == 0 */
    sgcpl_reset(&st); init_mock(&m);
    m.s3_delegate_rc = 1;
    sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 11, -1, 1000u);
    assert(sgcpl_on_stage3(&st, &MOCK_HAL, &m, CPL_EV_TICK, 11, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(st.fallbacks == 0 && st.s3_phase == CPL_S3_DONE && m.n_tilt_move == 0 && m.n_z_move == 0);

    printf("  [ok] STAGE3 direct Tilt Peel + parallel/sequential Hybrid Z-Lift + watchdog + clean delegate + stock handoff\n");
}

int main(void)
{
    printf("sgcpltest:\n");
    test_single_pass_happy_path();
    test_multi_pass_lumen_and_efc();
    test_pause_stop_overheat_stream_fail_and_emode();
    test_antiwarp_dwell_and_stream_cost();
    test_plan_refresh_after_wait();
    test_stage3_direct_tilt_and_hybrid_z();
    printf("ALL OK\n");
    return 0;
}
