/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_GPUD_H
#define PIEGPU_GPUD_H
#include "gpud_abi_compat.h"
#ifdef __cplusplus
extern "C" {
#endif
void gpud_task_thread_exit(void);
int gpud_runtime_start(void);
int gpud_runtime_stop(void);
int gpud_selftest_lkpi(void);
int gpud_dt(void);
int gpud_test_registry_strings(void);
int lkpi_errno_to_bsd(int linux_errno);
int lkpi_errno_from_bsd(int bsd_errno);
int gpud_graphics_start(void);
int gpud_graphics_stop(void);
int gpud_graphics_ready(void);
int gpud_vc4_start(void);
int gpud_vc4_stop(void);
void *gpud_vc4_device(void);
void gpud_minors_lock(void);
void gpud_minors_unlock(void);
void *gpud_find_minor(const void *device, const char *driver, unsigned int type);
void gpud_vc4_finish_takeover(void *device);
int gpud_preserve_scanout(void);
void gpud_preserve_scanout_set(int kept);
#define PIEGPU_USER_VC4 1U
#define PIEGPU_USER_V3D 2U
#define PIEGPU_USER_PANFROST 4U
#define PIEGPU_USER_DISPLAY 8U
#define PIEGPU_USER_COMMAND 16U
#define PIEGPU_USER_ADRENO 64U
int piegpu_runtime_start(unsigned int user);
int piegpu_runtime_stop(unsigned int user);
int piegpu_graphics_start(unsigned int user);
int piegpu_graphics_stop(unsigned int user);
int gpud_console_restore(void);
void gpud_console_quiesce(void);
int gpud_console_full_canvas(void *client);
void gpud_console_full_canvas_set(void *client);
struct drm_connector;
struct drm_display_mode;
const struct drm_display_mode *gpud_connector_fallback_mode(struct drm_connector *connector, int width, int height);
int gpud_console_status(unsigned int *outputs);
int gpud_console_check(unsigned int *outputs);
int gpud_console_waiting(void);
int gpud_console_kept_mode(unsigned int connector, struct gpud_display_mode *mode);
unsigned long long gpud_console_short_count(void);
void gpud_console_defer(int defer);
int gpud_console_pending(void);
int gpud_console_freeze(unsigned int *outputs);
int gpud_console_current(struct gpud_framebuffer *fb, unsigned long long *bus);
int gpud_console_test_reuse(void);
int gpud_console_test_resize(void);
struct gpud_hvs_irqs { unsigned long long calls, unhandled, eof, short_frames; };
int gpud_vc4_hvs_irq_stats(void *device, struct gpud_hvs_irqs *stats);
#define GPUD_V3D_IDLE_NS 5000000000ULL
#define GPUD_V3D_COLLECT_IDLE_NS 250000000ULL
#define GPUD_V3D_COLLECT_DOUBLINGS 5U
#define GPUD_V3D_COLLECT_BATCHES 4U
#define GPUD_GPU_INPUT_REPORT_NS 10000000000ULL
#define GPUD_COLLECT_REPORT_NS 60000000000ULL
#define GPUD_V3D_COLLECT_OBJECTS 64U
#define GPUD_V3D_COLLECT_BYTES (64ULL*1024*1024)
#define GPUD_V3D_COLLECT_LOW_OBJECTS 16U
#define GPUD_V3D_COLLECT_LOW_BYTES (16ULL*1024*1024)
#define GPUD_GPU_RECLAIM_NS 1000000000ULL
#define GPUD_GPU_RECLAIM_ATTEMPTS 3U
#define GPUD_PANFROST_IDLE_MS 1000
#define GPUD_PANFROST_STOP_DRAIN_MS 1000
#define GPUD_ADRENO_IDLE_MS 500
#define GPUD_ADRENO_STOP_DRAIN_MS 2000
#define GPUD_ADRENO_PARK_MS 5
static inline unsigned long long gpud_v3d_maintenance_due(int scan,int powered,int stay_powered,int idle_armed,
    unsigned long long idle_since,unsigned long long now)
{
    if (scan) return now;
    if (!powered || stay_powered) return ~0ULL;
    if (!idle_armed) return now;
    return idle_since>~0ULL-1-GPUD_V3D_IDLE_NS?~0ULL-1:idle_since+GPUD_V3D_IDLE_NS;
}
int gpud_selftest_vc4(unsigned int seconds);
#ifdef __cplusplus
}
#endif
#endif
