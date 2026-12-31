/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_BUNDLE_H
#define PIEGPU_BUNDLE_H
#include <pie/gpud_driver.h>
#define PIEGPU_GROUP "piegpu"
struct piegpu_command {
    const char *name;
    int (*run)(unsigned int seconds);
};
int piegpu_target_ready(unsigned int target);
int piegpu_command_check(const char *driver, const struct piegpu_command *extra, int argc, char **argv);
int piegpu_command(const char *driver, const struct piegpu_command *extra, int argc, char **argv);
struct piegpu_v3d_hooks;
struct gpud_gpu_driver_ops;
extern const struct piegpu_v3d_hooks piegpu_v3d_hooks;
extern const struct gpud_gpu_driver_ops gpud_panfrost_ops;
extern const struct gpud_gpu_driver_ops gpud_adreno_ops;
void piegpu_gpu_use_v3d(const struct piegpu_v3d_hooks *hooks);
void piegpu_gpu_use(const struct gpud_gpu_driver_ops *ops);
void piegpu_gpu_use_adreno(const struct gpud_gpu_driver_ops *ops);
int piegpu_gpu_clock_get(struct gpud_driver_clock *clock);
int piegpu_gpu_clock_set(unsigned long long rate_hz);
#define PIEGPU_GPU_TABLE(info_fn) { PIEGPU_GPU_CALLS(info_fn) }
#define PIEGPU_GPU_CALLS(info_fn) \
    .initialize = gpud_gpu_initialize, .open = gpud_gpu_open, .call = gpud_gpu_call, .cancel = gpud_gpu_cancel, \
    .poll = gpud_gpu_poll, .publish_outputs = gpud_gpu_publish_outputs, .idle = gpud_gpu_idle, \
    .close = gpud_gpu_close, .collect = gpud_gpu_collect, .quiet = gpud_gpu_quiet, \
    .maintenance_due = gpud_gpu_maintenance_due, .input_due = gpud_gpu_input_due, \
    .check_inputs = gpud_gpu_check_inputs, .shutdown = gpud_gpu_shutdown, .stats = gpud_gpu_stats, \
    .wait_begin = gpud_gpu_wait_begin, .wait_ready = gpud_gpu_wait_ready, .wait_end = gpud_gpu_wait_end, \
    .state_set = piegpu_gpu_state_set, .device_error = gpud_gpu_device_error, .suspend = gpud_gpu_suspend, \
    .resume = gpud_gpu_resume, .info = info_fn
#endif
