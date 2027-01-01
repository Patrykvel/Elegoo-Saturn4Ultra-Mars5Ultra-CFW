/*
 * sglookahead_rt.c - Shadow-mode lookahead runtime for .goo V3.0 and .lumen (single-sector
 * & MULTI_SECTOR) prints. #included by sgtap.c after sglayer.c and before sglumen_rt.c.
 *
 * Behavior (Etap 1 — strictly shadow-only, zero changes to Tilt/Wait/Lift/UV):
 *   - .goo prints: spawns a detached low-priority worker thread (nice(15), 128 KB stack)
 *     that scans layers [cur .. cur+SGLA_AHEAD] via sglookahead.h into la_ring[16].
 *     Allocates sgla_ctx_t (~174 KB) ONLY during active .goo print; closes FD and frees
 *     immediately on completion or session_end (never blocks USB unmount).
 *   - .lumen prints: fed directly by sglumen_rt.c right after `sglumen serve` decodes
 *     a single-sector or MULTI_SECTOR layer into /tmp/sgweb/lumen_*.rle.
 *   - Shadow parity check: compares decoded file/lumen geometry (cm2, ymax) against
 *     sglayer_geom_ex(&spig, 0) during active UV exposure.
 *
 * Kill switch: /customer/mod/sgla_disable
 * live.json key: "la" (null when disabled, omitted when idle with no checks yet)
 */
#ifdef SGTAP_AA
#include <signal.h>
#include <sys/wait.h>
#endif
#include "sglookahead.h"

#define LA_DISABLE       "/customer/mod/sgla_disable"
#define LA_SRC_NONE      0
#define LA_SRC_GOO       1
#define LA_SRC_LUMEN     2
#define LA_SRC_CTB       3
#define LA_MAX_LUM_SZ    (12u << 20)
#ifdef SGTAP_AA
#define LA_LUM_BIN       "/customer/mod/sglumen"
#define LA_LUM_TMP       "/tmp/sgweb/la_lum.rle"
#endif

static pthread_mutex_t la_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  la_cond = PTHREAD_COND_INITIALIZER;

static int la_inited;
static int la_avail;
static int la_thread_started;

static sgla_layer_t   la_ring[SGLA_RING_CAP];
static sgla_goo_hdr_t la_hdr;
static sgla_ctb_hdr_t la_ctb_hdr;
static sgla_window_t  la_win;

static int      la_src;                 /* LA_SRC_* */
static int      la_active;
static int      la_arm_req;
static int      la_arm_ctb_req;
static int      la_arm_lum_req;
static int      la_stop_req;
static char     la_path[256];
static int      la_goo_fd = -1;
#ifdef SGTAP_AA
static pid_t    la_lum_pid = -1;
static int      la_lum_to_fd = -1;
static int      la_lum_from_fd = -1;
#endif
static uint64_t la_file_size;
static uint64_t la_next_off;
static int      la_scanned = -1;
static int      la_cur_layer = -1;
static int      la_cur_nsec = 1;
static int      la_bot_layers;
static int      la_trans_layers;
static char     la_err[48];

/* Owned strictly by sglumen_rt.c lum_thread_fn (zero lock needed while decoding) */
static sgla_ctx_t *la_lum_ctx;

/* Shadow parity counters (guarded by la_lock) */
static unsigned la_chk_n;
static unsigned la_used_n;
static int      la_chk_last_layer = -1;
static unsigned la_chk_last_seq;
static double   la_last_dcm2;
static double   la_max_dcm2;
static double   la_last_dym;
static double   la_max_dym;
static unsigned la_mismatch_n;

static int la_has_suffix_ci(const char *s, const char *suf)
{
    size_t sl = strlen(s), xl = strlen(suf);
    if (sl < xl)
        return 0;
    s += sl - xl;
    for (size_t i = 0; i < xl; i++) {
        char a = s[i], b = suf[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (char)(b + ('a' - 'A'));
        if (a != b)
            return 0;
    }
    return 1;
}

static void la_reset_stats_locked(void)
{
    memset(la_ring, 0, sizeof la_ring);
    memset(&la_win, 0, sizeof la_win);
    la_win.raft_exit_layer = -1;
    la_scanned = -1;
    la_cur_layer = -1;
    la_cur_nsec = 1;
    la_err[0] = '\0';
    la_chk_n = 0u;
    la_used_n = 0u;
    la_chk_last_layer = -1;
    la_chk_last_seq = 0u;
    la_last_dcm2 = 0.0;
    la_max_dcm2 = 0.0;
    la_last_dym = 0.0;
    la_max_dym = 0.0;
    la_mismatch_n = 0u;
}

static void la_close_goo_fd(void)
{
    if (la_goo_fd >= 0) {
        real_close(la_goo_fd);
        la_goo_fd = -1;
    }
}

#ifdef SGTAP_AA
static uint8_t *la_read_tmp_file(const char *path, size_t *out_len)
{
    int fd = real_open(path, O_RDONLY | O_CLOEXEC);
    off_t sz;
    uint8_t *buf;
    size_t got = 0u;
    if (fd < 0)
        return NULL;
    sz = lseek(fd, 0, SEEK_END);
    if (sz <= 0 || (size_t)sz > LA_MAX_LUM_SZ) {
        real_close(fd);
        return NULL;
    }
    lseek(fd, 0, SEEK_SET);
    buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) {
        real_close(fd);
        return NULL;
    }
    while (got < (size_t)sz) {
        ssize_t r = real_read(fd, buf + got, (size_t)sz - got);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            free(buf);
            real_close(fd);
            return NULL;
        }
        got += (size_t)r;
    }
    real_close(fd);
    *out_len = got;
    return buf;
}

static void la_lum_clean_tmp(void)
{
    char p[96];
    unlink(LA_LUM_TMP);
    for (int k = 0; k < 8; k++) {
        snprintf(p, sizeof p, "%s.s%d", LA_LUM_TMP, k);
        unlink(p);
    }
}

static void la_lum_stop_worker(void)
{
    if (la_lum_to_fd >= 0) {
        const char q[] = "QUIT\n";
        if (write(la_lum_to_fd, q, sizeof q - 1) < 0) { /* ignore */ }
        close(la_lum_to_fd);
        la_lum_to_fd = -1;
    }
    if (la_lum_from_fd >= 0) {
        close(la_lum_from_fd);
        la_lum_from_fd = -1;
    }
    if (la_lum_pid > 0) {
        int status = 0, reaped = 0;
        for (int i = 0; i < 20; i++) {
            pid_t r = waitpid(la_lum_pid, &status, WNOHANG);
            if (r == la_lum_pid || r < 0) {
                reaped = 1;
                break;
            }
            usleep(10000);
        }
        if (!reaped) {
            kill(la_lum_pid, SIGTERM);
            waitpid(la_lum_pid, &status, 0);
        }
        la_lum_pid = -1;
    }
    la_lum_clean_tmp();
}

static int la_lum_read_line(int fd, char *buf, size_t cap, int timeout_ms)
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
            if (waited >= timeout_ms || la_stop_req)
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

static unsigned la_parse_u32_adv(const char **pp)
{
    const char *p = *pp;
    unsigned v = 0u;
    while (*p == ' ') p++;
    while (*p >= '0' && *p <= '9')
        v = v * 10u + (unsigned)(*p++ - '0');
    *pp = p;
    return v;
}

static int la_lum_start_worker(const char *path)
{
    int p_in[2], p_out[2];
    char mr[8], line[256];
    pid_t pid;
    if (!real_access || real_access(LA_LUM_BIN, X_OK) != 0)
        return -1;
    if (pipe(p_in) != 0)
        return -1;
    if (pipe(p_out) != 0) {
        close(p_in[0]); close(p_in[1]);
        return -1;
    }
    snprintf(mr, sizeof mr, "%u", (unsigned)SG_RLE_MAXRUN);
    pid = fork();
    if (pid < 0) {
        close(p_in[0]); close(p_in[1]);
        close(p_out[0]); close(p_out[1]);
        return -1;
    }
    if (pid == 0) {
        if (nice(15) < 0) { /* best-effort */ }
        dup2(p_in[0], STDIN_FILENO);
        dup2(p_out[1], STDOUT_FILENO);
        close(p_in[0]); close(p_in[1]);
        close(p_out[0]); close(p_out[1]);
        execl(LA_LUM_BIN, LA_LUM_BIN, "serve", path, "--maxrun", mr, (char *)NULL);
        _exit(127);
    }
    close(p_in[0]);
    close(p_out[1]);
    fcntl(p_out[0], F_SETFL, O_NONBLOCK);
    la_lum_pid = pid;
    la_lum_to_fd = p_in[1];
    la_lum_from_fd = p_out[0];

    if (la_lum_read_line(la_lum_from_fd, line, sizeof line, 5000) <= 0 ||
        strncmp(line, "READY ", 6) != 0) {
        la_lum_stop_worker();
        return -1;
    }
    {
        const char *p = line + 6;
        unsigned w = la_parse_u32_adv(&p);
        unsigned h = la_parse_u32_adv(&p);
        if (w != SG_LCD_W || h != SG_LCD_H) {
            la_lum_stop_worker();
            return -1;
        }
    }
    return 0;
}

static int la_lum_scan_layer(uint32_t lidx, sgla_ctx_t *ctx, sgla_layer_t *out, int *out_nsec)
{
    char cmd[256], rep[320];
    int clen, rl, count = 1;
    float tot_exp_s = 0.0f;
    uint8_t *bufs[8];
    const uint8_t *cbufs[8];
    size_t lens[8];
    int rc;

    if (la_lum_to_fd < 0 || la_lum_from_fd < 0)
        return SGLA_ERR_IO;
    clen = snprintf(cmd, sizeof cmd, "SECLAYER %u %s\n", (unsigned)lidx, LA_LUM_TMP);
    if (clen <= 0 || write(la_lum_to_fd, cmd, (size_t)clen) != clen)
        return SGLA_ERR_IO;
    rl = la_lum_read_line(la_lum_from_fd, rep, sizeof rep, 10000);
    if (rl <= 0)
        return SGLA_ERR_IO;

    if (strncmp(rep, "OK ", 3) == 0) {
        const char *p = rep + 3;
        (void)la_parse_u32_adv(&p); /* lidx */
        (void)la_parse_u32_adv(&p); /* bytes */
        (void)la_parse_u32_adv(&p); /* lit */
        tot_exp_s = (float)la_parse_u32_adv(&p) / 1000.0f;
        count = 1;
    } else if (strncmp(rep, "MULTI ", 6) == 0) {
        const char *p = rep + 6;
        (void)la_parse_u32_adv(&p); /* lidx */
        count = (int)la_parse_u32_adv(&p);
        if (count < 1 || count > 8)
            return SGLA_ERR_RLE;
        for (int k = 0; k < count; k++) {
            tot_exp_s += (float)la_parse_u32_adv(&p) / 1000.0f;
            if (*p == ':') { p++; (void)la_parse_u32_adv(&p); }
        }
    } else {
        return SGLA_ERR_RLE;
    }

    memset(bufs, 0, sizeof bufs);
    memset(lens, 0, sizeof lens);
    for (int s = 0; s < count; s++) {
        char sp[128];
        if (count == 1)
            snprintf(sp, sizeof sp, "%s", LA_LUM_TMP);
        else
            snprintf(sp, sizeof sp, "%s.s%d", LA_LUM_TMP, s);
        bufs[s] = la_read_tmp_file(sp, &lens[s]);
        unlink(sp);
        if (!bufs[s]) {
            for (int k = 0; k < s; k++) free(bufs[k]);
            la_lum_clean_tmp();
            return SGLA_ERR_IO;
        }
        cbufs[s] = bufs[s];
    }
    rc = sgla_scan_fpga_rle_multi(cbufs, lens, count, lidx, 0.0f, tot_exp_s, 0.0f, ctx, out);
    for (int s = 0; s < count; s++)
        free(bufs[s]);
    if (out_nsec)
        *out_nsec = count;
    return rc;
}
#endif /* SGTAP_AA */

static long la_goo_read_cb(void *io, uint64_t off, void *buf, size_t len)
{
    int fd = *(int *)io;
    ssize_t r;
    if (fd < 0)
        return -1;
    if (lseek64(fd, (off64_t)off, SEEK_SET) < 0)
        return -1;
    do {
        r = real_read(fd, buf, len);
    } while (r < 0 && errno == EINTR);
    return (long)r;
}

static void *la_thread_fn(void *arg)
{
    sgla_ctx_t *ctx = NULL;
    (void)arg;
    if (nice(15) < 0) {
        /* best-effort low priority */
    }

    for (;;) {
        char pbuf[256];
        int do_arm = 0, do_arm_ctb = 0, do_arm_lum = 0, do_stop = 0;
        int do_scan = 0, do_scan_ctb = 0, do_scan_lum = 0;
        uint32_t next_l = 0u;
        uint64_t fsz = 0u, cur_off = 0u;
        sgla_ctb_hdr_t ctb_copy = {0};

        pthread_mutex_lock(&la_lock);
        while (!la_arm_req && !la_arm_ctb_req && !la_arm_lum_req && !la_stop_req &&
               !(la_active && (la_src == LA_SRC_GOO || la_src == LA_SRC_CTB) && la_goo_fd >= 0 &&
                 la_scanned < la_cur_layer + SGLA_AHEAD &&
                 la_scanned + 1 < (int)la_hdr.total_layers) &&
               !(la_active && la_src == LA_SRC_LUMEN
#ifdef SGTAP_AA
                 && la_lum_pid > 0
#else
                 && 0
#endif
                 && la_scanned < la_cur_layer + SGLA_AHEAD &&
                 la_scanned + 1 < (int)la_hdr.total_layers)) {
            pthread_cond_wait(&la_cond, &la_lock);
        }
        if (la_stop_req) {
            la_stop_req = 0;
            do_stop = 1;
        }
        if (la_arm_req) {
            snprintf(pbuf, sizeof pbuf, "%s", la_path);
            la_arm_req = 0;
            do_arm = 1;
        } else if (la_arm_ctb_req) {
            snprintf(pbuf, sizeof pbuf, "%s", la_path);
            la_arm_ctb_req = 0;
            do_arm_ctb = 1;
        } else if (la_arm_lum_req) {
            snprintf(pbuf, sizeof pbuf, "%s", la_path);
            la_arm_lum_req = 0;
            do_arm_lum = 1;
        } else if (!do_stop && la_active && la_src == LA_SRC_GOO && la_goo_fd >= 0 &&
                   la_scanned < la_cur_layer + SGLA_AHEAD &&
                   la_scanned + 1 < (int)la_hdr.total_layers) {
            next_l = (uint32_t)(la_scanned + 1);
            fsz = la_file_size;
            cur_off = la_next_off;
            do_scan = 1;
        } else if (!do_stop && la_active && la_src == LA_SRC_CTB && la_goo_fd >= 0 &&
                   la_scanned < la_cur_layer + SGLA_AHEAD &&
                   la_scanned + 1 < (int)la_hdr.total_layers) {
            next_l = (uint32_t)(la_scanned + 1);
            fsz = la_file_size;
            ctb_copy = la_ctb_hdr;
            do_scan_ctb = 1;
        }
#ifdef SGTAP_AA
        else if (!do_stop && la_active && la_src == LA_SRC_LUMEN && la_lum_pid > 0 &&
                 la_scanned < la_cur_layer + SGLA_AHEAD &&
                 la_scanned + 1 < (int)la_hdr.total_layers) {
            next_l = (uint32_t)(la_scanned + 1);
            do_scan_lum = 1;
        }
#endif
        pthread_mutex_unlock(&la_lock);

        if (do_stop) {
            la_close_goo_fd();
#ifdef SGTAP_AA
            la_lum_stop_worker();
#endif
            if (ctx) {
                free(ctx);
                ctx = NULL;
            }
            pthread_mutex_lock(&la_lock);
            la_active = 0;
            la_src = LA_SRC_NONE;
            pthread_mutex_unlock(&la_lock);
            continue;
        }

#ifdef SGTAP_AA
        if (do_arm_lum) {
            la_close_goo_fd();
            la_lum_stop_worker();
            if (ctx) {
                free(ctx);
                ctx = NULL;
            }
            if (la_lum_start_worker(pbuf) == 0) {
                ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
                if (!ctx) {
                    la_lum_stop_worker();
                    pthread_mutex_lock(&la_lock);
                    snprintf(la_err, sizeof la_err, "oom lum ctx");
                    pthread_mutex_unlock(&la_lock);
                }
            }
            continue;
        }
#else
        (void)do_arm_lum;
        (void)do_scan_lum;
#endif

        if (do_arm) {
            off64_t fsz_end = -1;
            uint8_t *hdr = NULL;
            sgla_goo_hdr_t gh;
            int fd, rc = SGLA_ERR_IO;

            la_close_goo_fd();
#ifdef SGTAP_AA
            la_lum_stop_worker();
#endif
            if (ctx) {
                free(ctx);
                ctx = NULL;
            }
            fd = real_open64 ? real_open64(pbuf, O_RDONLY | O_CLOEXEC)
                             : real_open(pbuf, O_RDONLY | O_CLOEXEC);
            if (fd >= 0)
                fsz_end = lseek64(fd, 0, SEEK_END);
            if (fd < 0 || fsz_end < (off64_t)SGLA_GOO_HDR_SZ) {
                if (fd >= 0) real_close(fd);
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                la_src = LA_SRC_NONE;
                snprintf(la_err, sizeof la_err, "open failed");
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            hdr = (uint8_t *)malloc(SGLA_GOO_HDR_SZ);
            if (!hdr) {
                real_close(fd);
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                la_src = LA_SRC_NONE;
                snprintf(la_err, sizeof la_err, "oom hdr");
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            rc = sgla_read_exact(la_goo_read_cb, &fd, 0u, hdr, SGLA_GOO_HDR_SZ);
            if (rc == SGLA_OK)
                rc = sgla_parse_goo_hdr(hdr, SGLA_GOO_HDR_SZ, &gh);
            free(hdr);

            if (rc == SGLA_ERR_CFWLUM) {
                /* Virtual .lumen proxy: sglumen_rt.c owns lookahead for this job */
                real_close(fd);
                continue;
            }
            if (rc != SGLA_OK) {
                real_close(fd);
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                la_src = LA_SRC_NONE;
                snprintf(la_err, sizeof la_err, "hdr err %d", rc);
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
            if (!ctx) {
                real_close(fd);
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                la_src = LA_SRC_NONE;
                snprintf(la_err, sizeof la_err, "oom ctx");
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            pthread_mutex_lock(&la_lock);
            la_reset_stats_locked();
            la_hdr = gh;
            la_goo_fd = fd;
            la_file_size = (uint64_t)fsz_end;
            la_next_off = gh.first_layer_off;
            la_bot_layers = (int)gh.bot_layers;
            la_trans_layers = (int)gh.trans_layers;
            la_cur_layer = 0;
            la_src = LA_SRC_GOO;
            la_active = 1;
            pthread_mutex_unlock(&la_lock);
            continue;
        }

        if (do_arm_ctb) {
            off64_t fsz_end = -1;
            uint8_t hdr[SGLA_CTB_HDR_SZ];
            sgla_ctb_hdr_t ch;
            int fd, rc = SGLA_ERR_IO;

            la_close_goo_fd();
#ifdef SGTAP_AA
            la_lum_stop_worker();
#endif
            if (ctx) {
                free(ctx);
                ctx = NULL;
            }
            fd = real_open64 ? real_open64(pbuf, O_RDONLY | O_CLOEXEC)
                             : real_open(pbuf, O_RDONLY | O_CLOEXEC);
            if (fd >= 0)
                fsz_end = lseek64(fd, 0, SEEK_END);
            if (fd < 0 || fsz_end < (off64_t)SGLA_CTB_HDR_SZ) {
                if (fd >= 0) real_close(fd);
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                la_src = LA_SRC_NONE;
                snprintf(la_err, sizeof la_err, "ctb open failed");
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            rc = sgla_read_exact(la_goo_read_cb, &fd, 0u, hdr, sizeof hdr);
            if (rc == SGLA_OK)
                rc = sgla_parse_ctb_hdr(hdr, sizeof hdr, (uint64_t)fsz_end, &ch);
            if (rc != SGLA_OK) {
                real_close(fd);
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                la_src = LA_SRC_NONE;
                snprintf(la_err, sizeof la_err, "%s",
                         rc == SGLA_ERR_CTB_ENC ? "ctb v5 enc" : "ctb hdr err");
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            ctx = (sgla_ctx_t *)calloc(1, sizeof *ctx);
            if (!ctx) {
                real_close(fd);
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                la_src = LA_SRC_NONE;
                snprintf(la_err, sizeof la_err, "oom ctb ctx");
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            pthread_mutex_lock(&la_lock);
            la_reset_stats_locked();
            memset(&la_hdr, 0, sizeof la_hdr);
            la_hdr.total_layers = ch.total_layers;
            la_hdr.bot_layers = ch.bot_layers;
            la_hdr.x_res = (uint16_t)ch.x_res;
            la_hdr.y_res = (uint16_t)ch.y_res;
            la_hdr.x_size_mm = ch.x_size_mm;
            la_hdr.y_size_mm = ch.y_size_mm;
            la_hdr.layer_h_mm = ch.layer_h_mm;
            la_ctb_hdr = ch;
            la_goo_fd = fd;
            la_file_size = (uint64_t)fsz_end;
            la_bot_layers = (int)ch.bot_layers;
            la_trans_layers = 0;
            la_cur_layer = 0;
            la_src = LA_SRC_CTB;
            la_active = 1;
            pthread_mutex_unlock(&la_lock);
            continue;
        }

        if (do_scan && ctx) {
            sgla_layer_t ent;
            uint64_t off_after = cur_off;
            int fd_copy = la_goo_fd;
            int rc = sgla_scan_goo_layer(la_goo_read_cb, &fd_copy, fsz, &off_after, next_l, ctx, &ent);
            if (rc != SGLA_OK) {
                la_close_goo_fd();
                free(ctx);
                ctx = NULL;
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                snprintf(la_err, sizeof la_err, "L%u err %d", (unsigned)next_l, rc);
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            pthread_mutex_lock(&la_lock);
            la_ring[next_l & (SGLA_RING_CAP - 1u)] = ent;
            la_next_off = off_after;
            la_scanned = (int)next_l;
            sgla_analyze_window(la_ring, SGLA_RING_CAP, la_cur_layer, la_scanned,
                                la_bot_layers, la_trans_layers, &la_win);
            int done = ((int)next_l + 1 >= (int)la_hdr.total_layers);
            pthread_mutex_unlock(&la_lock);
            if (done) {
                /* Release USB/eMMC FD and ~174 KB scratch buffer right away */
                la_close_goo_fd();
                free(ctx);
                ctx = NULL;
            } else {
                usleep(25000);
            }
        } else if (do_scan_ctb && ctx) {
            sgla_layer_t ent;
            int fd_copy = la_goo_fd;
            int rc = sgla_scan_ctb_layer(la_goo_read_cb, &fd_copy, fsz, &ctb_copy, next_l, ctx, &ent);
            if (rc != SGLA_OK) {
                la_close_goo_fd();
                free(ctx);
                ctx = NULL;
                pthread_mutex_lock(&la_lock);
                la_active = 0;
                snprintf(la_err, sizeof la_err, "ctb L%u err %d", (unsigned)next_l, rc);
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            pthread_mutex_lock(&la_lock);
            la_ring[next_l & (SGLA_RING_CAP - 1u)] = ent;
            la_scanned = (int)next_l;
            sgla_analyze_window(la_ring, SGLA_RING_CAP, la_cur_layer, la_scanned,
                                la_bot_layers, la_trans_layers, &la_win);
            int done = ((int)next_l + 1 >= (int)la_hdr.total_layers);
            pthread_mutex_unlock(&la_lock);
            if (done) {
                la_close_goo_fd();
                free(ctx);
                ctx = NULL;
            } else {
                usleep(25000);
            }
        }
#ifdef SGTAP_AA
        else if (do_scan_lum && ctx) {
            sgla_layer_t ent;
            int nsec = 1;
            int rc = la_lum_scan_layer(next_l, ctx, &ent, &nsec);
            if (rc != SGLA_OK) {
                la_lum_stop_worker();
                free(ctx);
                ctx = NULL;
                pthread_mutex_lock(&la_lock);
                snprintf(la_err, sizeof la_err, "lum L%u err %d", (unsigned)next_l, rc);
                pthread_mutex_unlock(&la_lock);
                continue;
            }
            pthread_mutex_lock(&la_lock);
            if (la_src == LA_SRC_LUMEN) {
                la_ring[next_l & (SGLA_RING_CAP - 1u)] = ent;
                if ((int)next_l > la_scanned)
                    la_scanned = (int)next_l;
                if (nsec > 1)
                    la_cur_nsec = nsec;
                else if ((int)next_l == la_cur_layer)
                    la_cur_nsec = 1;
                sgla_analyze_window(la_ring, SGLA_RING_CAP, la_cur_layer, la_scanned,
                                    la_bot_layers, la_trans_layers, &la_win);
            }
            int done = ((int)next_l + 1 >= (int)la_hdr.total_layers);
            pthread_mutex_unlock(&la_lock);
            if (done) {
                la_lum_stop_worker();
                free(ctx);
                ctx = NULL;
            } else {
                usleep(25000);
            }
        }
#endif
    }
    return NULL;
}

/* ---- Hooks called from sglog.c / sgsys.c / sgweb.c / sgtap.c ---- */

static void sgla_on_print_file(const char *path)
{
    if (!la_avail || !path || !*path)
        return;
    /* .lumen.goo virtual/companion proxies are handled by sglumen_rt.c -> sgla_feed_lumen_file() */
    if (la_has_suffix_ci(path, ".lumen.goo"))
        return;
    if (la_has_suffix_ci(path, ".goo")) {
        pthread_mutex_lock(&la_lock);
        snprintf(la_path, sizeof la_path, "%s", path);
        la_arm_req = 1;
        pthread_cond_signal(&la_cond);
        pthread_mutex_unlock(&la_lock);
    } else if (la_has_suffix_ci(path, ".ctb")) {
        pthread_mutex_lock(&la_lock);
        snprintf(la_path, sizeof la_path, "%s", path);
        la_arm_ctb_req = 1;
        pthread_cond_signal(&la_cond);
        pthread_mutex_unlock(&la_lock);
    }
}

static void sgla_on_session_end(void)
{
    if (!la_avail)
        return;
    pthread_mutex_lock(&la_lock);
    if (la_src == LA_SRC_GOO || la_src == LA_SRC_CTB) {
        la_stop_req = 1;
        pthread_cond_signal(&la_cond);
    }
    pthread_mutex_unlock(&la_lock);
}

/* ---- Hooks called from sglumen_rt.c (single thread: lum_thread_fn, AA variant only) ---- */
#ifdef SGTAP_AA

static void sgla_on_lumen_start(const char *lpath, uint32_t total_layers,
                                uint32_t bot_layers, uint32_t trans_layers)
{
    if (!la_avail)
        return;
    pthread_mutex_lock(&la_lock);
    la_reset_stats_locked();
    memset(&la_hdr, 0, sizeof la_hdr);
    la_hdr.total_layers = total_layers;
    la_hdr.bot_layers = bot_layers;
    la_hdr.trans_layers = trans_layers;
    la_bot_layers = (int)bot_layers;
    la_trans_layers = (int)trans_layers;
    la_cur_layer = 0;
    la_src = LA_SRC_LUMEN;
    la_active = 1;
    if (lpath && *lpath) {
        snprintf(la_path, sizeof la_path, "%s", lpath);
        la_arm_lum_req = 1;
        pthread_cond_signal(&la_cond);
    }
    pthread_mutex_unlock(&la_lock);
}

static void sgla_on_lumen_end(void)
{
    if (la_lum_ctx) {
        free(la_lum_ctx);
        la_lum_ctx = NULL;
    }
    pthread_mutex_lock(&la_lock);
    if (la_src == LA_SRC_LUMEN) {
        la_stop_req = 1;
        pthread_cond_signal(&la_cond);
    }
    pthread_mutex_unlock(&la_lock);
}

static void sgla_feed_lumen_file(uint32_t layer_idx, const char *base_path,
                                 int nsec, const uint32_t *exp_ms)
{
    uint8_t *bufs[8];
    const uint8_t *cbufs[8];
    size_t lens[8];
    int count = nsec > 1 ? nsec : 1;
    sgla_layer_t ent;
    float tot_exp_s = 0.0f;
    int already = 0, rc;

    if (!la_avail || !base_path || count > 8)
        return;
    pthread_mutex_lock(&la_lock);
    if (la_src == LA_SRC_LUMEN && la_ring[layer_idx & (SGLA_RING_CAP - 1u)].valid &&
        la_ring[layer_idx & (SGLA_RING_CAP - 1u)].layer == (int)layer_idx)
        already = 1;
    pthread_mutex_unlock(&la_lock);
    if (already)
        return;

    if (!la_lum_ctx) {
        la_lum_ctx = (sgla_ctx_t *)calloc(1, sizeof *la_lum_ctx);
        if (!la_lum_ctx)
            return;
    }
    memset(bufs, 0, sizeof bufs);
    memset(lens, 0, sizeof lens);
    for (int s = 0; s < count; s++) {
        char sp[320];
        if (count == 1)
            snprintf(sp, sizeof sp, "%s", base_path);
        else
            snprintf(sp, sizeof sp, "%s.s%d", base_path, s);
        bufs[s] = la_read_tmp_file(sp, &lens[s]);
        if (!bufs[s]) {
            for (int k = 0; k < s; k++) free(bufs[k]);
            return;
        }
        cbufs[s] = bufs[s];
        if (exp_ms)
            tot_exp_s += (float)exp_ms[s] / 1000.0f;
    }

    rc = sgla_scan_fpga_rle_multi(cbufs, lens, count, layer_idx, 0.0f, tot_exp_s, 0.0f,
                                  la_lum_ctx, &ent);
    for (int s = 0; s < count; s++)
        free(bufs[s]);
    if (rc != SGLA_OK) {
        pthread_mutex_lock(&la_lock);
        snprintf(la_err, sizeof la_err, "lum L%u err %d", (unsigned)layer_idx, rc);
        pthread_mutex_unlock(&la_lock);
        return;
    }

    pthread_mutex_lock(&la_lock);
    if (la_src == LA_SRC_LUMEN) {
        la_ring[layer_idx & (SGLA_RING_CAP - 1u)] = ent;
        if ((int)layer_idx > la_scanned)
            la_scanned = (int)layer_idx;
        if (count > 1)
            la_cur_nsec = count;
        else if ((int)layer_idx == la_cur_layer)
            la_cur_nsec = 1;
        sgla_analyze_window(la_ring, SGLA_RING_CAP, la_cur_layer, la_scanned,
                            la_bot_layers, la_trans_layers, &la_win);
    }
    pthread_mutex_unlock(&la_lock);
}
#endif /* SGTAP_AA */

static void sgla_tick(void)
{
    uintptr_t P;
    if (!la_inited) {
        la_inited = 1;
        la_avail = in_chitu && access(LA_DISABLE, F_OK) != 0;
    }
    if (!la_avail || !is_owner())
        return;
    if (!la_thread_started && (la_arm_req || la_arm_ctb_req || la_arm_lum_req)) {
        pthread_t th;
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 128u * 1024u);
        if (pthread_create(&th, &at, la_thread_fn, NULL) == 0)
            la_thread_started = 1;
        pthread_attr_destroy(&at);
    }
    if (!w_ok)
        return;
    P = HW(SG_PPTR);
    if (!P || (P & 3u))
        return;

    int L = HI(P + W_LAYER);
    int exposing = HB(P + W_EXPO) != 0;
    unsigned seq = sglayer_seq();
    int need_wake = 0;

    pthread_mutex_lock(&la_lock);
    if (la_active && L >= 0 && L != la_cur_layer) {
        la_cur_layer = L;
        sgla_analyze_window(la_ring, SGLA_RING_CAP, la_cur_layer, la_scanned,
                            la_bot_layers, la_trans_layers, &la_win);
        if ((la_src == LA_SRC_GOO || la_src == LA_SRC_CTB || la_src == LA_SRC_LUMEN) &&
            la_scanned < la_cur_layer + SGLA_AHEAD &&
            la_scanned + 1 < (int)la_hdr.total_layers)
            need_wake = 1;
    }
    if (need_wake)
        pthread_cond_signal(&la_cond);
    pthread_mutex_unlock(&la_lock);

    /* Shadow parity comparison against sglayer.c during active UV exposure */
    if (exposing && L >= 0 && seq > 0u) {
        struct lp_geom spig;
        sgla_layer_t snap;
        int have = 0, src = LA_SRC_NONE, nsec = 1;
        unsigned last_seq;

        pthread_mutex_lock(&la_lock);
        src = la_src;
        nsec = la_cur_nsec;
        last_seq = la_chk_last_seq;
        if (la_active && src != LA_SRC_NONE && seq != last_seq) {
            const sgla_layer_t *e = sgla_ring_get(la_ring, SGLA_RING_CAP, L);
            if (e) {
                snap = *e;
                have = 1;
            }
        }
        pthread_mutex_unlock(&la_lock);

        if (have && sglayer_geom_ex(&spig, 0) && spig.seq == seq) {
            double dcm2 = snap.cm2 - spig.cm2;
            double adcm2 = dcm2 < 0.0 ? -dcm2 : dcm2;
            double dym = snap.ymax - spig.ymax;
            double adym = dym < 0.0 ? -dym : dym;
            double tol = 0.03 * spig.cm2;
            if (tol < 0.25)
                tol = 0.25;
            pthread_mutex_lock(&la_lock);
            la_chk_last_seq = seq;
            la_chk_last_layer = L;
            /* Skip mismatch counting for MULTI_SECTOR .lumen (sglayer_feed_raw sees only sector 0) */
            if (!(src == LA_SRC_LUMEN && nsec > 1)) {
                la_chk_n++;
                la_last_dcm2 = dcm2;
                if (adcm2 > la_max_dcm2) la_max_dcm2 = adcm2;
                la_last_dym = dym;
                if (adym > la_max_dym) la_max_dym = adym;
                if (adcm2 > tol || adym > 0.015)
                    la_mismatch_n++;
            }
            pthread_mutex_unlock(&la_lock);
        }
    }
}

/* ---- Live consumer API for sgtilt.c & sgwait.c (Step 1b; transparent fallback to SPI for .ctb) ---- */

static int sgla_geom_for_layer(int layer0, struct lp_geom *out)
{
    int ok = 0;
    if (!la_avail || !out || layer0 < 0)
        return 0;
    pthread_mutex_lock(&la_lock);
    if (la_active && la_src != LA_SRC_NONE && la_mismatch_n < 3u) {
        const sgla_layer_t *e = sgla_ring_get(la_ring, SGLA_RING_CAP, layer0);
        if (e) {
            out->seq = 0x80000000u | (unsigned)layer0;
            out->cm2 = e->cm2;
            out->ymin = e->ymin;
            out->ymax = e->ymax;
            out->chord_mm = e->chord_mm;
            out->mono = e->mono;
            out->zones = e->zones;
            out->max_isl_cm2 = e->max_isl_cm2;
            out->max_isl_ymin = e->max_isl_ymin;
            out->max_isl_ymax = e->max_isl_ymax;
            out->isl_cnt = e->isl_cnt;
            out->max_cav_cm2 = e->max_cav_cm2;
            out->tot_cav_cm2 = e->tot_cav_cm2;
            out->max_cav_ymin = e->max_cav_ymin;
            out->max_cav_ymax = e->max_cav_ymax;
            out->cav_cnt = e->cav_cnt;
            out->peak_band_cm2 = e->peak_band_cm2;
            out->new_area_cm2 = e->new_area_cm2;
            la_used_n++;
            ok = 1;
        }
    }
    pthread_mutex_unlock(&la_lock);
    return ok;
}

static int sgla_window_for_layer(int layer0, unsigned *flags_out, int *raft_exit_out)
{
    int ok = 0;
    if (!la_avail || layer0 < 0)
        return 0;
    pthread_mutex_lock(&la_lock);
    if (la_active && la_src != LA_SRC_NONE && la_mismatch_n < 3u &&
        sgla_ring_get(la_ring, SGLA_RING_CAP, layer0)) {
        sgla_window_t w;
        if (layer0 == la_cur_layer) {
            w = la_win;
        } else {
            sgla_analyze_window(la_ring, SGLA_RING_CAP, layer0, la_scanned,
                                la_bot_layers, la_trans_layers, &w);
        }
        if (flags_out) *flags_out = w.flags;
        if (raft_exit_out) *raft_exit_out = w.raft_exit_layer;
        ok = 1;
    }
    pthread_mutex_unlock(&la_lock);
    return ok;
}

static int sgla_json(char *buf, size_t len)
{
    int act, cur, scan, ahead, re, src;
    uint32_t tot;
    unsigned fl, chk, mis, used;
    double mdcm2, mdym;
    if (!la_inited || !la_avail)
        return snprintf(buf, len, ",\"la\":null");
    pthread_mutex_lock(&la_lock);
    act = la_active;
    src = la_src;
    cur = la_cur_layer;
    scan = la_scanned;
    tot = la_hdr.total_layers;
    ahead = la_win.ahead_cnt;
    fl = la_win.flags;
    re = la_win.raft_exit_layer;
    chk = la_chk_n;
    mdcm2 = la_max_dcm2;
    mdym = la_max_dym;
    mis = la_mismatch_n;
    used = la_used_n;
    pthread_mutex_unlock(&la_lock);
    if (!act && chk == 0u)
        return 0;
    return snprintf(buf, len,
                    ",\"la\":{\"src\":\"%s\",\"act\":%d,\"cur\":%d,\"scan\":%d,\"tot\":%u,"
                    "\"ahead\":%d,\"fl\":%u,\"re\":%d,\"chk\":%u,\"mdcm2\":%.2f,\"mdym\":%.3f,\"mis\":%u,\"used\":%u}",
                    src == LA_SRC_LUMEN ? "lum" : (src == LA_SRC_GOO ? "goo" : (src == LA_SRC_CTB ? "ctb" : "none")),
                    act, cur, scan, (unsigned)tot, ahead, fl, re, chk, mdcm2, mdym, mis, used);
}

static void sgla_atfork_child(void)
{
    pthread_mutex_t fresh = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t fresh_cond = PTHREAD_COND_INITIALIZER;
    memcpy(&la_lock, &fresh, sizeof la_lock);
    memcpy(&la_cond, &fresh_cond, sizeof la_cond);
    la_thread_started = 0;
    la_arm_req = 0;
    la_arm_ctb_req = 0;
    la_arm_lum_req = 0;
    la_stop_req = 0;
    la_active = 0;
    la_src = LA_SRC_NONE;
    if (la_goo_fd >= 0) {
        real_close(la_goo_fd);
        la_goo_fd = -1;
    }
#ifdef SGTAP_AA
    if (la_lum_to_fd >= 0) { close(la_lum_to_fd); la_lum_to_fd = -1; }
    if (la_lum_from_fd >= 0) { close(la_lum_from_fd); la_lum_from_fd = -1; }
    la_lum_pid = -1;
#endif
    la_lum_ctx = NULL;
}
