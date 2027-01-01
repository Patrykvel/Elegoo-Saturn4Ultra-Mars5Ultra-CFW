/*
 * sgzlift.c - Z single rise: the plate rises the whole layer step at once, together with the tilt return, at a real speed.
 * #included by sgtap.c after sgexpo.c; run from sgwait.c's 20 Hz wait thread (sgzl_step / sgzl_idle).
 *
 * Stock sequence per layer (e.g. 0.2 mm layers, sync_mode 1): tilt up -> Z +lift_distance (0.05 mm, with the tilt return)
 * -> rest_time_after_lift -> at the next layer start a SECOND Z move to that layer's drop_position (+0.15 mm), and the wait
 * after retract starts only when it ends. Both Z moves run at Z initial speed (0.05 mm/s), costing 1.0 s + 3.0 s.
 *
 * Writing P+ZL_LIFTP = drop_position + layer_step and P+ZL_LSPD = z_lift_speed during the layer's wait/exposure merges
 * both Z moves into a single rise during the tilt return. Offsets are derived from SG_PO_ZT (portable across all 6 targets).
 * Settings: <csvdir>/ZLIFT "ON SPEED" (default 1 1.0; command "zlift on|off", "zlift speed X" 0.05-5 mm/s, "zlift ON SPEED").
 * Kill switch: /customer/mod/sgzl_disable. Data: live.json "zl".
 */
#define ZL_LIFTP   (SG_PO_ZT - 0x08)
#define ZL_LIFTP2  (SG_PO_ZT - 0x04)
#define ZL_DROPP   (SG_PO_ZT)
#define ZL_LDIST   (SG_PO_ZT + 0x08)
#define ZL_LSPD    (SG_PO_ZT + 0x18)
#define ZL_LSPD2   (SG_PO_ZT + 0x1c)
#define ZL_FILE    "ZLIFT"
#define ZL_SPD_MIN 0.05
#define ZL_SPD_MAX 5.0

static int zl_ok;
static volatile int zl_on = 1;
static volatile double zl_speed = 1.0;
static struct {
    int cur_layer, done_layer;       /* the layer being tracked / the layer the write was made (or decided) for */
    int prev_layer;
    float cur_drop, prev_drop;
    int n_ok, n_skip, last_layer;    /* layers changed / not changed (job), the last changed layer */
    float last_step, last_lift;      /* its step and the lift_position written (mm) */
    int why;                         /* reason of the last skip: 1 bottom 2 no step 3 block 4 step<=lift 5 step>max 6 off */
    int idle_n;
} zl = {.cur_layer = -1, .done_layer = -1, .prev_layer = -1, .last_layer = -1};

static void zl_save(void)
{
    char path[160], line[64];
    int n = snprintf(line, sizeof line, "%d %g\n", zl_on, zl_speed);
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, ZL_FILE);
    write_small(path, line, n);
}

static void zl_reset_job(void)
{
    zl.cur_layer = zl.done_layer = zl.prev_layer = zl.last_layer = -1;
    zl.n_ok = zl.n_skip = zl.why = 0;
    zl.last_step = zl.last_lift = 0;
}

/* the wait thread, every 50 ms while a job runs */
static void sgzl_step(uintptr_t P, uint64_t now_ms)
{
    int layer, st, flag;
    (void)now_ms;
    if (!zl_ok)
        return;
    zl.idle_n = 0;
    layer = HI(P + W_LAYER);
    if (zl.cur_layer > 1 && layer < zl.cur_layer - 1)        /* a new job without P going to 0 */
        zl_reset_job();
    st = HB(P + W_STATE);
    flag = HB(P + E_FLAG);
    if (!(st == 2 || flag == 1))                              /* the layer's block is loaded for sure from wait-after-retract on */
        return;
    if (layer != zl.cur_layer) {                              /* first sight of this layer */
        zl.prev_layer = zl.cur_layer;
        zl.prev_drop = zl.cur_drop;
        zl.cur_layer = layer;
        zl.cur_drop = HF(P + ZL_DROPP);
    }
    if (zl.done_layer == layer)
        return;
    zl.done_layer = layer;
    {
        float drop = zl.cur_drop, lift = HF(P + ZL_LIFTP), ld = HF(P + ZL_LDIST), step = 0;
        int bot = 0, tr = 0;
        sgexpo_eff_layers(P, &bot, &tr);
        int why = 0;
        if (!zl_on || SG_READONLY)
            why = 6;
        else if (layer < bot + tr)
            why = 1;
        else if (zl.prev_layer != layer - 1 || !(zl.prev_drop > 0 || zl.prev_drop <= 0))
            why = 2;
        else {
            step = drop - zl.prev_drop;
            if (!(step > 0.004f))
                why = 2;
            else if (HF(P + ZL_LIFTP2) != 0.0f || HF(P + ZL_LSPD2) != 0.0f || !(ld > 0.0f) || lift < drop ||
                     lift - (drop + ld) > 0.005f || lift - (drop + ld) < -0.005f)
                why = 3;
            else if (!(step > ld + 0.002f))
                why = 4;
            else if (step > 0.6f)
                why = 5;
        }
        if (why) {
            zl.n_skip++;
            zl.why = why;
            return;
        }
        HF(P + ZL_LIFTP) = drop + step;                       /* aligned float stores; app reads them when exposure ends */
        HF(P + ZL_LSPD) = (float)zl_speed;
        zl.n_ok++;
        zl.last_layer = layer;
        zl.last_step = step;
        zl.last_lift = drop + step;
    }
}

#if SG_HAS_CPL
/* Compute Z single-rise target natively for CPL STAGE3 without mutating P+ZL_LIFTP/ZL_LSPD. */
static void __attribute__((unused)) sgzl_cpl_adjust(uintptr_t P, int layer, double *z_dst, double *z_spd)
{
    float drop, lift, ld, step = 0.0f;
    int bot = 0, tr = 0, why = 0;
    if (!zl_ok || !P || (P & 3u) || !z_dst || !z_spd)
        return;
    zl.idle_n = 0;
    if (zl.cur_layer > 1 && layer < zl.cur_layer - 1)
        zl_reset_job();
    if (layer != zl.cur_layer) {
        zl.prev_layer = zl.cur_layer;
        zl.prev_drop = zl.cur_drop;
        zl.cur_layer = layer;
        zl.cur_drop = HF(P + ZL_DROPP);
    }
    if (zl.done_layer == layer)
        return;
    zl.done_layer = layer;
    drop = zl.cur_drop;
    lift = HF(P + ZL_LIFTP);
    ld = HF(P + ZL_LDIST);
    sgexpo_eff_layers(P, &bot, &tr);
    if (!zl_on || SG_READONLY)
        why = 6;
    else if (layer < bot + tr)
        why = 1;
    else if (zl.prev_layer != layer - 1 || !(zl.prev_drop > 0.0f || zl.prev_drop <= 0.0f))
        why = 2;
    else {
        step = drop - zl.prev_drop;
        if (!(step > 0.004f))
            why = 2;
        else if (HF(P + ZL_LIFTP2) != 0.0f || HF(P + ZL_LSPD2) != 0.0f || !(ld > 0.0f) || lift < drop ||
                 lift - (drop + ld) > 0.005f || lift - (drop + ld) < -0.005f)
            why = 3;
        else if (!(step > ld + 0.002f))
            why = 4;
        else if (step > 0.6f)
            why = 5;
    }
    if (why) {
        zl.n_skip++;
        zl.why = why;
        return;
    }
    *z_dst = (double)(drop + step);
    *z_spd = zl_speed;
    zl.n_ok++;
    zl.last_layer = layer;
    zl.last_step = step;
    zl.last_lift = drop + step;
}
#endif

/* every 50 ms from the wait thread while P is 0 */
static void sgzl_idle(uint64_t now_ms)
{
    (void)now_ms;
    if (!zl_ok)
        return;
    if (++zl.idle_n == 60)                                    /* 3 s without a print job */
        zl_reset_job();
}

static void sgzl_init(void)
{
    char path[160], buf[64];
    double v[2];
    if (!w_ok || access("/customer/mod/sgzl_disable", F_OK) == 0)
        return;
    for (unsigned i = 0; i < sizeof zl_sig_target / sizeof zl_sig_target[0]; i++)
        if (HW(zl_sig_target[i].a) != zl_sig_target[i].w)
            return;
    snprintf(path, sizeof path, "%s/%s", sg_csvdir, ZL_FILE);
    if (read_small(path, buf, sizeof buf) > 0 && parse_nums(buf, v, 2) == 2 && v[1] >= ZL_SPD_MIN && v[1] <= ZL_SPD_MAX) {
        zl_on = v[0] != 0;
        zl_speed = v[1];
    }
    zl_ok = 1;
}

/* "zlift on" | "zlift off" | "zlift speed X" | "zlift ON SPEED" (speed 0.05-5 mm/s); takes effect from next layer, saved */
static void sgzl_cmd(const char *c, char *res, size_t len)
{
    double v[2];
    int on = zl_on;
    double sp = zl_speed;
    if (SG_READONLY) {
        snprintf(res, len, "error: read-only test build");
        return;
    }
    if (!zl_ok) {
        snprintf(res, len, "error: Z single rise not available (unknown app version, disabled, or the library is not loaded yet)");
        return;
    }
    while (*c == ' ')
        c++;
    if (strncmp(c, "on", 2) == 0 && (c[2] == 0 || c[2] == '\n' || c[2] == '\r')) {
        on = 1;
    } else if (strncmp(c, "off", 3) == 0) {
        on = 0;
    } else if (strncmp(c, "speed ", 6) == 0) {
        if (parse_nums(c + 6, v, 1) != 1) {
            snprintf(res, len, "error: bad zlift command");
            return;
        }
        sp = v[0];
    } else if (parse_nums(c, v, 2) == 2) {
        on = v[0] != 0;
        sp = v[1];
    } else {
        snprintf(res, len, "error: bad zlift command");
        return;
    }
    if (!(sp >= ZL_SPD_MIN && sp <= ZL_SPD_MAX)) {
        snprintf(res, len, "error: Z lift speed out of range (0.05-5 mm/s)");
        return;
    }
    zl_on = on;
    zl_speed = sp;
    zl_save();
}

static int sgzl_json(char *buf, size_t len)
{
    if (!zl_ok)
        return snprintf(buf, len, ",\"zl\":null");
    return snprintf(buf, len, ",\"zl\":{\"on\":%d,\"spd\":%g,\"n\":%d,\"skip\":%d,\"why\":%d,\"layer\":%d,\"step\":%.3f,\"lift\":%.3f}",
                    zl_on, zl_speed, zl.n_ok, zl.n_skip, zl.why, zl.last_layer, zl.last_step, zl.last_lift);
}
