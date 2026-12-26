/*
 * sglayer_cc.h - Pure C streaming scanline connected-components (Union-Find with live-slot
 * recycling) for RLE layer streams (#included by sglayer.c, host-testable via sglayertest.c).
 *
 * Operates directly on maximal horizontal lit intervals [x0, x1) emitted row-by-row from
 * the half-row RLE decoder (8-connectivity, exact native LCD resolution across 16K/12K/M5U).
 *
 * Properties:
 *   - Zero heap allocations (~52 KB static/caller struct, fork/vfork-safe, glibc 2.28 clean).
 *   - O(nprev + ncurr) per non-empty row, O(1) for blank rows.
 *   - Exact live-slot retirement: only components active on the current scanline occupy slots,
 *     so a layer with > 2048 total separate islands never exhausts the slot table.
 *   - Resolution-independent physical noise filter (CC_MIN_ISLAND_MM2) for island_count so
 *     1-pixel AA specks are ignored while every real support tip (>= 0.08 mm) is counted.
 */
#ifndef SGLAYER_CC_H
#define SGLAYER_CC_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifndef SG_LCD_W
#define SG_LCD_W          11520u
#define SG_LCD_H          5120u
#define SG_LCD_MM_W       218.88
#define SG_LCD_MM_H       122.88
#define SG_RLE_MAXRUN     125u
#endif

#define CC_MAX_ROW_RUNS   1024u
#define CC_MAX_SLOTS      2048u        /* >= 2 * CC_MAX_ROW_RUNS guarantees zero slot exhaustion */
#define CC_NONE           0xFFFFu
#define CC_FREE           0xFFFEu
#define CC_MIN_ISLAND_MM2 0.005        /* ~19 px (16K), 11 px (12K), 15 px (M5U) */

struct cc_run {
    uint16_t x0, x1;                   /* half-open [x0, x1) in 0..SG_LCD_W */
    uint16_t cid;                      /* active slot index or CC_NONE */
    uint16_t _pad;
};

struct cc_slot {
    uint16_t parent;                   /* DSU parent (root: parent == idx; free: CC_FREE) */
    uint16_t touch;                    /* y + 1 (max 6230 < 65535, no wraparound within frame) */
    uint16_t ymin, ymax;
    uint16_t xmin, xmax;
    uint32_t area_px;                  /* max 94.2M px on 16K < UINT32_MAX */
};

struct lp_cc {
    struct cc_run  runs[2][CC_MAX_ROW_RUNS];
    struct cc_slot slots[CC_MAX_SLOTS];
    uint16_t       free_stk[CC_MAX_SLOTS];
    uint16_t       free_top;
    uint16_t       nprev, ncurr;
    uint8_t        cur_buf;
    uint8_t        overflow;           /* 1 if any scanline exceeded CC_MAX_ROW_RUNS */
    uint32_t       min_island_px;
    uint32_t       island_count;
    uint32_t       max_area_px;
    uint16_t       max_ymin, max_ymax, max_xmin, max_xmax;
};

static inline uint32_t cc_default_min_px(void)
{
    double px_mm2 = (SG_LCD_MM_W / (double)SG_LCD_W) * (SG_LCD_MM_H / (double)SG_LCD_H);
    uint32_t px = px_mm2 > 0.0 ? (uint32_t)(CC_MIN_ISLAND_MM2 / px_mm2 + 0.5) : 12u;
    return px < 4u ? 4u : px;
}

static void cc_reset(struct lp_cc *c)
{
    for (unsigned i = 0; i < CC_MAX_SLOTS; i++)
        c->free_stk[i] = (uint16_t)(CC_MAX_SLOTS - 1u - i);
    c->free_top = CC_MAX_SLOTS;
    c->nprev = 0u;
    c->ncurr = 0u;
    c->cur_buf = 0u;
    c->overflow = 0u;
    c->min_island_px = cc_default_min_px();
    c->island_count = 0u;
    c->max_area_px = 0u;
    c->max_ymin = 0u;
    c->max_ymax = 0u;
    c->max_xmin = 0u;
    c->max_xmax = 0u;
}

static inline uint16_t cc_find(struct lp_cc *c, uint16_t s)
{
    while (c->slots[s].parent != s) {
        uint16_t p = c->slots[s].parent;
        uint16_t gp = c->slots[p].parent;
        c->slots[s].parent = gp;
        s = gp;
    }
    return s;
}

static inline uint16_t cc_union(struct lp_cc *c, uint16_t a, uint16_t b)
{
    a = cc_find(c, a);
    b = cc_find(c, b);
    if (a == b)
        return a;
    if (c->slots[a].area_px < c->slots[b].area_px) {
        uint16_t t = a;
        a = b;
        b = t;
    }
    c->slots[b].parent = a;
    c->slots[a].area_px += c->slots[b].area_px;
    if (c->slots[b].ymin < c->slots[a].ymin) c->slots[a].ymin = c->slots[b].ymin;
    if (c->slots[b].ymax > c->slots[a].ymax) c->slots[a].ymax = c->slots[b].ymax;
    if (c->slots[b].xmin < c->slots[a].xmin) c->slots[a].xmin = c->slots[b].xmin;
    if (c->slots[b].xmax > c->slots[a].xmax) c->slots[a].xmax = c->slots[b].xmax;
    return a;
}

static inline void cc_retire_root(struct lp_cc *c, const struct cc_slot *sl)
{
    if (sl->area_px >= c->min_island_px)
        c->island_count++;
    if (sl->area_px > c->max_area_px) {
        c->max_area_px = sl->area_px;
        c->max_ymin = sl->ymin;
        c->max_ymax = sl->ymax;
        c->max_xmin = sl->xmin;
        c->max_xmax = sl->xmax;
    }
}

static inline void cc_add_run(struct lp_cc *c, unsigned x0, unsigned x1)
{
    struct cc_run *cur;
    if (x1 <= x0)
        return;
    cur = c->runs[c->cur_buf];
    if (c->ncurr > 0u && x0 <= cur[c->ncurr - 1u].x1) {
        if (x1 > cur[c->ncurr - 1u].x1)
            cur[c->ncurr - 1u].x1 = (uint16_t)x1;
        return;
    }
    if (c->ncurr < CC_MAX_ROW_RUNS) {
        cur[c->ncurr].x0 = (uint16_t)x0;
        cur[c->ncurr].x1 = (uint16_t)x1;
        cur[c->ncurr].cid = CC_NONE;
        c->ncurr++;
    } else {
        c->overflow = 1u;
        if (x1 > cur[CC_MAX_ROW_RUNS - 1u].x1)
            cur[CC_MAX_ROW_RUNS - 1u].x1 = (uint16_t)x1;
    }
}

/* Finalize row y (0..SG_LCD_H-1) in O(nprev + ncurr) with 8-connectivity and live-slot recycling. */
static void cc_end_row(struct lp_cc *c, unsigned y)
{
    uint16_t nprev = c->nprev, ncurr = c->ncurr;
    uint16_t touch_id = (uint16_t)(y + 1u);
    struct cc_run *prev = c->runs[c->cur_buf ^ 1u];
    struct cc_run *curr = c->runs[c->cur_buf];
    uint16_t i = 0u, j = 0u;

    if (nprev == 0u && ncurr == 0u)
        return;

    /* 1. Two-pointer overlap/touch merge (8-connectivity: a0 <= b1 && b0 <= a1) */
    while (i < nprev && j < ncurr) {
        if (prev[i].x1 < curr[j].x0) {
            i++;
        } else if (curr[j].x1 < prev[i].x0) {
            j++;
        } else {
            uint16_t rp = cc_find(c, prev[i].cid);
            if (curr[j].cid == CC_NONE)
                curr[j].cid = rp;
            else
                curr[j].cid = cc_union(c, curr[j].cid, rp);
            if (prev[i].x1 < curr[j].x1)
                i++;
            else if (curr[j].x1 < prev[i].x1)
                j++;
            else {
                i++;
                j++;
            }
        }
    }

    /* 2. Allocate new slots for unmatched curr runs, flatten roots, accumulate area & bounds */
    for (j = 0u; j < ncurr; j++) {
        uint16_t r;
        if (curr[j].cid == CC_NONE) {
            if (c->free_top == 0u) {
                c->overflow = 1u;
                curr[j].cid = 0u;
                r = cc_find(c, 0u);
            } else {
                r = c->free_stk[--c->free_top];
                c->slots[r].parent = r;
                c->slots[r].touch = 0u;
                c->slots[r].ymin = (uint16_t)y;
                c->slots[r].ymax = (uint16_t)y;
                c->slots[r].xmin = curr[j].x0;
                c->slots[r].xmax = curr[j].x1;
                c->slots[r].area_px = 0u;
            }
            curr[j].cid = r;
        } else {
            r = cc_find(c, curr[j].cid);
            curr[j].cid = r;
        }
        c->slots[r].area_px += (uint32_t)(curr[j].x1 - curr[j].x0);
        if (y > c->slots[r].ymax) c->slots[r].ymax = (uint16_t)y;
        if (curr[j].x0 < c->slots[r].xmin) c->slots[r].xmin = curr[j].x0;
        if (curr[j].x1 > c->slots[r].xmax) c->slots[r].xmax = curr[j].x1;
        c->slots[r].touch = touch_id;
    }

    /* 3. Retire dead roots & merged non-root slots from prev back onto free_stk */
    for (i = 0u; i < nprev; i++) {
        uint16_t s = prev[i].cid;
        uint16_t p = c->slots[s].parent;
        if (p == CC_FREE)
            continue;
        if (p != s) {
            c->slots[s].parent = CC_FREE;
            c->free_stk[c->free_top++] = s;
        } else if (c->slots[s].touch != touch_id) {
            cc_retire_root(c, &c->slots[s]);
            c->slots[s].parent = CC_FREE;
            c->free_stk[c->free_top++] = s;
        }
    }

    c->cur_buf ^= 1u;
    c->nprev = ncurr;
    c->ncurr = 0u;
}

/* Finalize all remaining components active on the last row of the frame. */
static void cc_finish(struct lp_cc *c)
{
    struct cc_run *prev = c->runs[c->cur_buf ^ 1u];
    for (uint16_t i = 0u; i < c->nprev; i++) {
        uint16_t s = prev[i].cid;
        uint16_t p = c->slots[s].parent;
        if (p == CC_FREE)
            continue;
        if (p == s)
            cc_retire_root(c, &c->slots[s]);
        c->slots[s].parent = CC_FREE;
        c->free_stk[c->free_top++] = s;
    }
    c->nprev = 0u;
    c->ncurr = 0u;
    if (c->island_count == 0u && c->max_area_px > 0u)
        c->island_count = 1u;          /* non-empty layer with only sub-threshold specks */
}

/* Convert finalized CC state to physical metrics (cm^2 and normalized [0..1] Y bounds). */
static inline void cc_metrics(const struct lp_cc *c, double *max_cm2, int *isl_cnt,
                              double *max_ymin, double *max_ymax)
{
    double tot = (double)SG_LCD_W * (double)SG_LCD_H;
    double area_cm2 = (SG_LCD_MM_W * SG_LCD_MM_H) / 100.0;
    if (max_cm2)
        *max_cm2 = c->max_area_px > 0u ? (area_cm2 * (double)c->max_area_px / tot) : 0.0;
    if (isl_cnt)
        *isl_cnt = (int)c->island_count;
    if (c->max_area_px > 0u && SG_LCD_H > 1u) {
        if (max_ymin) *max_ymin = (double)c->max_ymin / (double)(SG_LCD_H - 1u);
        if (max_ymax) *max_ymax = (double)c->max_ymax / (double)(SG_LCD_H - 1u);
    } else {
        if (max_ymin) *max_ymin = 0.0;
        if (max_ymax) *max_ymax = 0.0;
    }
}

#endif
