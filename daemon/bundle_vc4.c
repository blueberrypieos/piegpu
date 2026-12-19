/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <string.h>
#include <PIEGfx.h>
#include "lkpi/darwin.h"
#include "gpud.h"
#include "gpud_display_backend.h"
#include "piegpu_bundle.h"

#define NAME "piegpu-vc4"
static int probe(unsigned int role)
{
    struct gpud_target_info info;
    return role == GPUD_DRIVER_ROLE_DISPLAY && !gpud_platform_target(kPIEGfxTargetHVS, &info) &&
        (info.flags & kPIEGfxTargetAvailable);
}
static int runtime_start(void) { return piegpu_runtime_start(PIEGPU_USER_VC4); }
static int runtime_stop(void) { return piegpu_runtime_stop(PIEGPU_USER_VC4); }
static int graphics_start(void) { return piegpu_graphics_start(PIEGPU_USER_VC4); }
static int graphics_stop(void) { return piegpu_graphics_stop(PIEGPU_USER_VC4); }
static const struct piegpu_command selftest = { "selftest-vc4", gpud_selftest_vc4 };
static int command_check(int argc, char **argv) { return piegpu_command_check(NAME, &selftest, argc, argv); }
static int command(int argc, char **argv) { return piegpu_command(NAME, &selftest, argc, argv); }

static const struct gpud_driver_display displays[] = {
    { &gpud_vc4_display_ops, gpud_vc4_start, gpud_vc4_stop, GPUD_DISPLAY_CAP_HOTPLUG },
};
static const struct gpud_driver driver = {
    .abi = GPUD_DRIVER_ABI_VERSION, .size = sizeof(struct gpud_driver), .name = NAME,
    .roles = GPUD_DRIVER_ROLE_DISPLAY, .priority = 0, .probe = probe,
    .runtime_start = runtime_start, .runtime_stop = runtime_stop,
    .graphics_start = graphics_start, .graphics_stop = graphics_stop,
    .graphics_ready = gpud_graphics_ready, .thread_exit = lkpi_darwin_thread_done, .error = lkpi_errno_to_bsd,
    .command = command, .displays = displays, .display_count = sizeof(displays) / sizeof(displays[0]),
    .console_quiesce = gpud_console_quiesce, .console_status = gpud_console_status,
    .console_check = gpud_console_check, .console_waiting = gpud_console_waiting,
    .console_short_count = gpud_console_short_count, .console_defer = gpud_console_defer,
    .console_pending = gpud_console_pending, .command_check = command_check, .group = PIEGPU_GROUP,
    .minor = GPUD_DRIVER_ABI_MINOR,
};

const struct gpud_driver *gpud_driver_entry(unsigned int abi)
{
    return abi == GPUD_DRIVER_ABI_VERSION ? &driver : NULL;
}
