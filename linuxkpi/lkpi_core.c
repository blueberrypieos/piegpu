/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/ioport.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/rcupdate.h>
#include <linux/xarray.h>
#include <linux/workqueue.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_probe_helper.h>
#include <lkpi/lkpi.h>
#include <lkpi/file.h>
#include <lkpi/drm_process.h>
#include <lkpi/darwin.h>
#include "gpud.h"
#include "gpud_trace.h"
#include "gpud_display_backend.h"

int lkpi_initcall_dma_buf_init(void);
void lkpi_exitcall_dma_buf_deinit(void);
int lkpi_module_init_drm_core_init(void);
void lkpi_module_exit_drm_core_exit(void);
void lkpi_tasks_fini(void);
void lkpi_of_fini(void);
void gpud_files_fini(void);
extern struct xarray drm_minors_xa;
static DEFINE_MUTEX(minors_lock);
void gpud_minors_lock(void) { mutex_lock(&minors_lock); }
void gpud_minors_unlock(void) { mutex_unlock(&minors_lock); }
static struct drm_minor *find_minor(const void *device, const char *driver, unsigned int type)
{
    struct drm_minor *minor;
    unsigned long index;
    xa_for_each(&drm_minors_xa, index, minor)
        if (minor->type == type && (device ? minor->dev == device : !strcmp(minor->dev->driver->name, driver)))
            return minor;
    return NULL;
}
void *gpud_find_minor(const void *device, const char *driver, unsigned int type)
{
    mutex_lock(&minors_lock);
    struct drm_minor *found = find_minor(device, driver, type);
    mutex_unlock(&minors_lock);
    return found;
}
void *lkpi_gpu_bind(int (*register_driver)(void), const char *driver, int *registered, int *error)
{
    struct drm_minor *minor = NULL;
    mutex_lock(&minors_lock);
    *error = register_driver();
    *registered = !*error;
    if (*registered) *error = lkpi_of_platform_populate();
    if (!*error) minor = find_minor(NULL, driver, DRM_MINOR_RENDER);
    if (minor) lkpi_irq_gpu_owned(minor->dev->dev);
    else if (!*error) *error = lkpi_platform_probe_error(driver);
    mutex_unlock(&minors_lock);
    return minor;
}
static bool runtime_started;

int lkpi_init(void)
{
    int error = lkpi_timer_init();
    if (error)
        return error;
    error = lkpi_workqueue_init();
    if (error)
        goto fail_timer;
    error = lkpi_rcu_init();
    if (error)
        goto fail_work;
    (void)current;
    return 0;
fail_work:
    lkpi_workqueue_fini();
fail_timer:
    lkpi_timer_fini();
    if (gpud_threads_drain(5000000000ULL))
        panic("pie-gpud: failed runtime threads did not stop");
    lkpi_tasks_fini();
    return error;
}
void lkpi_fini(void)
{
    lkpi_rcu_fini();
    lkpi_workqueue_fini();
    lkpi_timer_fini();
    if (gpud_threads_drain(5000000000ULL))
        panic("pie-gpud: runtime threads did not stop");
    lkpi_of_fini();
    lkpi_tasks_fini();
}
static bool runtime_leaked;
int gpud_runtime_start(void)
{
    int error = lkpi_init();
    runtime_started = error == 0;
    if (runtime_started)
        runtime_leaked = false;
    return error;
}
static int runtime_leak_check(void)
{
    unsigned long long leaked = lkpi_darwin_allocations();
    runtime_leaked = leaked != 0;
    if (leaked) {
        pr_err("runtime stop allocations=%llu expected=0\n", leaked);
        return -EBUSY;
    }
    return 0;
}
int gpud_runtime_stop(void)
{
    if (!runtime_started)
        return runtime_leaked ? runtime_leak_check() : 0;
    rcu_barrier();
    if (lkpi_timer_pending_count(true) || !lkpi_workqueues_quiet(true))
        return -EBUSY;
    lkpi_fini();
    runtime_started = false;
    return runtime_leak_check();
}
static void drm_globals_fini(void)
{
    if (xa_empty(&drm_minors_xa))
        xa_destroy(&drm_minors_xa);
    else
        pr_err("graphics: minor entries=%u expected=0 at exit\n", drm_minors_xa.count);
    gpud_files_fini();
    lkpi_of_fini();
}
int aperture_remove_all_conflicting_devices(const char *name)
{
    (void)name;
    return 0;
}
int gpud_no_descriptors_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
    (void)dev; (void)data; (void)file;
    pr_err("U4 external buffer and fence transport unavailable\n");
    return -EOPNOTSUPP;
}

void lkpi_irq_fini(void);
void lkpi_clk_fini(void);
void lkpi_of_platform_depopulate(void);
static int graphics_stage;
static bool preserve_scanout;
static unsigned int runtime_users, graphics_users;
int gpud_preserve_scanout(void) { return __atomic_load_n(&preserve_scanout, __ATOMIC_ACQUIRE); }
void gpud_preserve_scanout_set(int kept) { __atomic_store_n(&preserve_scanout, kept != 0, __ATOMIC_RELEASE); }
int gpud_graphics_ready(void) { return graphics_stage == 3; }
int gpud_graphics_start(void)
{
    if (graphics_stage) return gpud_graphics_ready() ? 0 : -EBUSY;
    __atomic_store_n(&preserve_scanout, false, __ATOMIC_RELEASE);
    int error = lkpi_initcall_dma_buf_init();
    if (error) return error;
    graphics_stage = 1;
    error = lkpi_module_init_drm_core_init();
    if (error) goto fail;
    graphics_stage = 3;
    return 0;
fail:
    pr_err("graphics: shared start stage=%d result=%d expected=0\n", graphics_stage, error);
    gpud_graphics_stop();
    return error;
}
int gpud_graphics_stop(void)
{
    if (!graphics_stage) return 0;
    int files = lkpi_files_open();
    if (files) {
        pr_err("graphics: shared teardown files=%d expected=0\n", files);
        return -EBUSY;
    }
    lkpi_of_platform_depopulate();
    lkpi_irq_fini();
    lkpi_clk_fini();
    flush_workqueue(system_unbound_wq);
    flush_workqueue(system_wq);
    if (graphics_stage >= 2) lkpi_module_exit_drm_core_exit();
    lkpi_exitcall_dma_buf_deinit();
    rcu_barrier();
    drm_globals_fini();
    graphics_stage = 0;
    return gpud_preserve_scanout() ? GPUD_DRIVER_SCANOUT_KEPT : 0;
}
static void *full_canvas_client;
void gpud_console_full_canvas_set(void *client) { WRITE_ONCE(full_canvas_client, client); }
int gpud_console_full_canvas(void *client) { return client && client == READ_ONCE(full_canvas_client); }
int piegpu_runtime_start(unsigned int user)
{
    if (runtime_users & user) return 0;
    int error = runtime_users ? 0 : gpud_runtime_start();
    if (!error) runtime_users |= user;
    return error;
}
int piegpu_runtime_stop(unsigned int user)
{
    if (!(runtime_users & user)) return 0;
    if (runtime_users != user) {
        runtime_users &= ~user;
        return 0;
    }
    int error = gpud_runtime_stop();
    if (!error) runtime_users = 0;
    return error;
}
int piegpu_graphics_start(unsigned int user)
{
    if (graphics_users & user) return 0;
    int error = gpud_graphics_start();
    if (!error) graphics_users |= user;
    return error;
}
int piegpu_graphics_stop(unsigned int user)
{
    if (!(graphics_users & user)) return 0;
    if (graphics_users != user) {
        graphics_users &= ~user;
        return 0;
    }
    int error = gpud_graphics_stop();
    if (error >= 0) graphics_users = 0;
    return error;
}
