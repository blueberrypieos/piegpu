/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_FENCE_WAKE_H
#define GPUD_FENCE_WAKE_H
#include <linux/dma-fence.h>
#include "gpud_loop.h"
static inline void gpud_fence_completed(struct dma_fence *fence, struct dma_fence_cb *callback)
{
    (void)fence; (void)callback;
    gpud_loop_wake(GPUD_LOOP_GPU, GPUD_WAKE_GPU);
}
static inline void gpud_fence_arm(struct dma_fence *fence, struct dma_fence_cb *callback)
{
    if (dma_fence_add_callback(fence, callback, gpud_fence_completed))
        gpud_loop_wake(GPUD_LOOP_GPU, GPUD_WAKE_GPU);
}
#endif
