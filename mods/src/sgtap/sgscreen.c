/*
 * sgscreen.c - the force view on the printer's own touch screen (480 x 800, Mars 5 Ultra), #included by sgtap.c.
 *
 * What it does: while a print runs, a button "Force chart" is drawn into the header bar of the app's two print pages. A tap opens
 * a full-screen view: the force of the last ~4 layers with lines at the start of the peel, the wait and the exposure, and five figures.
 * The round cross closes it. It only shows: nothing here writes to the program, its settings, the motors or the light.
 *
 * How: the app draws each full frame into the hidden half of /dev/fb0 and shows it with ioctl(FBIOPAN_DISPLAY). Our ioctl wrapper runs just
 * before that call and draws into the finished frame, so no function or address of the app is used and its graphics library knows nothing
 * of us. While the view is open the app's frame is kept in RAM and ours is shown instead; a thread redraws it twice a second.
 * Touches come through our read wrapper: those meant for us never reach the app (sgscreen.h, scr_touch_frame).
 *
 * It steps back by itself: button only if the frame is a print page and its place is empty; the view closes when the app shows
 * anything else for 1.5 s (a dialog, an error), and at once when the print pauses or the job ends.
 * Off by default: the command "screen 1" / "screen 0" switches it (kept in <csvdir>/SCREEN). Until it is on, the screen is not touched or mapped.
 * Kill switch: /customer/mod/sgscreen_disable (at start). Only for targets with SG_HAS_FORCE_SCREEN (sgaddr.h).
 * live.json: "scr":{"ok","on","btn","open","n","draw_ms","blit_ms","hook_ms"} (n = pictures drawn, the times are the largest so far, in ms).
 */
#if SG_HAS_FORCE_SCREEN
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include "sgscreen.h"

static int (*real_ioctl)(int, unsigned long, ...);
static volatile int scr_fb_fd = -1, scr_ev_fd = -1;
static int scr_state;                       /* 0 = not looked at yet, 1 = ready, -1 = not this kind of screen or switched off */
static volatile int scr_on, scr_open, scr_btn, scr_job;
static uint8_t *scr_map;
static int scr_stride;                      /* pixels per line */
static uint32_t scr_len, scr_smem;
static uint32_t *scr_shown;                 /* first pixel of the frame on the glass */
static pthread_mutex_t scr_lock = PTHREAD_MUTEX_INITIALIZER;   /* frame buffer, scr_keep, scr_open */
static pthread_mutex_t scr_mlock = PTHREAD_MUTEX_INITIALIZER;  /* scr_m; held for a copy only, the logger waits for it */
static uint32_t scr_keep[SCR_W * SCR_H], scr_pic[2][SCR_W * SCR_H];   /* the app's frame; ours: one shown, one being drawn */
static int scr_keep_btn;                    /* scr_keep already has our button in it (scr_lock) */
static int scr_cur;                         /* scr_pic[scr_cur] is complete (scr_lock) */
static pthread_mutex_t scr_dlock = PTHREAD_MUTEX_INITIALIZER;  /* one picture at a time: scr_snap and the hidden scr_pic. Order: dlock, then one of the others */
static struct scr_model scr_m, scr_snap;
static struct scr_touch scr_t;
static volatile int scr_thread_on;
static volatile unsigned scr_n;
static volatile uint32_t scr_odd;                               /* ms: since when the app shows no print page under the view, 0 = it does */
#define SCR_ODD_MS 1500u
static volatile uint32_t scr_draw_us, scr_blit_us, scr_hook_us;
static uint64_t scr_t0, scr_guard;         /* scr_guard: until then a touch right after closing is ours too (a double tap) */
static unsigned scr_hpos;

static void scr_max(volatile uint32_t *m, uint64_t t0)
{
    uint32_t d = (uint32_t)(now_us() - t0);
    if (d > *m)
        *m = d;
}

/* first FBIOPAN_DISPLAY: is this a screen we know? Maps it once more for ourselves. */
static void scr_setup(int fd)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    void *p;
    scr_state = -1;
    if (real_access("/customer/mod/sgscreen_disable", F_OK) == 0)
        return;
    memset(&v, 0, sizeof v);
    memset(&f, 0, sizeof f);
    if (real_ioctl(fd, FBIOGET_VSCREENINFO, &v) != 0 || real_ioctl(fd, FBIOGET_FSCREENINFO, &f) != 0)
        return;
    if (v.xres != SCR_W || v.yres != SCR_H || v.bits_per_pixel != 32)
        return;
    scr_stride = f.line_length >= SCR_W * 4 && f.line_length % 4 == 0 ? (int)(f.line_length / 4) : SCR_W;
    scr_smem = f.smem_len;
    if (scr_smem < (uint32_t)scr_stride * 4u * SCR_H)
        return;
    scr_len = scr_smem;
    p = mmap64(NULL, scr_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED)
        return;
    scr_map = p;
    scr_state = 1;
}

static void scr_copy_in(uint32_t *fb, const uint32_t *src)
{
    for (int y = 0; y < SCR_H; y++)
        memcpy(fb + y * scr_stride, src + y * SCR_W, SCR_W * 4);
}

static void scr_copy_out(uint32_t *dst, const uint32_t *fb)
{
    for (int y = 0; y < SCR_H; y++)
        memcpy(dst + y * SCR_W, fb + y * scr_stride, SCR_W * 4);
}

/* scr_lock held */
static void scr_put_button(uint32_t *f, int which)
{
    static uint32_t pic[4][SCR_W * SCR_BAR];
    static int done[4];
    int x0 = which == 2 ? SCR_TITLE0 : 0, x1 = which == 2 ? SCR_TITLE1 : SCR_W;
    if (!done[which]) {
        scr_button(pic[which], which);
        done[which] = 1;
    }
    for (int y = 0; y < SCR_BAR; y++)
        memcpy(f + y * scr_stride + x0, pic[which] + y * SCR_W + x0, (size_t)(x1 - x0) * 4);
}

/* scr_lock held: the print page (1, 2) a button belongs on, 0 = none */
static int scr_look(const uint32_t *f)
{
    int p = scr_on && scr_job ? scr_page(f, scr_stride) : 0;
    return p && scr_place_free(f, scr_stride, p) ? p : 0;
}

static void scr_close(void)
{
    if (!scr_open)
        return;
    pthread_mutex_lock(&scr_lock);
    if (scr_open && scr_shown) {            /* the app's last frame back on the glass */
        scr_copy_in(scr_shown, scr_keep);
        if (!scr_keep_btn && (scr_btn = scr_look(scr_shown)))
            scr_put_button(scr_shown, scr_btn);
    }
    scr_open = 0;
    scr_odd = 0;
    pthread_mutex_unlock(&scr_lock);
}

/* draw the view and show it, if it is still open */
static void scr_refresh(void)
{
    uint64_t t0 = now_us();
    int live;
    pthread_mutex_lock(&scr_dlock);
    pthread_mutex_lock(&scr_mlock);
    memcpy(&scr_snap, &scr_m, sizeof scr_snap);
    pthread_mutex_unlock(&scr_mlock);
    live = scr_snap.have && (uint32_t)((t0 - scr_t0) / 1000u) - scr_snap.last_ms < 3000u;
    scr_draw(scr_pic[!scr_cur], &scr_snap, live);
    scr_max(&scr_draw_us, t0);
    t0 = now_us();
    pthread_mutex_lock(&scr_lock);
    scr_cur = !scr_cur;
    if (scr_open && scr_shown) {
        scr_copy_in(scr_shown, scr_pic[scr_cur]);
        scr_n++;
    }
    pthread_mutex_unlock(&scr_lock);
    pthread_mutex_unlock(&scr_dlock);
    scr_max(&scr_blit_us, t0);
}

static void *scr_thread(void *arg)
{
    struct timespec half = {0, 500000000};
    (void)arg;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);      /* printing and logging come first */
    while (scr_open) {
        nanosleep(&half, NULL);
        if (scr_open)
            scr_refresh();
    }
    scr_thread_on = 0;
    return NULL;
}

/* the app shows a new frame (its user interface thread) */
static void scr_before_pan(int fd, const struct fb_var_screeninfo *v)
{
    uint64_t t0;
    uint32_t *f, off;
    int page;
    if (!scr_state)
        scr_setup(fd);
    if (scr_state != 1 || !v || v->yoffset > 4096)
        return;
    off = v->yoffset * (uint32_t)scr_stride * 4u;
    if (off + (uint32_t)scr_stride * 4u * SCR_H > scr_len)
        return;
    f = (uint32_t *)(scr_map + off);
    t0 = now_us();
    pthread_mutex_lock(&scr_lock);
    page = scr_look(f);
    scr_shown = f;
    if (scr_open) {
        if (page) {
            scr_copy_out(scr_keep, f);
            scr_odd = 0;
        } else {
            /* Something else. When the app returns to its ring page by itself, the first frame is dimmed and without the ring: not a page we
             * know, although nothing happened. So the view stays, and sgscreen_tick closes it if no print page follows. */
            scr_copy_out(scr_keep, f);
            if (!scr_odd)
                scr_odd = (uint32_t)(now_us() / 1000u) | 1u;
        }
        scr_keep_btn = 0;
        scr_copy_in(f, scr_pic[scr_cur]);
    }
    if (page && !scr_open)
        scr_put_button(f, page);
    scr_btn = page;
    pthread_mutex_unlock(&scr_lock);
    scr_max(&scr_hook_us, t0);
}

int ioctl(int fd, unsigned long req, ...)
{
    va_list ap;
    void *arg;
    va_start(ap, req);
    arg = va_arg(ap, void *);
    va_end(ap);
    if (!real_ioctl)
        real_ioctl = dlsym(RTLD_NEXT, "ioctl");
    if (req == FBIOPAN_DISPLAY && fd >= 0 && fd == scr_fb_fd && active && (scr_state == 1 || (scr_on && !scr_state)) && is_owner()) {
        int e = errno;
        scr_before_pan(fd, arg);
        errno = e;
    }
    return real_ioctl(fd, req, arg);
}

/* kind: 1 = the touch began on our button, 2 = it began while the view was open */
static void scr_tap(int kind, int x, int y)
{
    if (kind == 2) {
        if (scr_open && scr_in(0, x, y)) {
            scr_close();
            scr_guard = now_us() + 500000u;
        }
        return;
    }
    if (!scr_btn || !scr_in(scr_btn, x, y) || !scr_job || !scr_on || scr_open)
        return;
    pthread_mutex_lock(&scr_lock);
    if (scr_shown) {
        scr_copy_out(scr_keep, scr_shown);
        scr_keep_btn = 1;
        scr_odd = 0;
        scr_open = 1;
    }
    pthread_mutex_unlock(&scr_lock);
    if (scr_open)
        scr_refresh();
}

/* the app reads the touch panel: one event per call, no waiting */
static ssize_t scr_touch_read(int fd, void *buf, size_t n)
{
    struct scr_ev e[64];
    int k, rounds;
    if (n != sizeof e[0] || (scr_state != 1 && scr_t.qh == scr_t.qt))
        return real_read(fd, buf, n);
    for (rounds = 0; scr_t.qh == scr_t.qt && rounds < 16; rounds++) {
        ssize_t r = 0;
        int err = 0;
        for (k = 0; k < 64; k++) {
            r = real_read(fd, &e[k], sizeof e[0]);
            if (r != (ssize_t)sizeof e[0]) {
                err = errno;
                break;
            }
            if (e[k].type == 0 && e[k].code == 0) {
                k++;
                break;
            }
        }
        if (!k) {
            errno = err;
            return r;
        }
        int kind = scr_touch_frame(&scr_t, e, k, scr_open || now_us() < scr_guard, scr_job && scr_on ? scr_btn : 0);
        if (kind)
            scr_tap(kind, scr_t.x, SCR_TY(&scr_t));
    }
    if (scr_t.qh == scr_t.qt) {
        errno = EAGAIN;
        return -1;
    }
    memcpy(buf, &scr_t.q[scr_t.qh++], sizeof e[0]);
    return (ssize_t)sizeof e[0];
}

static void scr_on_open(int fd, const char *path)
{
    if (strcmp(path, "/dev/fb0") == 0) {
        scr_fb_fd = fd;
    } else if (strcmp(path, "/dev/input/event0") == 0) {
        scr_ev_fd = fd;
        memset(&scr_t, 0, sizeof scr_t);
    }
}

static void scr_on_close(int fd)
{
    if (fd == scr_fb_fd)
        scr_fb_fd = -1;
    if (fd == scr_ev_fd)
        scr_ev_fd = -1;
}

/* writer thread, 10 times a second: new readings into the model, thread and closing */
static void sgscreen_tick(void)
{
    static struct { uint64_t ts; int32_t raw; uint8_t phase; int16_t layer; } r[256];
    static int was_active, file_read;
    static double ref;
    const char *src;
    unsigned n = 0;
    uint32_t odd;
    int ph = -1;
    if (!file_read && csvdir_ready()) {
        char path[160], b[8];
        snprintf(path, sizeof path, "%s/SCREEN", sg_csvdir);
        if (read_small(path, b, sizeof b) > 0)
            scr_on = b[0] == '1';
        file_read = 1;
    }
    if (scr_state != 1)
        return;
    if (!scr_t0)
        scr_t0 = now_us() - 1000000u;
    if (s_active && !was_active) {
        pthread_mutex_lock(&scr_mlock);
        scr_reset(&scr_m);
        pthread_mutex_unlock(&scr_mlock);
    }
    was_active = s_active;
    scr_job = s_active && !lg_print_done && !lg_print_paused && !lg_print_idle;
    odd = scr_odd;
    if (!scr_job || !scr_on || (odd && (uint32_t)(now_us() / 1000u) - odd > SCR_ODD_MS && (uint32_t)(now_us() / 1000u) - odd < 0x80000000u)) {
        scr_close();                        /* the print pauses or ends, or the app has shown something else for a while */
    } else if (!scr_btn) {              /* a page that stands still since before the print: the button does not wait for its next change */
        pthread_mutex_lock(&scr_lock);
        if (scr_shown && !scr_open && !scr_btn && (scr_btn = scr_look(scr_shown)))
            scr_put_button(scr_shown, scr_btn);
        pthread_mutex_unlock(&scr_lock);
    }
    pthread_mutex_lock(&glock);
    if (hpos - scr_hpos > 256u)
        scr_hpos = hpos - 256u;
    for (; scr_hpos != hpos; scr_hpos++, n++) {
        r[n].ts = hist[scr_hpos % HIST].ts;
        r[n].raw = hist[scr_hpos % HIST].raw;
        r[n].phase = hist[scr_hpos % HIST].phase;
        r[n].layer = hist[scr_hpos % HIST].layer;
    }
    pthread_mutex_unlock(&glock);
    if (s_active && n && (w_k > 0.1 || w_k < -0.1) && cur_ref(&ref, &src)) {
        ph = phase_to_code(sgphase_app(s_phase));       /* the app's own exposure flag is quicker than its log */
        pthread_mutex_lock(&scr_mlock);
        scr_m.total = estat.total > 0 && estat.total < 100000 ? estat.total : 0;
        for (unsigned i = 0; i < n; i++) {
            int p = r[i].phase;
            if (ph >= 0 && r[i].phase == s_phase_code)
                p = ph;
            if (r[i].ts > scr_t0)
                scr_push(&scr_m, (uint32_t)((r[i].ts - scr_t0) / 1000u), ((double)r[i].raw - ref) / w_k, p, r[i].layer);
        }
        pthread_mutex_unlock(&scr_mlock);
    }
    if (scr_open && !scr_thread_on) {
        pthread_t th;
        pthread_attr_t at;
        scr_thread_on = 1;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&at, 128 * 1024);
        if (pthread_create(&th, &at, scr_thread, NULL) != 0) {
            scr_thread_on = 0;
            scr_close();
        }
        pthread_attr_destroy(&at);
    }
}

static void sgscreen_cmd(const char *c, char *res, size_t len)
{
    char path[160];
    if ((c[0] != '0' && c[0] != '1') || (c[1] && c[1] != '\n' && c[1] != ' ')) {
        snprintf(res, len, "error: screen 0|1");
        return;
    }
    scr_on = c[0] == '1';
    if (!scr_on)
        scr_close();
    snprintf(path, sizeof path, "%s/SCREEN", sg_csvdir);
    {
        int fd = real_open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0 || real_write(fd, scr_on ? "1\n" : "0\n", 2) != 2)
            snprintf(res, len, "error: not saved");
        if (fd >= 0)
            real_close(fd);
    }
}

static int sgscreen_json(char *buf, size_t len)
{
    if (scr_state < 0)
        return snprintf(buf, len, ",\"scr\":null");
    return snprintf(buf, len, ",\"scr\":{\"ok\":%d,\"on\":%d,\"btn\":%d,\"open\":%d,\"n\":%u,\"draw_ms\":%.1f,\"blit_ms\":%.1f,\"hook_ms\":%.1f}",
                    scr_state, scr_on, scr_btn, scr_open, scr_n, scr_draw_us / 1e3, scr_blit_us / 1e3, scr_hook_us / 1e3);
}

static void sgscreen_atfork_child(void)
{
    pthread_mutex_t fresh = PTHREAD_MUTEX_INITIALIZER;
    memcpy(&scr_lock, &fresh, sizeof scr_lock);
    memcpy(&scr_mlock, &fresh, sizeof scr_mlock);
    memcpy(&scr_dlock, &fresh, sizeof scr_dlock);
    scr_open = scr_btn = scr_thread_on = 0;
}

#else   /* no force view on this printer */
static const int scr_fb_fd = -1, scr_ev_fd = -1;
static ssize_t scr_touch_read(int fd, void *buf, size_t n) { return real_read(fd, buf, n); }
static void scr_on_open(int fd, const char *path) { (void)fd; (void)path; }
static void scr_on_close(int fd) { (void)fd; }
static void sgscreen_tick(void) { }
static void sgscreen_cmd(const char *c, char *res, size_t len) { (void)c; snprintf(res, len, "error: not on this printer"); }
static int sgscreen_json(char *buf, size_t len) { return snprintf(buf, len, ",\"scr\":null"); }
static void sgscreen_atfork_child(void) { }
#endif
