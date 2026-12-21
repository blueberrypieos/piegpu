/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <errno.h>
#include <string.h>
#include <PIEGfx.h>
#include "lkpi/darwin.h"
#include "gpud.h"
#include "gpud_gpu_backend.h"
#include "gpud_gpu_lifecycle.h"
#include "gpud_gpu_suspend.h"
#include "piegpu_bundle.h"

#define NAME "piegpu-v3d"
static int probe(unsigned int role)
{
    return role == GPUD_DRIVER_ROLE_GPU && piegpu_target_ready(kPIEGfxTargetV3D);
}
static int gpu_info(struct gpud_driver_gpu_info *info)
{
    memset(info, 0, sizeof(*info));
    info->target = kPIEGfxTargetV3D;
    if (!piegpu_target_ready(kPIEGfxTargetV3D)) return -ENODEV;
    piegpu_gpu_use_v3d(&piegpu_v3d_hooks);
    info->backend.driver = GPUD_GPU_DRIVER_V3D;
    info->family = GPUD_GPU_CAP_V3D;
    info->capabilities = GPUD_GPU_CAP_V3D | GPUD_GPU_CAP_CPU_JOBS | GPUD_GPU_CAP_PERFMON;
    info->backend.major = 1;
    memcpy(info->backend.name, "v3d", 4);
    return 0;
}
static int runtime_start(void) { return piegpu_runtime_start(PIEGPU_USER_V3D); }
static int runtime_stop(void) { return piegpu_runtime_stop(PIEGPU_USER_V3D); }
static int graphics_start(void) { return piegpu_graphics_start(PIEGPU_USER_V3D); }
static int graphics_stop(void) { return piegpu_graphics_stop(PIEGPU_USER_V3D); }
static int command_check(int argc, char **argv) { return piegpu_command_check(NAME, NULL, argc, argv); }
static int command(int argc, char **argv) { return piegpu_command(NAME, NULL, argc, argv); }

static const struct gpud_driver_gpu gpu = PIEGPU_GPU_TABLE(gpu_info);
static const struct gpud_driver driver = {
    .abi = GPUD_DRIVER_ABI_VERSION, .size = sizeof(struct gpud_driver), .name = NAME,
    .roles = GPUD_DRIVER_ROLE_GPU, .priority = 0, .probe = probe,
    .runtime_start = runtime_start, .runtime_stop = runtime_stop,
    .graphics_start = graphics_start, .graphics_stop = graphics_stop,
    .graphics_ready = gpud_graphics_ready, .thread_exit = lkpi_darwin_thread_done, .error = lkpi_errno_to_bsd,
    .command = command, .gpu = &gpu, .command_check = command_check, .group = PIEGPU_GROUP,
    .minor = GPUD_DRIVER_ABI_MINOR, .clock_get = piegpu_gpu_clock_get, .clock_set = piegpu_gpu_clock_set,
};

const struct gpud_driver *gpud_driver_entry(unsigned int abi)
{
    return abi == GPUD_DRIVER_ABI_VERSION ? &driver : NULL;
}
