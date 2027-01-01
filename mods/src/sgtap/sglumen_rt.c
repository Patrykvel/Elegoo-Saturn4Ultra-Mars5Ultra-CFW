/*
 * sglumen_rt.c - Hybrid CFWLUM runtime bridge + Virtual .goo in RAM + MULTI_SECTOR
 * (AA variant only, #included by sgtap.c after sglayer.c).
 *
 * Features:
 *   1. Virtual .goo in RAM (/tmp/sgweb/vgoo/): libsgtap presents *.lumen files in
 *      /media/mmcblk0p3/ and /media/sd* to chitu as *.lumen.goo backed by compact
 *      proxies generated lazily in tmpfs (zero proxy files written to eMMC or USB;
 *      works natively on read-only USB sticks; deleting from touchscreen deletes
 *      the real .lumen file directly).
 *   2. Out-of-process `/customer/mod/sglumen serve <path.lumen> --maxrun <SG_RLE_MAXRUN>`
 *      spawned from the writer tick (fork/vfork safe), pre-decoding layer N+1 during
 *      layer N exposure/peel.
 *   3. Race-free SPI injection via dsp_stream_raw(..., fan_first=0, reset=1) +
 *      sglayer_feed_raw() for Live Layer Preview & Dynamic Tilt Geometry Gate.
 *   4. MULTI_SECTOR single-vat sequential in-layer exposure: exposes sectors 0..K-1
 *      back-to-back within one layer via SG_MX_UVON + dsp_stream_raw (no redundant
 *      tilt peel between sectors on the same Z).
 *
 * Kill switch: /customer/mod/sglumen_disable
 * live.json key: "lumen":{...} (null when disabled / absent in AA=0 build)
 */
#include <sys/wait.h>
#include "sglumen/sglumen_goo.h"

#define LUM_BIN         "/customer/mod/sglumen"
#define LUM_DISABLE     "/customer/mod/sglumen_disable"
#define LUM_VGOO_DIR    "/tmp/sgweb/vgoo"
#define LUM_NEXT_RLE    "/tmp/sgweb/lumen_next.rle"
#define LUM_CUR_RLE     "/tmp/sgweb/lumen_cur.rle"
#define LUM_MAX_RLE_SZ  (12u << 20)
#define LUM_MAX_SEC     8
#define LUM_VMAP_MAX    16

typedef struct {
    int valid;
    int layer;
    int nsec;
    uint32_t exp_ms[LUM_MAX_SEC];
    uint8_t pwm[LUM_MAX_SEC];
} lum_plan_t;

static pthread_mutex_t lum_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t lum_vgoo_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile pid_t lum_tid;           /* injection thread tid (skip self-writes) */
static volatile int lum_injecting;       /* 1 while dsp_stream_raw() is running */
static int lum_inited;
static int lum_avail;
static int lum_vgoo_enabled(void)
{
    if (!lum_inited) {
        lum_inited = 1;
        lum_avail = (real_access && real_access(LUM_DISABLE, F_OK) == 0) ? 0 : 1;
    }
    return lum_avail;
}
static volatile int lum_arm_req;
static volatile int lum_active;
static volatile int lum_stop_req;
static int lum_thread_started;

static int lum_inburst;
static unsigned lum_burst_seq;
static unsigned lum_done_seq;
static uint64_t lum_burst_us;

static char lum_path[256];
static uint32_t lum_expect_fp;
static uint32_t lum_layers;
static uint32_t lum_ok_cnt;
static int lum_cur_layer = -1;
static int lum_exposed_layer = -1;
static int lum_predec_layer = -1;
static int lum_multi_armed;
static lum_plan_t lum_cur_plan;
static lum_plan_t lum_next_plan;
static char lum_crc_hex[16];
static char lum_err[96];

static pid_t lum_worker_pid = -1;
static int lum_to_fd = -1;
static int lum_from_fd = -1;
static uint8_t *lum_rle_buf;
static size_t lum_rle_cap;

/* Mapping from virtual tmpfs .goo path -> real .lumen path on eMMC/USB */
static struct {
    char vgoo[256];
    char real[256];
} lum_vmap[LUM_VMAP_MAX];
static int lum_vmap_next;

static uint32_t lum_fnv32(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        h ^= (uint8_t)s[i];
        h *= 16777619u;
    }
    return h;
}

static const char *lum_machine_str(void)
{
#if SG_LCD_W == 15120
    return "Elegoo Saturn 4 Ultra 16K";
#elif SG_LCD_W == 8520
    return "Elegoo Mars 5 Ultra";
#else
    return "Elegoo Saturn 4 Ultra";
#endif
}

static int lum_is_watched_dir(const char *path)
{
    if (!path) return 0;
    if (strcmp(path, "/media/mmcblk0p3") == 0 || strcmp(path, "/media/mmcblk0p3/") == 0)
        return 1;
    if (strncmp(path, "/media/sd", 9) == 0)
        return 1;
    return 0;
}

/* Check if `path` is a virtual `<watched_dir>/<name>.lumen.goo` backed by an existing `.lumen`.
 * Uses real_access() so it never recurses into sgtap's access() wrapper. */
static int sglumen_vgoo_match(const char *path, char *real_l, size_t rcap,
                              char *vgoo, size_t vcap)
{
    if (!lum_vgoo_enabled() || !path)
        return 0;
    if (strncmp(path, "/media/mmcblk0p3/", 17) != 0 && strncmp(path, "/media/sd", 9) != 0)
        return 0;
    size_t plen = strlen(path);
    if (plen < 11 || strcmp(path + plen - 10, ".lumen.goo") != 0)
        return 0;
    /* If a physical .lumen.goo already exists on disk, let chitu open it normally */
    if (real_access && real_access(path, F_OK) == 0)
        return 0;
    size_t stem = plen - 4;
    if (stem >= rcap)
        return 0;
    memcpy(real_l, path, stem);
    real_l[stem] = '\0';
    if (!real_access || real_access(real_l, R_OK) != 0)
        return 0;
    const char *slash = strrchr(path, '/');
    if (!slash)
        return 0;
    uint32_t dh = lum_fnv32(path, (size_t)(slash - path));
    int n = snprintf(vgoo, vcap, "%s/%08x_%s", LUM_VGOO_DIR, (unsigned)dh, slash + 1);
    if (n <= 0 || (size_t)n >= vcap)
        return 0;
    return 1;
}

static void lum_vmap_put(const char *vgoo, const char *real_l)
{
    for (int i = 0; i < LUM_VMAP_MAX; i++) {
        if (strcmp(lum_vmap[i].vgoo, vgoo) == 0) {
            snprintf(lum_vmap[i].real, sizeof lum_vmap[i].real, "%s", real_l);
            return;
        }
    }
    int idx = lum_vmap_next % LUM_VMAP_MAX;
    lum_vmap_next++;
    snprintf(lum_vmap[idx].vgoo, sizeof lum_vmap[idx].vgoo, "%s", vgoo);
    snprintf(lum_vmap[idx].real, sizeof lum_vmap[idx].real, "%s", real_l);
}

static int lum_vmap_find(const char *vgoo, char *out, size_t cap)
{
    int found = 0;
    pthread_mutex_lock(&lum_vgoo_lock);
    for (int i = 0; i < LUM_VMAP_MAX; i++) {
        if (lum_vmap[i].vgoo[0] && strcmp(lum_vmap[i].vgoo, vgoo) == 0) {
            snprintf(out, cap, "%s", lum_vmap[i].real);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&lum_vgoo_lock);
    return found;
}

/* Ensure virtual proxy exists in tmpfs (/tmp/sgweb/vgoo/...). Thread-safe. */
static int sglumen_vgoo_ensure(const char *real_l, const char *vgoo)
{
    pthread_mutex_lock(&lum_vgoo_lock);
    lum_vmap_put(vgoo, real_l);
    if (real_access && real_access(vgoo, R_OK) == 0) {
        pthread_mutex_unlock(&lum_vgoo_lock);
        return 0;
    }
    mkdir("/tmp/sgweb", 0755);
    mkdir(LUM_VGOO_DIR, 0755);
    if (!real_access || real_access(LUM_BIN, X_OK) != 0) {
        pthread_mutex_unlock(&lum_vgoo_lock);
        return -1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = real_open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) real_close(devnull);
        }
        execl(LUM_BIN, LUM_BIN, "proxy", real_l, vgoo, "--machine", lum_machine_str(), (char *)NULL);
        _exit(127);
    }
    int rc = -1;
    if (pid > 0) {
        int st = 0;
        if (waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0) {
            struct stat64 rs;
            if (real_xstat64 && real_xstat64(3 /* _STAT_VER_LINUX */, real_l, &rs) == 0) {
                struct timespec ts[2] = { rs.st_atim, rs.st_mtim };
                (void)utimensat(AT_FDCWD, vgoo, ts, 0);
            }
            rc = 0;
        }
    }
    pthread_mutex_unlock(&lum_vgoo_lock);
    return rc;
}

static void lum_set_err(const char *msg)
{
    pthread_mutex_lock(&lum_lock);
    snprintf(lum_err, sizeof lum_err, "%s", msg ? msg : "");
    pthread_mutex_unlock(&lum_lock);
}

static void lum_clean_tmp_rle(void)
{
    real_unlink ? (void)real_unlink(LUM_NEXT_RLE) : (void)unlink(LUM_NEXT_RLE);
    real_unlink ? (void)real_unlink(LUM_CUR_RLE) : (void)unlink(LUM_CUR_RLE);
    for (int k = 0; k < LUM_MAX_SEC; k++) {
        char p1[128], p2[128];
        snprintf(p1, sizeof p1, "%s.s%d", LUM_NEXT_RLE, k);
        snprintf(p2, sizeof p2, "%s.s%d", LUM_CUR_RLE, k);
        if (real_unlink) { real_unlink(p1); real_unlink(p2); }
        else { unlink(p1); unlink(p2); }
    }
}

static void lum_stop_worker(void)
{
    if (lum_to_fd >= 0) {
        static const char q[] = "QUIT\n";
        ssize_t unused = write(lum_to_fd, q, sizeof q - 1);
        (void)unused;
        close(lum_to_fd);
        lum_to_fd = -1;
    }
    if (lum_from_fd >= 0) {
        close(lum_from_fd);
        lum_from_fd = -1;
    }
    if (lum_worker_pid > 0) {
        int status = 0;
        for (int i = 0; i < 20; i++) {
            pid_t r = waitpid(lum_worker_pid, &status, WNOHANG);
            if (r == lum_worker_pid || r < 0)
                break;
            usleep(10000);
        }
        kill(lum_worker_pid, SIGTERM);
        waitpid(lum_worker_pid, &status, 0);
        lum_worker_pid = -1;
    }
    lum_clean_tmp_rle();
    sgla_on_lumen_end();
    pthread_mutex_lock(&lum_lock);
    lum_inburst = 0;
    lum_burst_seq = 0;
    lum_done_seq = 0;
    lum_burst_us = 0;
    pthread_mutex_unlock(&lum_lock);
    lum_predec_layer = -1;
    lum_cur_layer = -1;
    lum_exposed_layer = -1;
    lum_multi_armed = 0;
    memset(&lum_cur_plan, 0, sizeof lum_cur_plan);
    memset(&lum_next_plan, 0, sizeof lum_next_plan);
}

static int lum_read_line(int fd, char *buf, size_t cap, int timeout_ms)
{
    size_t n = 0;
    int waited = 0;
    while (n + 1 < cap) {
        char c;
        ssize_t r = read(fd, &c, 1);
        if (r == 1) {
            if (c == '\n') {
                buf[n] = '\0';
                return (int)n;
            }
            if (c != '\r')
                buf[n++] = c;
            continue;
        }
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (waited >= timeout_ms)
                return -2;
            usleep(5000);
            waited += 5;
            continue;
        }
        if (r < 0 && errno == EINTR)
            continue;
        return -1;
    }
    buf[n] = '\0';
    return (int)n;
}

static unsigned lum_parse_u32_adv(const char **pp)
{
    const char *p = *pp;
    unsigned v = 0;
    while (*p == ' ') p++;
    while (*p >= '0' && *p <= '9')
        v = v * 10u + (unsigned)(*p++ - '0');
    *pp = p;
    return v;
}

static int lum_start_worker(const char *path, uint32_t expect_fp)
{
    int p_in[2], p_out[2];
    char mr[8];
    if (!real_access || real_access(LUM_BIN, X_OK) != 0) {
        lum_set_err("sglumen helper missing");
        return -1;
    }
    if (pipe(p_in) != 0) {
        lum_set_err("pipe failed");
        return -1;
    }
    if (pipe(p_out) != 0) {
        close(p_in[0]); close(p_in[1]);
        lum_set_err("pipe failed");
        return -1;
    }
    snprintf(mr, sizeof mr, "%u", (unsigned)SG_RLE_MAXRUN);
    pid_t pid = fork();
    if (pid < 0) {
        close(p_in[0]); close(p_in[1]);
        close(p_out[0]); close(p_out[1]);
        lum_set_err("fork failed");
        return -1;
    }
    if (pid == 0) {
        dup2(p_in[0], STDIN_FILENO);
        dup2(p_out[1], STDOUT_FILENO);
        close(p_in[0]); close(p_in[1]);
        close(p_out[0]); close(p_out[1]);
        execl(LUM_BIN, LUM_BIN, "serve", path, "--maxrun", mr, (char *)NULL);
        _exit(127);
    }
    close(p_in[0]);
    close(p_out[1]);
    fcntl(p_out[0], F_SETFL, O_NONBLOCK);
    lum_worker_pid = pid;
    lum_to_fd = p_in[1];
    lum_from_fd = p_out[0];

    char line[256];
    int rl = lum_read_line(lum_from_fd, line, sizeof line, 5000);
    if (rl <= 0 || strncmp(line, "READY ", 6) != 0) {
        lum_set_err(rl > 0 ? line : "worker start timeout");
        lum_stop_worker();
        return -1;
    }
    const char *p = line + 6;
    unsigned w = lum_parse_u32_adv(&p);
    unsigned h = lum_parse_u32_adv(&p);
    unsigned lays = lum_parse_u32_adv(&p);
    while (*p == ' ') p++;
    if (w != SG_LCD_W || h != SG_LCD_H) {
        lum_set_err("LCD resolution mismatch");
        lum_stop_worker();
        return -1;
    }
    uint32_t got_fp = 0;
    for (int i = 0; i < 8 && p[i]; i++) {
        char c = p[i];
        uint32_t d = (c >= '0' && c <= '9') ? (uint32_t)(c - '0')
                   : (c >= 'a' && c <= 'f') ? (uint32_t)(c - 'a' + 10)
                   : (c >= 'A' && c <= 'F') ? (uint32_t)(c - 'A' + 10) : 0xFFu;
        if (d == 0xFFu) break;
        got_fp = (got_fp << 4) | d;
    }
    if (expect_fp != 0 && got_fp != expect_fp) {
        lum_set_err("lumen/proxy fingerprint mismatch");
        lum_stop_worker();
        return -1;
    }
    lum_layers = lays;
    snprintf(lum_crc_hex, sizeof lum_crc_hex, "%08x", got_fp);
    lum_set_err("");
    return 0;
}

static int lum_request_layer(uint32_t lidx, const char *out_path, lum_plan_t *plan, int timeout_ms)
{
    if (lum_to_fd < 0 || lum_from_fd < 0)
        return -1;
    char cmd[320];
    int clen = snprintf(cmd, sizeof cmd, "SECLAYER %u %s\n", (unsigned)lidx, out_path);
    if (clen <= 0 || write(lum_to_fd, cmd, (size_t)clen) != clen)
        return -1;
    char rep[320];
    int rl = lum_read_line(lum_from_fd, rep, sizeof rep, timeout_ms);
    if (rl <= 0) {
        lum_set_err("layer decode timeout");
        return -1;
    }
    memset(plan, 0, sizeof *plan);
    plan->layer = (int)lidx;
    if (strncmp(rep, "OK ", 3) == 0) {
        const char *p = rep + 3;
        (void)lum_parse_u32_adv(&p); /* lidx */
        (void)lum_parse_u32_adv(&p); /* bytes */
        (void)lum_parse_u32_adv(&p); /* lit */
        plan->exp_ms[0] = lum_parse_u32_adv(&p);
        unsigned pw = lum_parse_u32_adv(&p);
        plan->pwm[0] = (uint8_t)(pw > 255u ? 255u : pw);
        plan->nsec = 1;
        plan->valid = 1;
        return 0;
    }
    if (strncmp(rep, "MULTI ", 6) == 0) {
        const char *p = rep + 6;
        (void)lum_parse_u32_adv(&p); /* lidx */
        unsigned k = lum_parse_u32_adv(&p);
        if (k < 2u || k > LUM_MAX_SEC) {
            lum_set_err("bad multi-sector count");
            return -1;
        }
        for (unsigned i = 0; i < k; i++) {
            plan->exp_ms[i] = lum_parse_u32_adv(&p);
            if (*p == ':') p++;
            unsigned pw = lum_parse_u32_adv(&p);
            plan->pwm[i] = (uint8_t)(pw > 255u ? 255u : pw);
        }
        plan->nsec = (int)k;
        plan->valid = 1;
        return 0;
    }
    lum_set_err(rep);
    return -1;
}

static void sglumen_on_spi_write(const void *buf, size_t n)
{
    const uint8_t *b = (const uint8_t *)buf;
    if (!lum_active || n == 0 || (lum_tid && (pid_t)syscall(SYS_gettid) == lum_tid))
        return;
    pthread_mutex_lock(&lum_lock);
#if SG_SPI_RAW_STREAM
    if (n >= 0x400u) {
        lum_inburst = 1;
        lum_burst_us = now_us();
    } else if (lum_inburst && n == 2 && b[0] == 0xfeu &&
               (b[1] == 0x08u || b[1] == 0x00u || b[1] == 0xfdu)) {
        lum_inburst = 0;
        lum_burst_seq++;
    }
#else
    if (b[0] == 0x3cu && (n >= 0x400u || (lum_inburst && n > 1u))) {
        lum_inburst = 1;
        lum_burst_us = now_us();
    } else if (lum_inburst && (b[0] == 0x4cu || b[0] == 0x29u || b[0] == 0x28u ||
                               b[0] == 0x2au || b[0] == 0x2cu)) {
        lum_inburst = 0;
        lum_burst_seq++;
    }
#endif
    pthread_mutex_unlock(&lum_lock);
}

static int sglumen_busy_wait(void)
{
    return lum_injecting ? 1 : 0;
}

static int lum_inject_file(const char *rle_path, int feed_preview)
{
    int fd = real_open(rle_path, O_RDONLY);
    if (fd < 0)
        return -1;
    off_t sz = lseek(fd, 0, SEEK_END);
    if (sz <= 0 || (size_t)sz > LUM_MAX_RLE_SZ) {
        real_close(fd);
        return -1;
    }
    if ((size_t)sz > lum_rle_cap) {
        size_t ncap = (size_t)sz + 65536u;
        uint8_t *nb = (uint8_t *)realloc(lum_rle_buf, ncap);
        if (!nb) {
            real_close(fd);
            lum_set_err("oom reading rle");
            return -1;
        }
        lum_rle_buf = nb;
        lum_rle_cap = ncap;
    }
    lseek(fd, 0, SEEK_SET);
    size_t got = 0;
    while (got < (size_t)sz) {
        ssize_t r = real_read(fd, lum_rle_buf + got, (size_t)sz - got);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            real_close(fd);
            return -1;
        }
        got += (size_t)r;
    }
    real_close(fd);

    lum_injecting = 1;
    lum_tid = (pid_t)syscall(SYS_gettid);
    int err = dsp_stream_raw(lum_rle_buf, got, 0, 1); /* fan_first=0: never override sgfan.c */
    lum_tid = 0;
    lum_injecting = 0;
    if (err != 0) {
        lum_set_err("SPI inject failed");
        return -1;
    }
    if (feed_preview)
        sglayer_feed_raw(lum_rle_buf, got);
    return 0;
}

/* Sequential in-layer MULTI_SECTOR exposure (same safety rules as sgmx.c) */
static void lum_run_multi(uintptr_t P)
{
    if (SG_READONLY || !mx_uvcode_ok() || lum_cur_plan.nsec < 2)
        return;
    void (*uvon)(int, int) = (void (*)(int, int))(uintptr_t)SG_MX_UVON;
    for (int s = 0; s < lum_cur_plan.nsec; s++) {
        if (s > 0) {
            char spath[128];
            uvon(1, 0); /* UV off during LCD swap */
            snprintf(spath, sizeof spath, "%s.s%d", LUM_CUR_RLE, s);
            if (lum_inject_file(spath, 0) != 0 || !HB(P + SG_PO_FLAG)) {
                uvon(1, 0);
                HF(P + SG_PO_EXPO) = 0.0f;
                return;
            }
            uvon(2, (int)lum_cur_plan.pwm[s]);
        }
        uint64_t dead = now_us() + (uint64_t)lum_cur_plan.exp_ms[s] * 1000u;
        while (now_us() < dead) {
            if (!HW(SG_PPTR) || !HB(P + SG_PO_FLAG)) {
                uvon(1, 0);
                return;
            }
            usleep(5000);
        }
    }
    uvon(1, 0);
    HF(P + SG_PO_EXPO) = 0.0f;
    __sync_synchronize();
}

static int lum_promote_next(void)
{
    if (lum_next_plan.nsec <= 1)
        return rename(LUM_NEXT_RLE, LUM_CUR_RLE) == 0 ? 0 : -1;
    for (int k = 0; k < lum_next_plan.nsec; k++) {
        char src[128], dst[128];
        snprintf(src, sizeof src, "%s.s%d", LUM_NEXT_RLE, k);
        snprintf(dst, sizeof dst, "%s.s%d", LUM_CUR_RLE, k);
        if (rename(src, dst) != 0)
            return -1;
    }
    return 0;
}

static void *lum_thread_fn(void *arg)
{
    uint64_t null_since = 0;
    (void)arg;
    for (;;) {
        if (lum_stop_req) {
            lum_stop_req = 0;
            lum_stop_worker();
            lum_active = 0;
            null_since = 0;
        }
        if (lum_arm_req) {
            char pbuf[256];
            uint32_t fp;
            pthread_mutex_lock(&lum_lock);
            snprintf(pbuf, sizeof pbuf, "%s", lum_path);
            fp = lum_expect_fp;
            lum_arm_req = 0;
            pthread_mutex_unlock(&lum_lock);
            lum_stop_worker();
            lum_ok_cnt = 0;
            null_since = 0;
            if (lum_start_worker(pbuf, fp) == 0) {
                int bot = 0, tr = 0;
                uintptr_t P0 = HW(SG_PPTR);
                if (P0 && !(P0 & 3u))
                    sgexpo_eff_layers(P0, &bot, &tr);
                sgla_on_lumen_start(pbuf, lum_layers, (uint32_t)(bot > 0 ? bot : 0),
                                    (uint32_t)(tr > 0 ? tr : 0));
                lum_active = 1;
                if (lum_layers > 0 && lum_request_layer(0, LUM_NEXT_RLE, &lum_next_plan, 10000) == 0) {
                    lum_predec_layer = 0;
                    sgla_feed_lumen_file(0u, LUM_NEXT_RLE, lum_next_plan.nsec, lum_next_plan.exp_ms);
                }
            } else {
                lum_active = 0;
            }
        }
        if (lum_active) {
            uintptr_t P = HW(SG_PPTR);
            if (!P || (P & 3)) {
                uint64_t now = now_us();
                if (!null_since) {
                    null_since = now;
                } else if (now - null_since >= 500000u) {
                    lum_stop_worker();
                    lum_active = 0;
                    null_since = 0;
                }
            } else {
                unsigned bseq;
                int inb;
                int app_layer = (int)HI(P + SG_PO_LAYER);
                int exposing = (int)HB(P + SG_PO_FLAG);
                null_since = 0;
                if (exposing && lum_cur_layer >= 0) {
                    lum_exposed_layer = lum_cur_layer;
                    if (lum_multi_armed && lum_cur_plan.valid && lum_cur_plan.layer == lum_cur_layer) {
                        lum_multi_armed = 0;
                        lum_run_multi(P);
                    }
                }

                pthread_mutex_lock(&lum_lock);
                if (lum_inburst && now_us() - lum_burst_us > 80000u) {
                    lum_inburst = 0;
                    lum_burst_seq++;
                }
                bseq = lum_burst_seq;
                inb = lum_inburst;
                pthread_mutex_unlock(&lum_lock);

                int target = -1;
                if (bseq != lum_done_seq) {
                    lum_done_seq = bseq;
                    if (lum_cur_layer < 0)
                        target = (app_layer >= 0) ? app_layer : 0;
                    else if (lum_exposed_layer < lum_cur_layer)
                        target = lum_cur_layer;
                    else if (app_layer > lum_cur_layer)
                        target = app_layer;
                    else
                        target = lum_cur_layer + 1;
                } else if (!inb && !exposing && lum_cur_layer < 0) {
                    target = (app_layer >= 0) ? app_layer : 0;
                } else if (!inb && !exposing && app_layer > lum_cur_layer) {
                    target = app_layer;
                }

                if (target >= 0 && (uint32_t)target < lum_layers) {
                    int ready = 0;
                    if (lum_predec_layer == target && lum_promote_next() == 0) {
                        lum_cur_plan = lum_next_plan;
                        lum_predec_layer = -1;
                        ready = 1;
                    } else if (lum_cur_layer == target && lum_cur_plan.valid) {
                        ready = 1;
                    } else if (lum_request_layer((uint32_t)target, LUM_CUR_RLE, &lum_cur_plan, 10000) == 0) {
                        sgla_feed_lumen_file((uint32_t)target, LUM_CUR_RLE, lum_cur_plan.nsec, lum_cur_plan.exp_ms);
                        ready = 1;
                    }
                    if (ready) {
                        char inj[128];
                        if (lum_cur_plan.nsec >= 2)
                            snprintf(inj, sizeof inj, "%s.s0", LUM_CUR_RLE);
                        else
                            snprintf(inj, sizeof inj, "%s", LUM_CUR_RLE);
                        if (lum_inject_file(inj, 1) == 0) {
                            lum_cur_layer = target;
                            lum_ok_cnt++;
                            if (lum_cur_plan.nsec >= 2 && !SG_READONLY && !sgcpl_is_active()) {
                                double tot_ms = 0.0;
                                for (int s = 0; s < lum_cur_plan.nsec; s++)
                                    tot_ms += (double)lum_cur_plan.exp_ms[s];
                                tot_ms += (double)(lum_cur_plan.nsec - 1) * 3000.0 + 1000.0;
                                HF(P + SG_PO_EXPO) = (float)tot_ms;
                                HF(P + SG_PO_UV) = (float)lum_cur_plan.pwm[0];
                                __sync_synchronize();
                                lum_multi_armed = 1;
                            } else {
                                lum_multi_armed = 0;
                            }
                            uint32_t next_l = (uint32_t)target + 1u;
                            if (next_l < lum_layers && lum_predec_layer != (int)next_l &&
                                lum_request_layer(next_l, LUM_NEXT_RLE, &lum_next_plan, 10000) == 0) {
                                lum_predec_layer = (int)next_l;
                                sgla_feed_lumen_file(next_l, LUM_NEXT_RLE, lum_next_plan.nsec, lum_next_plan.exp_ms);
                            }
                        }
                    }
                }
            }
        }
        usleep(lum_active ? (sgcpl_is_active() ? 10000 : 2000) : 100000);
    }
    return NULL;
}

static void sglumen_init(void)
{
    (void)lum_vgoo_enabled();
}

/* Called from sglog.c csv_open() when chitu starts printing `path`. */
static void sglumen_on_print_file(const char *path)
{
    if (!lum_avail || !path || !*path)
        return;
    size_t plen = strlen(path);
    if (plen < 11 || strcmp(path + plen - 10, ".lumen.goo") != 0) {
        if (lum_active)
            lum_stop_req = 1;
        return;
    }
    /* Resolve either virtual /tmp/sgweb/vgoo/... or physical <dir>/<stem>.lumen.goo */
    char lpath[256], vgoo[256];
    const char *hdr_path = path;
    if (strncmp(path, LUM_VGOO_DIR "/", strlen(LUM_VGOO_DIR) + 1) == 0) {
        if (!lum_vmap_find(path, lpath, sizeof lpath))
            return;
    } else if (sglumen_vgoo_match(path, lpath, sizeof lpath, vgoo, sizeof vgoo)) {
        if (sglumen_vgoo_ensure(lpath, vgoo) != 0)
            return;
        hdr_path = vgoo;
    } else {
        size_t stem = plen - 4;
        if (stem >= sizeof lpath) return;
        memcpy(lpath, path, stem);
        lpath[stem] = '\0';
        if (!real_access || real_access(lpath, R_OK) != 0) {
            lum_set_err("companion .lumen file not found");
            return;
        }
    }

    int fd = real_open(hdr_path, O_RDONLY);
    if (fd < 0)
        return;
    uint8_t hdr[0x44];
    ssize_t r = real_read(fd, hdr, sizeof hdr);
    real_close(fd);
    uint32_t fp = 0;
    if (r < (ssize_t)sizeof hdr || !sgl_goo_parse_cfwlum(hdr, (size_t)r, &fp))
        return;

    pthread_mutex_lock(&lum_lock);
    snprintf(lum_path, sizeof lum_path, "%s", lpath);
    lum_expect_fp = fp;
    lum_arm_req = 1;
    pthread_mutex_unlock(&lum_lock);
}

static void sglumen_tick(void)
{
    if (!lum_avail || lum_thread_started || !is_owner())
        return;
    if (!lum_arm_req)
        return;
    pthread_t th;
    if (pthread_create(&th, NULL, lum_thread_fn, NULL) == 0) {
        pthread_detach(th);
        lum_thread_started = 1;
    }
}

static int sglumen_json(char *buf, size_t len)
{
    if (!lum_avail)
        return snprintf(buf, len, ",\"lumen\":null");
    char eb[96], cb[16];
    pthread_mutex_lock(&lum_lock);
    snprintf(eb, sizeof eb, "%s", lum_err);
    snprintf(cb, sizeof cb, "%s", lum_crc_hex);
    pthread_mutex_unlock(&lum_lock);
    return snprintf(buf, len,
                    ",\"lumen\":{\"active\":%d,\"layer\":%d,\"layers\":%u,"
                    "\"ok\":%u,\"nsec\":%d,\"crc\":\"%s\",\"err\":\"%s\"}",
                    lum_active, lum_cur_layer, (unsigned)lum_layers,
                    (unsigned)lum_ok_cnt, lum_cur_plan.nsec, cb, eb);
}
