/* Host test of sgscreen.h: gcc -g -fsanitize=address,undefined -Wall -Wextra -Werror -o /tmp/t mods/src/sgtap/sgscreentest.c && /tmp/t
 * /tmp/t print.csv SECONDS out.ppm: plays the session CSV of a real print up to SECONDS and saves the picture. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sgscreen.h"
static int bad_n;
static void ck(int ok, const char *t) { printf("%s %s\n", ok ? "ok  " : "FAIL", t); bad_n += !ok; }
static uint32_t cv[SCR_W * SCR_H + 64];         /* + guard */
static struct scr_model m;
static unsigned rs = 1;
static int rnd(int n) { rs = rs * 1103515245u + 12345u; return (int)((rs >> 8) % (unsigned)n); }
static void draw(int live)
{
    for (int i = 0; i < 64; i++) cv[SCR_W * SCR_H + i] = 0x12345678;
    scr_draw(cv, &m, live);
    for (int i = 0; i < 64; i++) if (cv[SCR_W * SCR_H + i] != 0x12345678) { ck(0, "drawing stays inside the canvas"); exit(1); }
}
static uint32_t T;
static void run(int ms, double a, double b, int ph, int lay)   /* from a to b grams, 39 Hz */
{
    int n = ms * 39 / 1000;
    for (int i = 0; i < n; i++, T += 1000 / 39)
        scr_push(&m, T, a + (b - a) * i / (n > 1 ? n - 1 : 1), ph, lay);
}
static void layer(int l, double peel, double press)
{
    run(1000, 100, press, 4, l); run(1000, press, press * .8, 4, l); run(2500, press * .8, press * .75, 5, l); run(200, press * .75, press * .75, 6, l);
    run(300, press * .75, -peel, 1, l); run(200, -peel, 0, 1, l); run(600, 0, 0, 1, l); run(700, 0, 100, 2, l);
}
static int ppm(const char *p)
{
    FILE *f = fopen(p, "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) { unsigned char c[3] = {cv[i] >> 16 & 255, cv[i] >> 8 & 255, cv[i] & 255}; fwrite(c, 1, 3, f); }
    return fclose(f);
}
static int phase(const char *s)
{
    static const char *const n[] = {"", "lift", "drop", "settle", "wait", "exposure", "rest", "calibrate", "probe", "level", "start", "heat"};
    for (int i = 1; i < 12; i++) if (!strcmp(s, n[i])) return i;
    return 0;
}
static int play(const char *csv, double until, const char *out)
{
    char line[1024];
    FILE *f = fopen(csv, "r");
    scr_reset(&m);
    m.total = 100;
    while (f && fgets(line, sizeof line, f)) {
        double t, g, mn, mx; char lay[16] = "", ph[16] = "", *p = strchr(line, ',');
        if (!p) continue;
        if (sscanf(p, ",%lf,%15[^,],%15[^,],%lf,%lf,%lf", &t, lay, ph, &g, &mn, &mx) != 6 && sscanf(p, ",%lf,,%15[^,],%lf,%lf,%lf", &t, ph, &g, &mn, &mx) != 5) continue;
        if (t > until) break;
        uint32_t ms = (uint32_t)(t * 1000) + 1000;
        double q[4] = {m.g, mn, mx, g};
        if (g > (mn + mx) / 2) { q[1] = mn; q[2] = mx; } else { q[1] = mx; q[2] = mn; }
        for (int i = 0; i < 4; i++) scr_push(&m, ms - 450 + (uint32_t)i * 150, i ? q[i] : (q[1] + m.g) / 2, phase(ph), lay[0] ? atoi(lay) : -1);
    }
    if (f) fclose(f);
    draw(1);
    printf("layer %d phase %d g %.0f peel %.0f max %.0f (layer %d) press %.0f cycle %u span %u\n", m.layer, m.phase, m.g, m.peel, m.peel_max, m.peel_max_layer, m.press, m.cycle_ms, scr_span(&m));
    return ppm(out);
}
#define EV(ty, co, va) e[n].type = ty, e[n].code = co, e[n++].v = va
static struct scr_touch t;
static int ax, ay, ad, seen;                    /* what the app makes of the events */
static int touch(int down, int x, int y, int open, int btn)   /* x, y = -1: not in the frame (unchanged) */
{
    struct scr_ev e[8]; int n = 0, r;
    memset(e, 0, sizeof e);
    if (down >= 0) EV(3, 57, down ? 77 : -1);
    if (x >= 0) EV(3, 53, x);
    if (y >= 0) EV(3, 54, SCR_H - y);
    if (down >= 0) EV(1, 330, down);
    EV(0, 0, 0);
    r = scr_touch_frame(&t, e, n, open, btn);
    for (seen = 0; t.qh < t.qt; t.qh++, seen++) {
        struct scr_ev *q = &t.q[t.qh];
        if (q->type == 3 && (q->code == 0 || q->code == 53)) ax = q->v;
        if (q->type == 3 && (q->code == 1 || q->code == 54)) ay = SCR_H - q->v;
        if (q->type == 1) ad = q->v;
    }
    return r;
}
int main(int c, char **v)
{
    if (c == 3) {                       /* sgscreentest page RAW: a picture of the real screen (480 x 800 BGRX, not in git) */
        FILE *f = fopen(v[2], "rb");
        if (!f || fread(cv, 4, SCR_W * SCR_H, f) != SCR_W * SCR_H) return 2;
        fclose(f);
        int p = scr_page(cv, SCR_W);
        printf("print page %d, place free %d\n", p, p ? scr_place_free(cv, SCR_W, p) : -1);
        if (p) scr_button(cv, p);
        return ppm("/tmp/page.ppm");
    }
    if (c == 4) return play(v[1], atof(v[2]), v[3]);
    draw(0);
    ck(m.have == 0, "empty model draws");
    { int miss = 0; for (unsigned ch = 32; ch < 127; ch++) miss += !scr_find(&scr_f_s, ch) || !scr_find(&scr_f_m, ch);
      for (const char *q = "Force chart Before layer 1 Layer 0123456789 / "; *q; q++) miss += !scr_find(&scr_f_b, (unsigned char)*q);
      for (const char *q = "-0123456789 g"; *q; q++) miss += !scr_find(&scr_f_l, (unsigned char)*q);
      ck(!miss, "every letter of the view is in the fonts"); }
    T = 1000;
    run(3000, 0, 5, 7, -1);
    draw(1);
    for (int l = 0; l < 30; l++) layer(l, l == 11 ? 4300 : 2000 + l * 10, 4000 - l * 20);
    run(300, 0, 200, 4, 30);
    ck(m.layer == 31, "layer number counts from 1");
    ck(m.peel > 2285 && m.peel < 2295, "pull of the last layer");
    ck(m.peel_max > 4295 && m.peel_max < 4305 && m.peel_max_layer == 12, "largest pull and its layer");
    ck(m.press > 3400 && m.press < 3425, "pressure of the last layer");
    ck(m.cycle_ms > 6200 && m.cycle_ms < 6500, "layer time");
    ck(scr_span(&m) == 28000, "chart shows about 4 layers");
    { unsigned k = 0, w = 0, u = 0; for (unsigned i = 0; i < SCR_NMK && i < m.nmk; i++) { k += m.mk[i].kind == 1; w += m.mk[i].kind == 4; u += m.mk[i].kind == 5; }
      ck(k == 30 && w == 31 && u == 30, "one line per stage and layer"); }
    draw(1);
    { int line = 0; for (int y = SCR_CY0; y < SCR_CY1; y++) for (int x = SCR_CX0; x < SCR_CX1; x++) line += cv[y * SCR_W + x] == SC_LINE; ck(line > 800, "curve is there"); }
    {   /* the plate is pressed harder while levelling than in layer 1: that is not the squish of layer 1 */
        struct scr_model keep = m;
        uint32_t t0 = T;
        scr_reset(&m); T = 1000;
        run(2000, 0, 4022, 9, -1); run(500, 4022, 50, 9, -1);
        layer(0, 2100, 3000);
        run(300, 2000, -1500, 1, 0);
        ck(m.press > 2900 && m.press < 3010, "squish of layer 1 without the levelling before it");
        m = keep; T = t0;
    }
    scr_push(&m, m.last_ms - 500, 9000, 4, 30);
    ck(m.g < 1000, "a reading from the past is dropped");
    /* nonsense must neither crash nor leave the canvas */
    for (int i = 0; i < 4000; i++) {
        double g = i % 50 == 7 ? 0.0 / (double)(i & 0) : (rnd(2000001) - 1000000) / (double)(1 + rnd(3000));
        T += (uint32_t)(i % 400 == 3 ? rnd(5000000) : rnd(300));
        scr_push(&m, T, g, rnd(14), rnd(5) ? rnd(100000) - 1 : -1);
        if (i % 40 == 0) { m.total = rnd(99999); draw(rnd(2)); }
    }
    ck(1, "random readings, gaps, phases and layer numbers");
    scr_reset(&m);
    for (T = 4294000000u; T < 4294900000u; T += 100) scr_push(&m, T, 1000, 4, 1);
    draw(1);
    ck(1, "end of the running time counter (49 days)");

    ck(touch(1, 100, 200, 0, 2) == 0 && ax == 100 && ay == 200 && ad == 1, "touch elsewhere reaches the app");
    ck(touch(0, -1, -1, 0, 2) == 0 && ad == 0, "and its end too");
    ck(touch(1, 360, 30, 0, 0) == 0 && ad == 1 && ay == 30, "no button drawn: the touch is the app's");
    touch(0, -1, -1, 0, 0);
    ck(touch(1, 250, 30, 0, 2) == 0 && !seen && ad == 0, "touch on our button: the app sees nothing");
    ck(touch(-1, 255, 32, 0, 2) == 0 && !seen, "nor the movement");
    ck(touch(0, -1, -1, 0, 2) == 1 && !seen, "end of it = tap on the button");
    ck(touch(1, 60, 300, 1, 1) == 0 && !seen, "view open: every touch is ours");
    ck(touch(0, -1, -1, 1, 1) == 2 && !seen, "marked as begun in the open view");
    ck(touch(1, -1, -1, 0, 2) == 0 && ad == 1 && ax == 60 && ay == 300, "same place again after closing: the app gets the position it missed");
    ck(touch(-1, 250, 30, 0, 2) == 0 && ay == 30, "a finger that slides onto the button stays the app's");
    ck(touch(0, -1, -1, 0, 2) == 0 && ad == 0, "released for the app");
    for (int i = 0; i < 20000; i++) {
        int d = rnd(3) - 1;
        touch(d, rnd(3) ? rnd(480) : -1, rnd(3) ? rnd(800) : -1, rnd(2), rnd(3));
        if (t.down && !t.mine && !ad) { ck(0, "app misses a touch"); break; }
        if (!t.down && ad) { ck(0, "app left with a stuck finger"); break; }
        if (seen && (ax != t.ax || ay != SCR_H - t.ay || t.ax != t.x)) { ck(0, "app has a wrong position"); break; }
    }
    ck(1, "20000 random touch frames");
    memset(&t, 0, sizeof t);
    ck(touch(1, 238, 782, 0, 1) == 0 && seen && t.y == 18 && ay == 782, "the first tap on the printer (raw y = 18) was at the bottom of the screen"); touch(0, -1, -1, 0, 1);
    memset(cv, 0, sizeof cv);
    ck(!scr_page(cv, SCR_W), "black screen is not the print page");
    ck(scr_place_free(cv, SCR_W, 1), "empty strip: room for the button");
    cv[30 * SCR_W + 352] = 0xffffffffu;
    ck(!scr_place_free(cv, SCR_W, 1), "something in the strip: no button");
    { static uint32_t p[SCR_W * SCR_H]; int half;       /* the rings of page 1 pulse and grow into the strip */
      for (int y = 0; y < SCR_BAR; y++) for (int x = 0; x < SCR_W; x++) { int d = (x - 239) * (x - 239) + (y - 223) * (y - 223); p[y * SCR_W + x] = d > 162 * 162 && d < 174 * 174 ? 0xff3d6d29u : 0xff000000u; }
      half = scr_place_free(p, SCR_W, 1); ck(half, "the growing rings in the strip: still room for the button");
      ck(!scr_place_free(p, SCR_W, 2), "but not on the other page");
      p[30 * SCR_W + 200] = 0xffffffffu; ck(!scr_place_free(p, SCR_W, 1), "white in the strip: no button"); }
    printf("%s\n", bad_n ? "FAILED" : "all ok");
    return bad_n != 0;
}
