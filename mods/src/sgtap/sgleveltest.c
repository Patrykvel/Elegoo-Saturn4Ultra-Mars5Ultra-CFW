/*
 * sgleveltest.c - host test of the sglevel.c probe state machine (lift height between points).
 *   gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined -o /tmp/sgleveltest mods/src/sgtap/sgleveltest.c && /tmp/sgleveltest
 * Simulates the Z axis at 20 Hz (each move runs at its commanded speed) and a rigid puck under the plate.
 */
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SG_READONLY 0
#define SG_GAUGE_CS1237 1
#ifndef SG_Z_MAX_MM
#define SG_Z_MAX_MM 165.0
#endif
#define H_PSTATE 0
#define HW(x) 0
#define Z_MOVE sim_move
#define Z_STOP sim_stop

static char sg_csvdir[64];
static int vat_ok = 1, h_ok = 1, in_chitu = 1, s_active, wt_busy, vat_busy, mix_ph, z_st;
static volatile int lvl_busy;
static unsigned lg_z_trig, lg_z_idle;

static double sim_z, sim_tgt, sim_spd, sim_contact, sim_t, sim_max_down;
static int sim_run;

static void sim_move(int a, int b, float mm, float spd)
{
    (void)a; (void)b;
    sim_tgt = mm; sim_spd = spd; sim_run = 1;
}
static void sim_stop(int a) { (void)a; sim_run = 0; }
static uint64_t mono_raw_ms(void) { return 1000u + (uint64_t)(sim_t * 1000.0 + 0.5); }
static int vat_z_mm(double *z) { *z = sim_z; return 1; }
static int vat_force_g(double *g) { *g = 500.0 + (sim_z < sim_contact ? (sim_contact - sim_z) * 5000.0 : 0.0); return 1; }
static void vat_load_base(double *z, int *n) { *z = 0.0; *n = 5; }
static const char *z_why_not(int down, double *pos) { (void)down; *pos = sim_z; return NULL; }
static int read_small(const char *p, char *b, size_t n) { (void)p; (void)b; (void)n; return -1; }
static int write_small(const char *p, const char *b, int n) { (void)p; (void)b; (void)n; return 1; }
static int parse_nums(const char *p, double *v, int max) /* same rules as sgwait.c */
{
    int n = 0;
    for (; n < max; n++) {
        while (*p == ' ') p++;
        if ((*p < '0' || *p > '9') && *p != '.') break;
        char *e;
        v[n] = strtod(p, &e);
        p = e;
    }
    while (*p == ' ') p++;
    return *p ? -1 : n;
}

#include "sglevel.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Runs one command to the end; returns the simulated seconds, -1 = refused, -2 = never finished */
static double run(const char *cmd, double contact)
{
    char res[160];
    double t0 = sim_t;
    int lifting = 0;
    sim_contact = contact;
    sim_max_down = 0.0;
    sglevel_cmd(cmd, res, sizeof res);
    if (strncmp(res, "ok", 2) != 0)
        return -1.0;
    for (int i = 0; i < 20 * 200; i++) {
        sim_t += 0.05;
        if (sim_run) {
            double z0 = sim_z, d = sim_spd * 0.05;
            if (sim_tgt > sim_z) sim_z = sim_z + d < sim_tgt ? sim_z + d : sim_tgt;
            else                 sim_z = sim_z - d > sim_tgt ? sim_z - d : sim_tgt;
            if (sim_z == sim_tgt) { sim_run = 0; lg_z_idle++; }
            if (lifting && z0 - sim_z > sim_max_down) sim_max_down = z0 - sim_z;
        }
        sglevel_idle(mono_raw_ms());
        lifting = lvl.st == LVL_LIFT;
        if (!lvl_busy)
            return sim_t - t0;
    }
    return -2.0;
}

static double five_points(int lift)
{
    static const double puck[4] = { 5.45, 5.60, 5.52, 5.38 };
    char c[64];
    double sum = 0.0, t;
    sim_z = 100.0;
    snprintf(c, sizeof c, "center 150 %d", lift);
    t = run(c, 5.50);
    CHECK(t > 0, "center %d: %.1f", lift, t);
    sum += t;
    for (int i = 0; i < 4; i++) {
        snprintf(c, sizeof c, "corner %d 150 %d", i, lift);
        t = run(c, puck[i]);
        CHECK(t > 0 && !lvl.err[0], "corner %d: %.1f %s", i, t, lvl.err);
        CHECK(sim_z > lift - 0.01 && sim_z < lift + 0.01, "lift %d ended at %.2f", lift, sim_z);
        CHECK(lvl.has_k[i] && lvl.z_k[i] < puck[i] && lvl.z_k[i] > puck[i] - 0.06, "corner %d z %.3f", i, lvl.z_k[i]);
        sum += t;
    }
    return sum;
}

int main(void)
{
    char res[160];
    double zk100[4], t100, t60, t40;
    sglevel_init();

    /* Old commands keep the 100 mm lift */
    sim_z = 100.0;
    CHECK(run("center", 5.5) > 0 && sim_z == 100.0, "default lift z=%.2f", sim_z);
    CHECK(run("corner 0 150", 5.5) > 0 && sim_z == 100.0, "default corner lift z=%.2f", sim_z);

    /* 40 / 60 / 100 mm: same readings, less travel */
    t100 = five_points(100);
    memcpy(zk100, lvl.z_k, sizeof zk100);
    t60 = five_points(60);
    for (int i = 0; i < 4; i++)
        CHECK(lvl.z_k[i] - zk100[i] < 0.02 && zk100[i] - lvl.z_k[i] < 0.02, "60 mm reading differs");
    t40 = five_points(40);
    for (int i = 0; i < 4; i++)
        CHECK(lvl.z_k[i] - zk100[i] < 0.02 && zk100[i] - lvl.z_k[i] < 0.02, "40 mm reading differs");
    CHECK(t40 < t60 && t60 < t100, "times %.0f %.0f %.0f", t40, t60, t100);
    printf("5 points: 100 mm %.0f s, 60 mm %.0f s, 40 mm %.0f s\n", t100, t60, t40);

    /* The next command without a height goes back to 100 mm */
    CHECK(run("corner 1 150", 5.5) > 0 && sim_z == 100.0, "lift height leaked: z=%.2f", sim_z);

    /* Missing puck: still lifts to the chosen height, no reading */
    lvl.has_k[2] = 0;
    CHECK(run("corner 2 150 40", -50.0) > 0 && lvl.err[0] && !lvl.has_k[2] && sim_z == 40.0, "missing puck z=%.2f", sim_z);

    /* Contact far above the puck (an object under the plate): the lift must never press down */
    sim_z = 100.0;
    CHECK(run("corner 3 150 40", 62.0) > 0, "high contact did not finish");
    CHECK(sim_max_down < 0.001 && sim_z > 62.0 + 25.0, "lift after high contact: z=%.2f down=%.2f", sim_z, sim_max_down);
    sim_z = SG_Z_MAX_MM;
    CHECK(run("center 150 40", SG_Z_MAX_MM - 5.0) > 0, "top contact did not finish");
    CHECK(sim_max_down < 0.001, "lift after top contact went down %.2f", sim_max_down);

    /* Out-of-range heights are refused and nothing moves */
    sim_z = 100.0;
    CHECK(run("center 150 39", 5.5) == -1.0, "39 accepted");
    CHECK(run("corner 0 150 101", 5.5) == -1.0, "101 accepted");
    CHECK(run("corner 0 150 0", 5.5) == -1.0, "0 accepted");
    CHECK(run("paper 150 40", 5.5) == -1.0, "paper took a height");
    CHECK(sim_z == 100.0 && !lvl_busy, "moved after a refused command");

    /* Paper check still stays at contact */
    CHECK(run("paper 150", 0.2) > 0 && sim_z < 0.2, "paper z=%.2f", sim_z);
    CHECK(sglevel_json(res, 0) > 0, "json");
    printf(fails ? "%d FAILED\n" : "sgleveltest: all passed\n", fails);
    return fails != 0;
}
