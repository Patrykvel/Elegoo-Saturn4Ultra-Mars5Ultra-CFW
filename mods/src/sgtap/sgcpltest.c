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
    sgcpl_plan_t plan;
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
    *out = m->plan;
    return m->plan.valid ? 0 : -1;
}
static int m_stream(void *c, int layer0, int pass_idx)
{
    mock_hal_t *m = (mock_hal_t *)c;
    (void)layer0;
    if (m->n_stream < 16) m->stream_idx[m->n_stream] = pass_idx;
    m->n_stream++;
    return (m->fail_stream_pass == pass_idx) ? -1 : 0;
}
static void m_commit(void *c) { ((mock_hal_t *)c)->n_commit++; }
static void m_fan(void *c, int mode) { ((mock_hal_t *)c)->last_fan = mode; }
static void m_uv_on(void *c, uint8_t pwm)
{
    mock_hal_t *m = (mock_hal_t *)c;
    assert(m->uv_live == 0); /* never double-enable without off */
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
    (void)ws; (void)xs;
    ((mock_hal_t *)c)->last_expo_flag = ef;
}
static double m_temp(void *c) { return ((mock_hal_t *)c)->uv_temp; }

static const sgcpl_hal_t MOCK_HAL = {
    m_now, m_wait, m_heat, m_plan, m_stream, m_commit, m_fan, m_uv_on, m_uv_off, m_flags, m_temp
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
    m.plan.valid = 1;
    m.plan.n_pass = 3;
    m.plan.min_wait_ms = 0u;
    m.plan.max_wait_ms = 0u;
    m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 200u, 1u };
    m.plan.pass[1] = (sgcpl_pass_t){ 1500u, 220u, 1u };
    m.plan.pass[2] = (sgcpl_pass_t){ 2000u, 255u, 1u };

    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 10, -1, 1000u) == CPL_ACT_DELEGATE);
    /* Pass 0 starts immediately */
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1 && m.last_pwm == 200u && m.n_stream == 1 && m.stream_idx[0] == 0);
    /* Pass 0 ends -> UV off -> Pass 1 streams & turns UV on */
    m.now = 2000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1 && m.last_pwm == 220u && m.n_uv_off == 1 && m.n_stream == 2 && m.stream_idx[1] == 1);
    /* Pass 1 ends -> Pass 2 */
    m.now = 3500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDLED);
    assert(m.uv_live == 1 && m.last_pwm == 255u && m.n_uv_off == 2 && m.n_stream == 3 && m.stream_idx[2] == 2);
    /* Pass 2 ends -> handoff */
    m.now = 5500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 10, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && m.n_uv_off == 3 && m.n_commit == 3 && st.passes_done == 3 && st.layers_done == 1);
    printf("  [ok] 3-pass MULTI_SECTOR/EFC (UV off between swaps, exact per-pass PWM/ms)\n");
}

static void test_pause_stop_overheat_stream_fail_and_emode(void)
{
    sgcpl_state_t st;
    mock_hal_t m;

    /* 1. STOP mid-exposure cuts UV immediately */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 5000u, 255u, 0u };
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 1, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 1, -1, 1000u);
    assert(m.uv_live == 1);
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_STOP, 1, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(m.uv_live == 0 && m.n_uv_off == 1 && st.last_err == 4);

    /* 2. PAUSE delegates to stock without breaking exposure */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 2000u, 255u, 0u };
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 2, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 2, -1, 1000u);
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_PAUSE, 2, -1, 1000u) == CPL_ACT_DELEGATE);
    assert(st.pause_req == 1 && m.uv_live == 1);
    m.now = 3000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 2, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0);

    /* 3. Overheat >= 65 C cuts UV immediately */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 5000u, 255u, 0u };
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 3, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 3, -1, 1000u);
    m.uv_temp = 66.5;
    m.now = 1500u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 3, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && st.last_err == 3 && st.aborts == 1);

    /* 4. SPI stream failure on pass 1 cuts UV safely */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 2;
    m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 255u, 1u };
    m.plan.pass[1] = (sgcpl_pass_t){ 1000u, 255u, 1u };
    m.fail_stream_pass = 1;
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_ENTER, 4, -1, 1000u);
    sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 4, -1, 1000u);
    m.now = 2000u;
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 4, -1, 1000u) == CPL_ACT_HANDOFF_STOCK_END);
    assert(m.uv_live == 0 && st.last_err == 2 && st.aborts == 1);

    /* 5. Stock calibration mode (emode != -1) delegates immediately */
    sgcpl_reset(&st); init_mock(&m);
    m.plan.valid = 1; m.plan.n_pass = 1; m.plan.pass[0] = (sgcpl_pass_t){ 1000u, 255u, 0u };
    assert(sgcpl_on_stage2(&st, &MOCK_HAL, &m, CPL_EV_TICK, 5, 1, 1000u) == CPL_ACT_DELEGATE);
    assert(m.n_uv_on == 0 && st.fallbacks == 1);

    printf("  [ok] STOP, PAUSE, overheat (>=65C), stream fail, stock emode fallback\n");
}

int main(void)
{
    printf("sgcpltest:\n");
    test_single_pass_happy_path();
    test_multi_pass_lumen_and_efc();
    test_pause_stop_overheat_stream_fail_and_emode();
    printf("ALL OK\n");
    return 0;
}
