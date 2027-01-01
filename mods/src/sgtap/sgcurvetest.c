/* Host unit tests for sgcurve.h (40 Hz Force Waveform Anomaly Scanner).
 * Compile & run:
 *   gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgcurvetest mods/src/sgtap/sgcurvetest.c && /tmp/sgcurvetest
 */
#include <assert.h>
#include <stdio.h>
#include "sgcurve.h"

static void feed_clean_bell(struct sgcurve_acc *a, double peak_g, double peak_deg, double end_deg)
{
    sgcurve_acc_reset(a);
    for (double d = 0.0; d <= end_deg; d += 2.0) {
        double f = 0.0;
        if (d <= peak_deg) {
            f = peak_g * (d / peak_deg);
        } else if (d <= peak_deg + 16.0) {
            f = peak_g * (1.0 - (d - peak_deg) / 16.0);
        }
        sgcurve_feed(a, f, d);
    }
}

static void test_healthy_baseline_and_work_drop(void)
{
    struct sgcurve_state st;
    struct sgcurve_acc a;
    sgcurve_state_reset(&st);

    /* 6 identical healthy layers (10 cm^2, peak 1200 g at 24 deg, stop 60 deg) */
    for (int l = 20; l < 26; l++) {
        feed_clean_bell(&a, 1200.0, 24.0, 60.0);
        sgcurve_finish(&st, &a, l, 0, 10.0, 1200.0, 1);
        assert(st.valid == 1);
        assert(st.flags == 0);
        if (l >= 23)
            assert(st.shape_r >= 98);
    }
    assert(st.work_gdeg > 20000.0 && st.work_gdeg < 28000.0);
    assert(st.chatter_g < 15.0);
    assert(st.plateau_deg < 12.0);

    /* Partial detachment on L26: same RLE 10 cm^2, peak & work drop to 40% */
    feed_clean_bell(&a, 450.0, 24.0, 60.0);
    sgcurve_finish(&st, &a, 26, 0, 10.0, 450.0, 1);
    assert((st.flags & SGCURVE_F_WORK_DROP) != 0);
}

static void test_shape_shift_chatter_and_plateau(void)
{
    struct sgcurve_state st;
    struct sgcurve_acc a;
    sgcurve_state_reset(&st);

    /* Build clean baseline peaking at 20 deg */
    for (int l = 20; l < 25; l++) {
        feed_clean_bell(&a, 1000.0, 20.0, 70.0);
        sgcurve_finish(&st, &a, l, 0, 8.0, 1000.0, 1);
        assert(st.flags == 0);
    }

    /* Shape shift: force peaks late at 56 deg instead of 20 deg on same RLE area */
    feed_clean_bell(&a, 1000.0, 56.0, 70.0);
    sgcurve_finish(&st, &a, 25, 0, 8.0, 1000.0, 1);
    assert((st.flags & SGCURVE_F_SHAPE_SHIFT) != 0);
    assert(st.shape_r < 72);

    /* Mechanical chatter: +/-120 g zig-zag on every sample */
    sgcurve_acc_reset(&a);
    for (int i = 0; i <= 30; i++) {
        double d = i * 2.0;
        double base = (d < 30.0) ? (800.0 * d / 30.0) : (800.0 * (1.0 - (d - 30.0) / 30.0));
        double f = base + ((i & 1) ? 120.0 : -120.0);
        sgcurve_feed(&a, f, d);
    }
    sgcurve_finish(&st, &a, 26, 0, 8.0, 920.0, 1);
    assert((st.flags & SGCURVE_F_CHATTER) != 0);
    assert(st.chatter_g > 150.0);

    /* Suction / stretched-FEP flat plateau: 900 g flat from 20..56 deg */
    sgcurve_acc_reset(&a);
    for (double d = 0.0; d <= 70.0; d += 2.0) {
        double f = d < 20.0 ? (900.0 * d / 20.0) : (d <= 56.0 ? 900.0 : 100.0);
        sgcurve_feed(&a, f, d);
    }
    sgcurve_finish(&st, &a, 27, 0, 8.0, 900.0, 1);
    assert((st.flags & SGCURVE_F_PLATEAU) != 0);
    assert(st.plateau_deg >= 33.0);

    /* 16K 5 Hz sparse samples (only 4 readings over 60 deg): must NOT trigger fake interpolated plateau */
    sgcurve_acc_reset(&a);
    sgcurve_feed(&a, 200.0, 5.0);
    sgcurve_feed(&a, 950.0, 20.0);
    sgcurve_feed(&a, 900.0, 50.0);
    sgcurve_feed(&a, 120.0, 62.0);
    sgcurve_finish(&st, &a, 28, 0, 8.0, 950.0, 1);
    assert((st.flags & (SGCURVE_F_PLATEAU | SGCURVE_F_SHAPE_SHIFT)) == 0);

    /* Fast smooth single peak (120 deg/s, 1345 g in ~8 samples, real L926 shape): zero chatter false positive */
    {
        double fast_f[] = {1, 427, 955, 1318, 593, 327, 295, 23, 0, 0, 0, 0};
        sgcurve_acc_reset(&a);
        for (int i = 0; i < (int)(sizeof fast_f / sizeof fast_f[0]); i++)
            sgcurve_feed(&a, fast_f[i], i * 3.5);
        sgcurve_finish(&st, &a, 29, 0, 2.8, 1318.0, 0);
        assert((st.flags & SGCURVE_F_CHATTER) == 0);
        assert(st.chatter_g < 1.0);
    }

    /* EMA span recovers cleanly when layers stop early (46 deg) then widen back out (70 deg) */
    sgcurve_state_reset(&st);
    for (int l = 40; l < 44; l++) {
        feed_clean_bell(&a, 1000.0, 18.0, 70.0);
        sgcurve_finish(&st, &a, l, 0, 6.0, 1000.0, 1);
    }
    int wide_nb = st.ema_nbins;
    assert(wide_nb >= 20);
    feed_clean_bell(&a, 1000.0, 18.0, 46.0);
    sgcurve_finish(&st, &a, 44, 0, 6.0, 1000.0, 1);
    assert(st.ema_nbins < wide_nb);
    feed_clean_bell(&a, 1000.0, 18.0, 70.0);
    sgcurve_finish(&st, &a, 45, 0, 6.0, 1000.0, 1);
    assert(st.ema_nbins == wide_nb);
}

static void test_wait_m_peak_detector(void)
{
    /* Clean single hydraulic squish peak */
    double single[] = {10, 80, 260, 420, 390, 310, 240, 180, 130, 90, 60, 40, 30};
    assert(sgcurve_count_wait_peaks(single, (int)(sizeof single / sizeof single[0])) == 1);

    /* Double-peak ("M") return wave (fast return -> dip -> soft landing second push) */
    double mpeak[] = {10, 150, 380, 460, 320, 210, 290, 410, 350, 220, 120, 60, 20};
    assert(sgcurve_count_wait_peaks(mpeak, (int)(sizeof mpeak / sizeof mpeak[0])) == 2);

    /* Tiny noise below 80 g threshold -> 0 peaks */
    double quiet[] = {5, 18, 12, 24, 9, 15, 7};
    assert(sgcurve_count_wait_peaks(quiet, (int)(sizeof quiet / sizeof quiet[0])) == 0);

    /* M-peak flag propagated into sgcurve_finish */
    struct sgcurve_state st;
    struct sgcurve_acc a;
    sgcurve_state_reset(&st);
    feed_clean_bell(&a, 900.0, 22.0, 60.0);
    sgcurve_finish(&st, &a, 30, 0, 6.0, 900.0, 2);
    assert((st.flags & SGCURVE_F_MPEAK) != 0);
    assert(st.wait_peaks == 2);
}

static void test_wait_squish_binning(void)
{
    int bins[SGCURVE_WBINS], nb = 0;

    /* Clean 40 Hz single squish peak over 1.0 s wait (+250 ms pre = 1250 ms -> 13 bins), preserves exact apex */
    double g1[60];
    int dt1[60];
    for (int i = 0; i < 60; i++) {
        int ms = i * 25;
        dt1[i] = ms;
        if (ms < 150) g1[i] = ms * 2.0;
        else if (ms == 250) g1[i] = 640.0; /* sharp apex inside bin 2 (200..299 ms) */
        else if (ms < 300) g1[i] = 520.0;
        else {
            double v = 500.0 - (ms - 300) * 0.45;
            g1[i] = v > 0.0 ? v : 0.0;
        }
    }
    sgcurve_bin_wait(g1, dt1, 60, 1250, bins, &nb);
    assert(nb == 13);
    assert(bins[2] == 640);      /* exact apex preserved */
    assert(bins[0] < bins[2]);
    assert(bins[12] < bins[6]);  /* monotonic decay tail */

    /* Double-peak ("M") wave preserves both crests and the valley between them */
    double gm[12] = {20, 180, 480, 320, 190, 210, 360, 410, 260, 140, 60, 20};
    int dtm[12];
    for (int i = 0; i < 12; i++) dtm[i] = i * 100 + 50;
    sgcurve_bin_wait(gm, dtm, 12, 1600, bins, &nb);
    assert(nb == 12);
    assert(bins[2] == 480);
    assert(bins[4] < 220);       /* valley intact */
    assert(bins[7] >= 400);      /* 2nd peak intact */

    /* Short 0.5 s wait (+250 ms pre = 750 ms -> 8 bins) truncates cleanly before exposure */
    sgcurve_bin_wait(g1, dt1, 60, 750, bins, &nb);
    assert(nb == 8);

    /* Never include exposure samples in the final partial bin. */
    double edge[] = {30, 50, 900, 1200};
    int times[] = {700, 749, 750, 799};
    sgcurve_bin_wait(edge, times, 4, 750, bins, &nb);
    assert(nb == 8 && bins[7] == 50);
    sgcurve_bin_wait(g1, dt1, 60, 0, bins, &nb);
    assert(nb == 0);

    /* Sparse 5 Hz (200 ms step on 16K) interpolates empty odd bins smoothly */
    double gs[5] = {100.0, 500.0, 300.0, 100.0, 20.0};
    int dts[5] = {50, 250, 450, 650, 850};
    sgcurve_bin_wait(gs, dts, 5, 1000, bins, &nb);
    assert(nb == 9);
    assert(bins[0] == 100 && bins[2] == 500 && bins[4] == 300);
    assert(bins[1] == 300 && bins[3] == 400); /* linear interpolation */

    /* Both peaks from the detector window must be visible, even after 1.35 s. */
    double late[35] = {0};
    int ticks[35];
    for (int i = 0; i < 35; i++) ticks[i] = i * 100;
    late[2] = 300; late[21] = 240;
    assert(sgcurve_count_wait_peaks(late, 35) == 2);
    sgcurve_bin_wait(late, ticks, 35, 3450, bins, &nb);
    assert(nb == 35 && bins[2] == 300 && bins[21] == 240);

    /* Empty / negative inputs are safe */
    sgcurve_bin_wait(NULL, NULL, 0, 1000, bins, &nb);
    assert(nb == 0);
}

static void test_calibrated_chatter_ema(void)
{
    struct sgcurve_state st;
    struct sgcurve_acc a;

    /* 1. KorokDiorama support chatter: peak=2200 g, clean baseline (~0 g), then ~27 g chatter triggers */
    sgcurve_state_reset(&st);
    for (int l = 20; l < 26; l++) {
        feed_clean_bell(&a, 2200.0, 24.0, 60.0);
        sgcurve_finish(&st, &a, l, 0, 8.2, 2200.0, 1);
        assert((st.flags & SGCURVE_F_CHATTER) == 0);
    }
    assert(st.chatter_n == 6 && st.chatter_ema < 1.0);
    sgcurve_acc_reset(&a);
    for (int i = 0; i <= 30; i++) {
        double d = i * 2.0;
        double f = (i <= 6) ? (2200.0 * (double)i / 6.0)
                            : (300.0 + ((i & 1) ? 9.0 : -9.0));
        sgcurve_feed(&a, f, d);
    }
    sgcurve_finish(&st, &a, 26, 0, 8.2, 2200.0, 1);
    assert(st.chatter_g >= 20.0 && st.chatter_g <= 35.0);
    assert((st.flags & SGCURVE_F_CHATTER) != 0);
    assert(st.chatter_n == 6 && st.chatter_ema < 1.0); /* baseline must not be poisoned */

    /* 2. Noisy-machine EMA immunity: baseline ~5.5 g chatter -> 4.5x = ~24.6 g threshold */
    sgcurve_state_reset(&st);
    for (int l = 20; l < 26; l++) {
        sgcurve_acc_reset(&a);
        for (int i = 0; i <= 30; i++) {
            double d = i * 2.0;
            double f = (i <= 6) ? (1200.0 * (double)i / 6.0)
                                : (300.0 + ((i & 1) ? 1.8 : -1.8));
            sgcurve_feed(&a, f, d);
        }
        sgcurve_finish(&st, &a, l, 0, 8.0, 1200.0, 1);
        assert((st.flags & SGCURVE_F_CHATTER) == 0);
    }
    assert(st.chatter_n == 6 && st.chatter_ema > 4.5 && st.chatter_ema < 6.5);

    /* ~30 g spike triggers against ~24.6 g EMA threshold without poisoning baseline */
    sgcurve_acc_reset(&a);
    for (int i = 0; i <= 30; i++) {
        double d = i * 2.0;
        double f = (i <= 6) ? (1200.0 * (double)i / 6.0)
                            : (300.0 + ((i & 1) ? 10.0 : -10.0));
        sgcurve_feed(&a, f, d);
    }
    sgcurve_finish(&st, &a, 26, 0, 8.0, 1200.0, 1);
    assert(st.chatter_g >= 27.0 && st.chatter_g <= 35.0);
    assert((st.flags & SGCURVE_F_CHATTER) != 0);
    assert(st.chatter_n == 6);

    /* Moderate ~18 g bump stays below 4.5x EMA threshold -> no false positive */
    sgcurve_acc_reset(&a);
    for (int i = 0; i <= 30; i++) {
        double d = i * 2.0;
        double f = (i <= 6) ? (1200.0 * (double)i / 6.0)
                            : (300.0 + ((i & 1) ? 6.0 : -6.0));
        sgcurve_feed(&a, f, d);
    }
    sgcurve_finish(&st, &a, 27, 0, 8.0, 1200.0, 1);
    assert(st.chatter_g >= 15.0 && st.chatter_g <= 21.0);
    assert((st.flags & SGCURVE_F_CHATTER) == 0);

    /* 3. Post-peel floor corner immunity (real DD_Pumpkin L457 shape): steep drop into +2 g flat-floor tick
     * must NOT inflate chatter_g via asymmetric |df2 - df1| */
    {
        double l457[] = {9, 247, 1221, 2622, 4106, 5617, 6983, 6187, 1467, 85, 87, 73, 75, 72, 74, 73, 72, 74, 72, 73};
        sgcurve_acc_reset(&a);
        for (int i = 0; i < (int)(sizeof l457 / sizeof l457[0]); i++)
            sgcurve_feed(&a, l457[i], i * 3.5);
        sgcurve_finish(&st, &a, 28, 0, 21.3, 6983.0, 1);
        assert(st.chatter_g < 5.0);
        assert((st.flags & SGCURVE_F_CHATTER) == 0);
    }
}

int main(void)
{
    test_healthy_baseline_and_work_drop();
    test_shape_shift_chatter_and_plateau();
    test_calibrated_chatter_ema();
    test_wait_m_peak_detector();
    test_wait_squish_binning();
    printf("sgcurvetest: all passed\n");
    return 0;
}
