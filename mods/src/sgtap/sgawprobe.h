/* Passive three-stage rehearsal. One reusable output buffer, no device writes.
 * A caller may cancel at each boundary, including after the final encode. */
#ifndef SGAWPROBE_H
#define SGAWPROBE_H
#include "sgawalg.h"

enum aw_result { AW_NONE, AW_COMPLETE, AW_INVALID, AW_INTERRUPTED };

static enum aw_result aw_rehearse(const uint8_t *src, size_t n, struct aw_axis *axis,
                                  uint8_t *out, size_t cap, struct aw_plan *plan,
                                  int (*current)(void *), void *context)
{
    const unsigned w = SG_LCD_W / SG_LCD_MM_W + 0.5;
    const unsigned h = SG_LCD_H / SG_LCD_MM_H + 0.5;
    struct aw_plan tmp;
    *plan = (struct aw_plan){0};
    if (!current(context))
        return AW_INTERRUPTED;
    if (!aw_preflight(NULL, 0, src, n, w, h, 0, 3, axis, cap, &tmp))
        return AW_INVALID;
    for (unsigned p = 0; p < 3; p++) {
        if (!current(context))
            return AW_INTERRUPTED;
        if (aw_mask(src, n, w, h, 0, 3, p, axis, out, cap) != tmp.payload[p])
            return AW_INVALID;
    }
    if (!current(context))
        return AW_INTERRUPTED;
    *plan = tmp;
    return AW_COMPLETE;
}
#endif
