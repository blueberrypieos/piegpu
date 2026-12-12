/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_DISPLAY_MODES_H
#define GPUD_DISPLAY_MODES_H
#ifndef __KERNEL__
#include <stdbool.h>
#endif
#include <pie/gpud_display.h>

static inline bool gpud_display_mode_same(const struct gpud_display_mode *a, const struct gpud_display_mode *b)
{
    return a->clock == b->clock && a->hdisplay == b->hdisplay && a->hsync_start == b->hsync_start &&
        a->hsync_end == b->hsync_end && a->htotal == b->htotal && a->hskew == b->hskew &&
        a->vdisplay == b->vdisplay && a->vsync_start == b->vsync_start && a->vsync_end == b->vsync_end &&
        a->vtotal == b->vtotal && a->vscan == b->vscan && a->flags == b->flags;
}

static inline void gpud_display_mode_preferred(struct gpud_display_mode *mode, bool preferred)
{
    mode->type = preferred ? mode->type | GPUD_DISPLAY_MODE_PREFERRED : mode->type & ~GPUD_DISPLAY_MODE_PREFERRED;
}

static inline bool gpud_display_output_kept(struct gpud_display_output *output, const struct gpud_display_mode *kept)
{
    if (output->enabled || !kept || !kept->hdisplay || !kept->vdisplay) return false;
    unsigned int count = output->mode_count < GPUD_DISPLAY_MAX_MODES ? output->mode_count : GPUD_DISPLAY_MAX_MODES;
    for (unsigned int i = 0; i < count; i++)
        if (gpud_display_mode_same(&output->modes[i], kept)) {
            output->current_mode = output->modes[i];
            return true;
        }
    return false;
}
#endif
