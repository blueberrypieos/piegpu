/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#include <linux/kernel.h>
#include "v3d_drv.h"
#include "gpud_gpu_driver.h"

int lkpi_module_init_v3d_platform_driver_init(void);
void lkpi_module_exit_v3d_platform_driver_exit(void);
const struct piegpu_v3d_hooks piegpu_v3d_hooks = {
    .register_driver = lkpi_module_init_v3d_platform_driver_init,
    .unregister_driver = lkpi_module_exit_v3d_platform_driver_exit,
    .power_resume = v3d_power_resume,
    .sched_drain = v3d_sched_drain,
    .collect_pause = v3d_collect_pause,
    .collect_resume = v3d_collect_resume,
    .power_quiesce = v3d_power_quiesce,
    .overflow_trim = v3d_overflow_trim,
};
