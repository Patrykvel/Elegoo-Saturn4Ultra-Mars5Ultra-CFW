/*
 * sglayer.c - live current-layer preview & cross-section geometry (streaming RLE downsampler
 * + full-resolution scanline connected-components), #included by sgtap.c after sglevel.c.
 *
 * Passively taps the compressed layer stream written by chitu to /dev/spidev0.0 during printing
 * and downsamples it on-the-fly into a 640x360 8-bit grayscale thumbnail (max-pooling so thin
 * resin supports stay crisp) while computing exact lit area (cm^2 and %), front/rear Y bounds,
 * chord/monolith factor, and exact connected-island metrics (max_island_cm2, island_count,
 * max_island_ymin/ymax via sglayer_cc.h).
 *
 * Zero dynamic allocation (static BSS, fork-safe), skips Multi Exposure / EFC own swap writes
 * (mx_tid / efc_tid), and writes atomically to /tmp/sgweb/layer.pgm (tmpfs RAM, zero flash wear).
 * Kill switch: /customer/mod/sglayer_disable.
 */
#include "sglayer_cc.h"
#define LP_W          640u
#define LP_H          360u
#define LP_HW         (LP_W / 2u)
#define LP_BYTES      (LP_W * LP_H)
#define LP_NBAND      16u              /* front-to-hinge bands for multi-zone peel detection */
#define LP_MIN_VAL    8u               /* ~6.3% gray floor for geometry (matches new_area px >= 16) */

#define LP_SRC_W      SG_LCD_W
#define LP_SRC_H      SG_LCD_H
#define LP_HALF_W     (SG_LCD_W / 2u)
#define LP_HALFROWS   (SG_LCD_H * 2u)
#define LP_MM_W       SG_LCD_MM_W
#define LP_MM_H       SG_LCD_MM_H
#define LP_PX_MM_X    (SG_LCD_MM_W / (double)SG_LCD_W)
#define LP_AREA_CM2   ((SG_LCD_MM_W * SG_LCD_MM_H) / 100.0)

static pthread_mutex_t lp_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int lp_en;             /* 1 = active (in chitu and not disabled) */
static uint8_t lp_work[LP_BYTES];      /* burst in progress */
static uint8_t lp_ready[LP_BYTES];     /* completed layer waiting for writer thread */
static int lp_inburst, lp_ok;
static unsigned lp_h, lp_px, lp_val, lp_row_off;
static unsigned lp_row_lit, lp_ymin;
static int lp_ymax;
static unsigned lp_seg_x0, lp_seg_len, lp_seg_max;
static uint64_t lp_seg_sq;
static uint32_t lp_band_lit[LP_NBAND];
static struct lp_cc lp_cc;
static struct lp_cav lp_cav;
static uint64_t lp_lit, lp_last_us;
static int lp_dirty;
static double lp_ready_pct, lp_ready_cm2, lp_ready_ymin, lp_ready_ymax, lp_ready_chord, lp_ready_mono;
static double lp_ready_max_isl, lp_ready_max_isl_ymin, lp_ready_max_isl_ymax;
static double lp_ready_max_cav, lp_ready_tot_cav, lp_ready_max_cav_ymin, lp_ready_max_cav_ymax;
static double lp_ready_peak_band, lp_ready_new_area;
static double lp_prev_cm2, lp_prev_ymin, lp_prev_ymax, lp_prev_chord, lp_prev_mono;
static double lp_prev_max_isl, lp_prev_max_isl_ymin, lp_prev_max_isl_ymax;
static double lp_prev_max_cav, lp_prev_tot_cav, lp_prev_max_cav_ymin, lp_prev_max_cav_ymax;
static double lp_prev_peak_band, lp_prev_new_area;
static int lp_ready_zones, lp_prev_zones, lp_ready_isl_cnt, lp_prev_isl_cnt;
static int lp_ready_cav_cnt, lp_prev_cav_cnt;
static unsigned lp_ready_seq;
static uint64_t lp_ready_us;

/* published to live.json only after layer.pgm rename succeeds */
static unsigned lp_pub_seq;
static double lp_pub_pct, lp_pub_cm2, lp_pub_ymin, lp_pub_ymax, lp_pub_chord, lp_pub_mono;
static double lp_pub_max_isl, lp_pub_max_isl_ymax;
static double lp_pub_max_cav, lp_pub_max_cav_ymax;
static double lp_pub_peak_band, lp_pub_new_area;
static int lp_pub_zones, lp_pub_isl_cnt, lp_pub_cav_cnt;

static void lp_reset_burst(void)       /* lp_lock held */
{
    memset(lp_work, 0, sizeof lp_work);
    memset(lp_band_lit, 0, sizeof lp_band_lit);
    cc_reset(&lp_cc);
    cav_reset(&lp_cav);
    lp_inburst = 1;
    lp_ok = 1;
    lp_h = 0;
    lp_px = 0;
    lp_val = 0;
    lp_row_off = 0;
    lp_row_lit = 0;
    lp_ymin = LP_SRC_H;
    lp_ymax = -1;
    lp_seg_x0 = 0;
    lp_seg_len = 0;
    lp_seg_max = 0;
    lp_seg_sq = 0;
    lp_lit = 0;
}

static void lp_finish_burst(void)      /* lp_lock held */
{
    lp_inburst = 0;
    if (lp_ok && lp_h == LP_HALFROWS) {
        double tot = (double)LP_SRC_W * (double)LP_SRC_H;
        double chord_mm, mono;
        double max_isl = 0.0, max_isl_ymin = 0.0, max_isl_ymax = 0.0;
        double max_cav = 0.0, tot_cav = 0.0, max_cav_ymin = 0.0, max_cav_ymax = 0.0;
        int isl_cnt = 0, cav_cnt = 0;
        int zones = 0, inz = 0;
        double peak_band_cm2 = 0.0, new_area_cm2 = 0.0;
        cc_finish(&lp_cc);
        cc_metrics(&lp_cc, &max_isl, &isl_cnt, &max_isl_ymin, &max_isl_ymax);
        cav_finish(&lp_cav);
        cav_metrics(&lp_cav, &max_cav, &tot_cav, &cav_cnt, &max_cav_ymin, &max_cav_ymax);
        for (unsigned b = 0; b < LP_NBAND; b++) {
            if (lp_band_lit[b] >= 32u) {
                if (!inz) { zones++; inz = 1; }
            } else {
                inz = 0;
            }
        }
        /* Active peel-front band (~28-30 mm along Y): sliding window max over lp_band_lit[LP_NBAND] */
        {
            double band_mm = LP_MM_H / (double)LP_NBAND;
            unsigned win_b = band_mm > 0.5 ? (unsigned)(28.0 / band_mm + 0.5) : 4u;
            uint64_t best_w = 0;
            if (win_b < 3u) win_b = 3u;
            if (win_b > 6u) win_b = 6u;
            if (win_b > LP_NBAND) win_b = LP_NBAND;
            for (unsigned b = 0; b + win_b <= LP_NBAND; b++) {
                uint64_t s = 0;
                for (unsigned k = 0; k < win_b; k++)
                    s += lp_band_lit[b + k];
                if (s > best_w)
                    best_w = s;
            }
            if (tot > 0.0 && best_w > 0u)
                peak_band_cm2 = LP_AREA_CM2 * (double)best_w / tot;
        }
        /* New overhang/bridge area (0 extra RAM): compare lp_work against previous layer lp_ready */
        if (lp_ready_seq > 0 && lp_lit > 0 && now_us() - lp_ready_us < 120000000u) {
            unsigned new_px = 0;
            double cur_cm2 = LP_AREA_CM2 * (double)lp_lit / tot;
            for (unsigned i = 0; i < LP_BYTES; i++)
                if (lp_work[i] >= 16u && lp_ready[i] == 0u)
                    new_px++;
            new_area_cm2 = LP_AREA_CM2 * (double)new_px / (double)LP_BYTES;
            if (new_area_cm2 > cur_cm2)
                new_area_cm2 = cur_cm2;
        }
        if (lp_ready_seq > 0) {
            lp_prev_cm2 = lp_ready_cm2;
            lp_prev_ymin = lp_ready_ymin;
            lp_prev_ymax = lp_ready_ymax;
            lp_prev_chord = lp_ready_chord;
            lp_prev_mono = lp_ready_mono;
            lp_prev_zones = lp_ready_zones;
            lp_prev_max_isl = lp_ready_max_isl;
            lp_prev_max_isl_ymin = lp_ready_max_isl_ymin;
            lp_prev_max_isl_ymax = lp_ready_max_isl_ymax;
            lp_prev_isl_cnt = lp_ready_isl_cnt;
            lp_prev_max_cav = lp_ready_max_cav;
            lp_prev_tot_cav = lp_ready_tot_cav;
            lp_prev_max_cav_ymin = lp_ready_max_cav_ymin;
            lp_prev_max_cav_ymax = lp_ready_max_cav_ymax;
            lp_prev_cav_cnt = lp_ready_cav_cnt;
            lp_prev_peak_band = lp_ready_peak_band;
            lp_prev_new_area = lp_ready_new_area;
        }
        memcpy(lp_ready, lp_work, sizeof lp_ready);
        lp_ready_pct = 100.0 * (double)lp_lit / tot;
        lp_ready_cm2 = LP_AREA_CM2 * (double)lp_lit / tot;
        if (peak_band_cm2 > lp_ready_cm2)
            peak_band_cm2 = lp_ready_cm2;
        lp_ready_peak_band = peak_band_cm2;
        lp_ready_new_area = new_area_cm2;
        chord_mm = lp_lit > 0 ? ((double)lp_seg_sq / (double)lp_lit) * LP_PX_MM_X : 0.0;
        mono = chord_mm <= 2.0 ? 0.0 : chord_mm >= 20.0 ? 1.0 : (chord_mm - 2.0) / 18.0;
        lp_ready_chord = chord_mm;
        lp_ready_mono = mono;
        lp_ready_max_isl = max_isl;
        lp_ready_max_isl_ymin = max_isl_ymin;
        lp_ready_max_isl_ymax = max_isl_ymax;
        lp_ready_isl_cnt = isl_cnt;
        lp_ready_max_cav = max_cav;
        lp_ready_tot_cav = tot_cav;
        lp_ready_max_cav_ymin = max_cav_ymin;
        lp_ready_max_cav_ymax = max_cav_ymax;
        lp_ready_cav_cnt = cav_cnt;
        if (lp_lit > 0 && lp_ymax >= 0 && lp_ymin < LP_SRC_H) {
            lp_ready_ymin = (double)lp_ymin / (double)(LP_SRC_H - 1u);
            lp_ready_ymax = (double)lp_ymax / (double)(LP_SRC_H - 1u);
        } else {
            lp_ready_ymin = 0.0;
            lp_ready_ymax = 0.0;
        }
        lp_ready_zones = zones;
        lp_ready_us = now_us();
        lp_ready_seq++;
        lp_dirty = 1;
    }
}

static void lp_decode_chunk(const uint8_t *p, size_t n) /* lp_lock held */
{
    for (size_t i = 0; i < n && lp_ok; i++) {
        uint8_t c = p[i];
        unsigned run;
        if (lp_h >= LP_HALFROWS)
            return;                    /* ignore trailing zero padding */
        if (c >= 0x80u) {
            lp_val = (unsigned)(c & 0x7fu);
            run = 1u;
        } else if (c == 0u) {
            if (lp_h == 0u && lp_px == 0u) {
                lp_val = 0u;
                run = 1u;
            } else {
                lp_ok = 0;
                return;
            }
        } else {
            run = (unsigned)c;
        }
        if (lp_px + run > LP_HALF_W) {
            lp_ok = 0;
            return;
        }
        if (lp_val) {
            unsigned x0 = (lp_px * LP_HW) / LP_HALF_W;
            unsigned x1 = ((lp_px + run - 1u) * LP_HW) / LP_HALF_W;
            uint8_t pix = (uint8_t)(lp_val >= 124u ? 255u : (lp_val << 1));
            uint8_t *dst = lp_work + lp_row_off;
            for (unsigned x = x0; x <= x1; x++)
                if (pix > dst[x])
                    dst[x] = pix;
        }
        if (lp_val >= LP_MIN_VAL) {
            if (lp_seg_len == 0u)
                lp_seg_x0 = (lp_h & 1u) * LP_HALF_W + lp_px;
            lp_lit += run;
            lp_row_lit += run;
            lp_seg_len += run;
        } else if (lp_seg_len) {
            cc_add_run(&lp_cc, lp_seg_x0, lp_seg_x0 + lp_seg_len);
            lp_seg_sq += (uint64_t)lp_seg_len * (uint64_t)lp_seg_len;
            if (lp_seg_len > lp_seg_max)
                lp_seg_max = lp_seg_len;
            lp_seg_len = 0u;
        }
        lp_px += run;
        if (lp_px == LP_HALF_W) {
            lp_px = 0u;
            lp_h++;
            if ((lp_h & 1u) == 0u) {   /* full row (both halves) complete: row 0 = front, LP_SRC_H-1 = hinge */
                unsigned r = (lp_h >> 1) - 1u;
                if (lp_seg_len) {
                    cc_add_run(&lp_cc, lp_seg_x0, lp_seg_x0 + lp_seg_len);
                    lp_seg_sq += (uint64_t)lp_seg_len * (uint64_t)lp_seg_len;
                    if (lp_seg_len > lp_seg_max)
                        lp_seg_max = lp_seg_len;
                    lp_seg_len = 0u;
                }
                cav_end_row(&lp_cav, lp_cc.runs[lp_cc.cur_buf], lp_cc.ncurr, r);
                cc_end_row(&lp_cc, r);
                if (lp_row_lit >= 4u) {
                    if (r < lp_ymin) lp_ymin = r;
                    if ((int)r > lp_ymax) lp_ymax = (int)r;
                    lp_band_lit[(r * LP_NBAND) / LP_SRC_H] += lp_row_lit;
                }
                lp_row_lit = 0u;
            }
            if (lp_h < LP_HALFROWS) {
                unsigned dy = ((lp_h >> 1) * LP_H) / LP_SRC_H;
                lp_row_off = dy * LP_W + (lp_h & 1u) * LP_HW;
            }
        }
    }
}

/* called from write() wrapper for /dev/spidev* writes when lp_en is set */
static void sglayer_capture(const void *buf, size_t n)
{
    const uint8_t *b = buf;
    if (!lp_en || n == 0)
        return;
#ifdef SGTAP_AA
    if (mx_tid && (pid_t)syscall(SYS_gettid) == mx_tid)
        return;
    if (efc_tid && (pid_t)syscall(SYS_gettid) == efc_tid)
        return;                        /* never capture Multi Exposure's masked swaps */
#endif
    pthread_mutex_lock(&lp_lock);
#if SG_SPI_RAW_STREAM
    if (n >= 0x400u) {
        if (!lp_inburst)
            lp_reset_burst();
        if (lp_ok)
            lp_decode_chunk(b, n);
        lp_last_us = now_us();
    } else if (lp_inburst && n == 2 && b[0] == 0xfeu && (b[1] == 0x08u || b[1] == 0x00u || b[1] == 0xfdu)) {
        lp_finish_burst();
    }
#else
    if (b[0] == 0x3cu && (n >= 0x400u || (lp_inburst && n > 1u))) {
        if (!lp_inburst)
            lp_reset_burst();
        if (lp_ok)
            lp_decode_chunk(b + 1, n - 1);
        lp_last_us = now_us();
    } else if (lp_inburst && (b[0] == 0x4cu || b[0] == 0x29u || b[0] == 0x28u || b[0] == 0x2au || b[0] == 0x2cu)) {
        lp_finish_burst();
    }
#endif
    pthread_mutex_unlock(&lp_lock);
}

/* Feed a complete raw FPGA half-row RLE frame directly (e.g. injected by sglumen_rt). */
#ifdef SGTAP_AA
static void sglayer_feed_raw(const uint8_t *buf, size_t n)
{
    if (!lp_en || !buf || n == 0)
        return;
    pthread_mutex_lock(&lp_lock);
    lp_reset_burst();
    if (lp_ok)
        lp_decode_chunk(buf, n);
    lp_last_us = now_us();
    lp_finish_burst();
    pthread_mutex_unlock(&lp_lock);
}
#endif

/* writer thread, every 0.5 s */
static void sglayer_tick(void)
{
    static int init_done;
    static uint8_t snap[LP_BYTES];
    int write_now = 0;
    unsigned seq = 0;
    double pct = 0, cm2 = 0, ymin = 0, ymax = 0, chord = 0, mono = 0;
    double max_isl = 0, max_isl_ymax = 0, max_cav = 0, max_cav_ymax = 0;
    double peak_band = 0, new_area = 0;
    int zones = 0, isl_cnt = 0, cav_cnt = 0;
    if (!init_done) {
        init_done = 1;
        lp_en = in_chitu && access("/customer/mod/sglayer_disable", F_OK) != 0;
    }
    if (!lp_en)
        return;
    pthread_mutex_lock(&lp_lock);
    if (lp_inburst && now_us() - lp_last_us > 600000u)
        lp_finish_burst();
    if (lp_dirty) {
        memcpy(snap, lp_ready, sizeof snap);
        seq = lp_ready_seq;
        pct = lp_ready_pct;
        cm2 = lp_ready_cm2;
        ymin = lp_ready_ymin;
        ymax = lp_ready_ymax;
        chord = lp_ready_chord;
        mono = lp_ready_mono;
        zones = lp_ready_zones;
        max_isl = lp_ready_max_isl;
        max_isl_ymax = lp_ready_max_isl_ymax;
        isl_cnt = lp_ready_isl_cnt;
        max_cav = lp_ready_max_cav;
        max_cav_ymax = lp_ready_max_cav_ymax;
        cav_cnt = lp_ready_cav_cnt;
        peak_band = lp_ready_peak_band;
        new_area = lp_ready_new_area;
        lp_dirty = 0;
        write_now = 1;
    }
    pthread_mutex_unlock(&lp_lock);
    if (write_now) {
        char tmp[160], dst[160], hdr[32];
        int fd, hl;
        snprintf(tmp, sizeof tmp, "%s/layer.tmp", sg_livedir);
        snprintf(dst, sizeof dst, "%s/layer.pgm", sg_livedir);
        hl = snprintf(hdr, sizeof hdr, "P5\n%u %u\n255\n", LP_W, LP_H);
        fd = real_open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd >= 0) {
            ssize_t w1 = real_write(fd, hdr, (size_t)hl);
            ssize_t w2 = w1 == hl ? real_write(fd, snap, sizeof snap) : -1;
            real_close(fd);
            if (w1 == hl && w2 == (ssize_t)sizeof snap && rename(tmp, dst) == 0) {
                pthread_mutex_lock(&lp_lock);
                lp_pub_seq = seq;
                lp_pub_pct = pct;
                lp_pub_cm2 = cm2;
                lp_pub_ymin = ymin;
                lp_pub_ymax = ymax;
                lp_pub_chord = chord;
                lp_pub_mono = mono;
                lp_pub_zones = zones;
                lp_pub_max_isl = max_isl;
                lp_pub_max_isl_ymax = max_isl_ymax;
                lp_pub_isl_cnt = isl_cnt;
                lp_pub_max_cav = max_cav;
                lp_pub_max_cav_ymax = max_cav_ymax;
                lp_pub_cav_cnt = cav_cnt;
                lp_pub_peak_band = peak_band;
                lp_pub_new_area = new_area;
                pthread_mutex_unlock(&lp_lock);
            }
        }
    }
}

/* Latest decoded layer geometry. If chitu already uploaded layer N+1 right after exposure N ended
 * (< 1.5 s before release N starts), take the conservative envelope of (prev, ready) so an island
 * ending on layer N near the hinge is never underestimated. */
static int sglayer_geom_ex(struct lp_geom *out, int use_envelope)
{
    int ok = 0;
    if (!lp_en || !out)
        return 0;
    pthread_mutex_lock(&lp_lock);
    if (lp_ready_seq > 0) {
        struct lp_geom g;
        g.seq = lp_ready_seq;
        g.cm2 = lp_ready_cm2;
        g.ymin = lp_ready_ymin;
        g.ymax = lp_ready_ymax;
        g.chord_mm = lp_ready_chord;
        g.mono = lp_ready_mono;
        g.zones = lp_ready_zones;
        g.max_isl_cm2 = lp_ready_max_isl;
        g.max_isl_ymin = lp_ready_max_isl_ymin;
        g.max_isl_ymax = lp_ready_max_isl_ymax;
        g.isl_cnt = lp_ready_isl_cnt;
        g.max_cav_cm2 = lp_ready_max_cav;
        g.tot_cav_cm2 = lp_ready_tot_cav;
        g.max_cav_ymin = lp_ready_max_cav_ymin;
        g.max_cav_ymax = lp_ready_max_cav_ymax;
        g.cav_cnt = lp_ready_cav_cnt;
        g.peak_band_cm2 = lp_ready_peak_band;
        g.new_area_cm2 = lp_ready_new_area;
        if (use_envelope && lp_ready_seq > 1 && now_us() - lp_ready_us < 1500000u) {
            if (lp_prev_cm2 > g.cm2) g.cm2 = lp_prev_cm2;
            if (lp_prev_ymin < g.ymin) g.ymin = lp_prev_ymin;
            if (lp_prev_ymax > g.ymax) g.ymax = lp_prev_ymax;
            if (lp_prev_chord > g.chord_mm) g.chord_mm = lp_prev_chord;
            if (lp_prev_mono > g.mono) g.mono = lp_prev_mono;
            if (lp_prev_zones > g.zones) g.zones = lp_prev_zones;
            if (lp_prev_max_isl > g.max_isl_cm2) g.max_isl_cm2 = lp_prev_max_isl;
            if (lp_prev_max_isl_ymin < g.max_isl_ymin) g.max_isl_ymin = lp_prev_max_isl_ymin;
            if (lp_prev_max_isl_ymax > g.max_isl_ymax) g.max_isl_ymax = lp_prev_max_isl_ymax;
            if (lp_prev_isl_cnt > g.isl_cnt) g.isl_cnt = lp_prev_isl_cnt;
            if (lp_prev_max_cav > g.max_cav_cm2) {
                g.max_cav_cm2 = lp_prev_max_cav;
                g.max_cav_ymin = lp_prev_max_cav_ymin;
                g.max_cav_ymax = lp_prev_max_cav_ymax;
            }
            if (lp_prev_tot_cav > g.tot_cav_cm2) g.tot_cav_cm2 = lp_prev_tot_cav;
            if (lp_prev_cav_cnt > g.cav_cnt) g.cav_cnt = lp_prev_cav_cnt;
            if (lp_prev_peak_band > g.peak_band_cm2) g.peak_band_cm2 = lp_prev_peak_band;
            if (lp_prev_new_area > g.new_area_cm2) g.new_area_cm2 = lp_prev_new_area;
        }
        *out = g;
        ok = 1;
    }
    pthread_mutex_unlock(&lp_lock);
    return ok;
}

/* Number of the newest decoded picture, without the lock: a cheap "is there a new one?" */
static unsigned sglayer_seq(void)
{
    return lp_en ? __atomic_load_n(&lp_ready_seq, __ATOMIC_RELAXED) : 0;
}

static int sglayer_geom(struct lp_geom *out)
{
    return sglayer_geom_ex(out, 1);
}

static int sglayer_json(char *buf, size_t len)
{
    unsigned seq;
    double pct, cm2, ymin, ymax, chord, mono, max_isl, max_isl_ym, max_cav, max_cav_ym, pb, na;
    int zones, isl_cnt, cav_cnt;
    if (!lp_en)
        return 0;
    pthread_mutex_lock(&lp_lock);
    seq = lp_pub_seq;
    pct = lp_pub_pct;
    cm2 = lp_pub_cm2;
    ymin = lp_pub_ymin;
    ymax = lp_pub_ymax;
    chord = lp_pub_chord;
    mono = lp_pub_mono;
    zones = lp_pub_zones;
    max_isl = lp_pub_max_isl;
    max_isl_ym = lp_pub_max_isl_ymax;
    isl_cnt = lp_pub_isl_cnt;
    max_cav = lp_pub_max_cav;
    max_cav_ym = lp_pub_max_cav_ymax;
    cav_cnt = lp_pub_cav_cnt;
    pb = lp_pub_peak_band;
    na = lp_pub_new_area;
    pthread_mutex_unlock(&lp_lock);
    if (!seq)
        return 0;
    return snprintf(buf, len,
                    ",\"limg\":{\"seq\":%u,\"pct\":%.2f,\"cm2\":%.2f,\"w\":%u,\"h\":%u,\"mmw\":%.1f,\"mmh\":%.1f,"
                    "\"ymin\":%.3f,\"ymax\":%.3f,\"zones\":%d,\"chord\":%.1f,\"mono\":%.2f,"
                    "\"max_isl\":%.2f,\"isl\":%d,\"max_isl_ym\":%.3f,"
                    "\"cav\":%.2f,\"cav_n\":%d,\"cav_ym\":%.3f,\"pb\":%.2f,\"na\":%.2f}",
                    seq, pct, cm2, LP_W, LP_H, LP_MM_W, LP_MM_H, ymin, ymax, zones, chord, mono,
                    max_isl, isl_cnt, max_isl_ym, max_cav, cav_cnt, max_cav_ym, pb, na);
}
