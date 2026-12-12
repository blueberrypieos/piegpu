/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <drm/drm_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_probe_helper.h>
#include <lkpi/lkpi.h>
#include <lkpi/darwin.h>
#include "gpud.h"
#include "gpud_trace.h"
#include "gpud_display_backend.h"

int lkpi_module_init_brcmstb_i2c_driver_init(void);
void lkpi_module_exit_brcmstb_i2c_driver_exit(void);
int lkpi_module_init_clk_dvp_driver_init(void);
void lkpi_module_exit_clk_dvp_driver_exit(void);
int lkpi_module_init_vc4_drm_register(void);
void lkpi_module_exit_vc4_drm_unregister(void);
void vc4_txp_piedrm_mop(bool enabled);
int lkpi_of_platform_populate(void);
static struct drm_device *native_device;
static int display_stage;
void *gpud_vc4_device(void) { return native_device; }
static void vc4_start_stage(u64 *stages, u64 *mark, unsigned int stage, int error)
{
    u64 now = lkpi_darwin_uptime_ns();
    stages[stage] = now - *mark;
    *mark = now;
    gpud_phase("vc4.start.stage", stage, error);
}
static void vc4_start_report(const struct lkpi_darwin_profile *p, const u64 *stages, u64 began, int error)
{
    pr_info("vc4: start result=%d elapsed_us=%llu graphics_us=%llu i2c_us=%llu dvp_us=%llu register_us=%llu populate_us=%llu "
        "probes=%u probe_us=%llu slowest_probe=%s slowest_probe_us=%llu waits=%u wait_us=%llu delays=%u delay_us=%llu "
        "firmware_calls=%u firmware_us=%llu register_rpc_us=%llu dt_nodes=%u dt_us=%llu\n", error, (lkpi_darwin_uptime_ns() - began) / 1000,
        stages[0] / 1000, stages[1] / 1000, stages[2] / 1000, stages[3] / 1000, stages[4] / 1000,
        p->probes, p->probe_ns / 1000, p->probe_max[0] ? p->probe_max : "none", p->probe_max_ns / 1000,
        p->waits, p->wait_ns / 1000, p->delays, p->delay_ns / 1000, p->firmware_calls, p->firmware_ns / 1000,
        p->register_ns / 1000, p->dt_nodes, p->dt_ns / 1000);
}
int gpud_vc4_start(void)
{
    if (display_stage) return native_device ? 0 : -EBUSY;
    struct lkpi_darwin_profile profile;
    u64 stages[5] = {0}, began = lkpi_darwin_uptime_ns(), mark = began;
    lkpi_darwin_profile_begin(&profile);
    int error = piegpu_graphics_start(PIEGPU_USER_DISPLAY);
    vc4_start_stage(stages, &mark, 0, error);
    if (error) {
        lkpi_darwin_profile_end(&profile);
        vc4_start_report(&profile, stages, began, error);
        return error;
    }
    display_stage = 1;
    error = lkpi_module_init_brcmstb_i2c_driver_init();
    vc4_start_stage(stages, &mark, 1, error);
    if (error) goto fail;
    display_stage = 2;
    error = lkpi_module_init_clk_dvp_driver_init();
    vc4_start_stage(stages, &mark, 2, error);
    if (error) goto fail;
    display_stage = 3;
    vc4_txp_piedrm_mop(false);
    gpud_minors_lock();
    error = lkpi_module_init_vc4_drm_register();
    gpud_minors_unlock();
    vc4_start_stage(stages, &mark, 3, error);
    if (error) goto fail;
    display_stage = 4;
    gpud_minors_lock();
    error = lkpi_of_platform_populate();
    gpud_minors_unlock();
    vc4_start_stage(stages, &mark, 4, error);
    if (error) goto fail;
    struct drm_minor *minor = gpud_find_minor(NULL, "vc4", DRM_MINOR_PRIMARY);
    if (minor) native_device = minor->dev;
    if (!native_device) { error = -ENODEV; goto fail; }
    lkpi_darwin_profile_end(&profile);
    pr_info("vc4: bound display driver\n");
    vc4_start_report(&profile, stages, began, 0);
    return 0;
fail:
    lkpi_darwin_profile_end(&profile);
    pr_err("vc4: start stage=%d result=%d expected=0\n", display_stage, error);
    vc4_start_report(&profile, stages, began, error);
    gpud_vc4_stop();
    return error;
}
int gpud_vc4_stop(void)
{
    if (!display_stage) return 0;
    unsigned int outputs = 0;
    bool kept = false;
    if (native_device) {
        drm_kms_helper_poll_fini(native_device);
        bool verified = gpud_console_freeze(&outputs) == 0 && outputs > 0;
        kept = verified;
        gpud_preserve_scanout_set(verified);
        pr_info("vc4: teardown preserve_console=%u outputs=%u\n", verified, outputs);
    }
    if (display_stage >= 4) {
        gpud_minors_lock();
        lkpi_module_exit_vc4_drm_unregister();
        gpud_minors_unlock();
    }
    native_device = NULL;
    if (display_stage >= 3) lkpi_module_exit_clk_dvp_driver_exit();
    if (display_stage >= 2) lkpi_module_exit_brcmstb_i2c_driver_exit();
    display_stage = 0;
    int error = piegpu_graphics_stop(PIEGPU_USER_DISPLAY);
    if (error < 0) return error;
    return kept ? GPUD_DRIVER_SCANOUT_KEPT : 0;
}
