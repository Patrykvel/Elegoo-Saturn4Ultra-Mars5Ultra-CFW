#include <assert.h>
#include <math.h>
#include "sgtiltpair.h"

#define DEG_PER_STEP 0.00703125

static void test_pair_target(void)
{
    /* 12K Rev B L65: first leg -15645, pause after 185 ms. */
    assert(sg_tilt_pair_target(0, -15645, -19911, 19911) == -19911);
    assert(sg_tilt_pair_target(0, -15645, -4266, 19911) == -19911);
    assert(sg_tilt_pair_target(19911, 4266, -19911, 19911) == 0);
    /* Smart Peel stopped early, normal release, reversal and unknown stroke. */
    assert(sg_tilt_pair_target(-9911, -15645, -10000, 10000) == -19911);
    assert(sg_tilt_pair_target(-19911, -12800, 12800, 19911) == 0);
    assert(sg_tilt_pair_target(0, -15645, 600, 19911) == -15045);
    assert(sg_tilt_pair_target(0, -15645, -4266, 0) == -19911);
    for (int first = 1; first < 19911; first++) {
        assert(sg_tilt_pair_target(0, -first, first - 19911, 19911) == -19911);
        assert(sg_tilt_pair_target(0, -first, -19911, 19911) == -19911);
    }
}

static void test_sw_release(void)
{
    uint32_t start = 999, v2 = 999;
    int32_t sw = 999;

    /* 2-stage release: 30 -> 90 deg/s at 50 deg */
    assert(sg_tilt_sw_release(19911, 30.0, 90.0, 50.0, DEG_PER_STEP, &start, &v2, &sw) == 1);
    assert(start == (uint32_t)(30.0 / DEG_PER_STEP + 0.5));
    assert(v2 == (uint32_t)(90.0 / DEG_PER_STEP + 0.5));
    assert(sw == (int32_t)(50.0 / DEG_PER_STEP + 0.5));

    /* Equal speeds: start speed applied, no switch */
    assert(sg_tilt_sw_release(19911, 36.0, 36.0, 50.0, DEG_PER_STEP, &start, &v2, &sw) == 1);
    assert(start == (uint32_t)(36.0 / DEG_PER_STEP + 0.5));
    assert(v2 == 0 && sw == 0);

    /* 0 deg: passthrough */
    start = 12345;
    assert(sg_tilt_sw_release(19911, 30.0, 90.0, 0.0, DEG_PER_STEP, &start, &v2, &sw) == 0);
    assert(start == 12345 && v2 == 0 && sw == 0);

    /* Out-of-range angles and angle >= stroke */
    assert(sg_tilt_sw_release(19911, 30.0, 90.0, 8.0, DEG_PER_STEP, &start, &v2, &sw) == 0);
    assert(sg_tilt_sw_release(19911, 30.0, 90.0, 122.0, DEG_PER_STEP, &start, &v2, &sw) == 0);
    assert(sg_tilt_sw_release(7111, 30.0, 90.0, 50.0, DEG_PER_STEP, &start, &v2, &sw) == 1);
    assert(v2 == 0 && sw == 0);
    assert(sg_tilt_sw_release(100, 30.0, 90.0, 50.0, DEG_PER_STEP, &start, &v2, &sw) == 0);
}

static void test_sw_return(void)
{
    uint32_t stock = (uint32_t)(120.0 / DEG_PER_STEP + 0.5);
    uint32_t start = 0, v2 = 0;
    int32_t soft = 0;

    /* Normal 2-stage return: 120 -> 36 deg/s at 30 deg */
    assert(sg_tilt_sw_return(-19911, stock, 120.0, 30.0, 36.0, 28.0, DEG_PER_STEP, &start, &v2, &soft) == 1);
    assert(start == (uint32_t)(120.0 / DEG_PER_STEP + 0.5));
    assert(v2 == (uint32_t)(36.0 / DEG_PER_STEP + 0.5));
    assert(soft == (int32_t)(30.0 / DEG_PER_STEP + 0.5));

    /* Smart Peel shortened stop <= 30 deg: runs straight at eff_t2, no switch */
    assert(sg_tilt_sw_return(-3555, stock, 120.0, 30.0, 36.0, 28.0, DEG_PER_STEP, &start, &v2, &soft) == 0);
    assert(start == (uint32_t)(36.0 / DEG_PER_STEP + 0.5));
    assert(v2 == 0 && soft == 0);

    /* Manual v2 ret_squish / raft_ramp lowering eff_t2 on 2-stage return */
    assert(sg_tilt_sw_return(-19911, stock, 120.0, 30.0, 20.0, 28.0, DEG_PER_STEP, &start, &v2, &soft) == 1);
    assert(start == (uint32_t)(120.0 / DEG_PER_STEP + 0.5));
    assert(v2 == (uint32_t)(20.0 / DEG_PER_STEP + 0.5));
    assert(soft == (int32_t)(30.0 / DEG_PER_STEP + 0.5));

    /* 1-stage return (0 deg) without ret_squish (eff_t2 == stock speed) */
    assert(sg_tilt_sw_return(-19911, stock, 120.0, 0.0, stock * DEG_PER_STEP, 28.0, DEG_PER_STEP, &start, &v2, &soft) == 0);
    assert(start == stock && v2 == 0 && soft == 0);

    /* 1-stage return (0 deg) with ret_squish lowering eff_t2 below stock speed */
    assert(sg_tilt_sw_return(-19911, stock, 120.0, 0.0, 30.0, 32.0, DEG_PER_STEP, &start, &v2, &soft) == 1);
    assert(start == stock);
    assert(v2 == (uint32_t)(30.0 / DEG_PER_STEP + 0.5));
    assert(soft == (int32_t)(32.0 / DEG_PER_STEP + 0.5));

    /* Slow Layers 2-stage return: 18 -> 18 deg/s (no switch) vs 40 -> 18 deg/s (switch) */
    assert(sg_tilt_sw_return(-19911, (uint32_t)(18.0 / DEG_PER_STEP + 0.5), 18.0, 30.0, 18.0, 0.0, DEG_PER_STEP, &start, &v2, &soft) == 0);
    assert(start == (uint32_t)(18.0 / DEG_PER_STEP + 0.5) && v2 == 0);
    assert(sg_tilt_sw_return(-19911, (uint32_t)(18.0 / DEG_PER_STEP + 0.5), 40.0, 30.0, 18.0, 0.0, DEG_PER_STEP, &start, &v2, &soft) == 1);
    assert(start == (uint32_t)(40.0 / DEG_PER_STEP + 0.5));
    assert(v2 == (uint32_t)(18.0 / DEG_PER_STEP + 0.5));
    assert(soft == (int32_t)(30.0 / DEG_PER_STEP + 0.5));

    /* Positive step rejected */
    assert(sg_tilt_sw_return(19911, stock, 120.0, 30.0, 36.0, 28.0, DEG_PER_STEP, &start, &v2, &soft) == 0);
}

static void test_seq_s2_match(void)
{
    /* 12K L65: +7111 + +12800 = 19911 */
    assert(sg_tilt_seq_s2_match(0, 12800, 1, 1, 1, 7111, 19911.0) == 1);
    /* 10 deg and 120 deg splits */
    assert(sg_tilt_seq_s2_match(0, 18489, 1, 1, 1, 1422, 19911.0) == 1);
    assert(sg_tilt_seq_s2_match(0, 2844, 1, 1, 1, 17067, 19911.0) == 1);
    /* Rejections: pause return, brand-new full release, wait=1, unarmed, !await_s2, !pair_any */
    assert(sg_tilt_seq_s2_match(0, -19911, 1, 1, 1, 7111, 19911.0) == 0);
    assert(sg_tilt_seq_s2_match(0, 19911, 1, 1, 1, 7111, 19911.0) == 0);
    assert(sg_tilt_seq_s2_match(1, 12800, 1, 1, 1, 7111, 19911.0) == 0);
    assert(sg_tilt_seq_s2_match(0, 12800, 0, 1, 1, 7111, 19911.0) == 0);
    assert(sg_tilt_seq_s2_match(0, 12800, 1, 0, 1, 7111, 19911.0) == 0);
    assert(sg_tilt_seq_s2_match(0, 12800, 1, 1, 0, 7111, 19911.0) == 0);
    assert(sg_tilt_seq_s2_match(0, 12800, 1, 1, 1, 100, 19911.0) == 0);
}

int main(void)
{
    test_pair_target();
    test_sw_release();
    test_sw_return();
    test_seq_s2_match();
    return 0;
}
