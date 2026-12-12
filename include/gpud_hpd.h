/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_HPD_H
#define GPUD_HPD_H
#define GPUD_HPD_QUIET_MS 200U
#define GPUD_HPD_WINDOW_MS 5000U
#define GPUD_HPD_EDGE_LIMIT 8U
struct gpud_hpd {
    unsigned long long last_edge,window_start;
    unsigned int edges;
    int have_edge,quarantined;
};
static inline int gpud_hpd_edge(struct gpud_hpd *state,unsigned long long now)
{
    if (state->quarantined) return 0;
    if (!state->have_edge || now-state->window_start>=GPUD_HPD_WINDOW_MS) {
        state->window_start=now; state->edges=0;
    }
    state->have_edge=1; state->last_edge=now;
    if (++state->edges>=GPUD_HPD_EDGE_LIMIT) { state->quarantined=1; return -1; }
    return 1;
}
static inline unsigned int gpud_hpd_delay(const struct gpud_hpd *state,unsigned long long now)
{
    unsigned long long age=now-state->last_edge;
    return !state->have_edge || age>=GPUD_HPD_QUIET_MS?0:GPUD_HPD_QUIET_MS-(unsigned int)age;
}
#endif
