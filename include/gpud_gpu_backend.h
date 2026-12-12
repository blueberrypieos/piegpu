/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_GPUD_GPU_BACKEND_H
#define PIEGPU_GPUD_GPU_BACKEND_H
#include <pie/gpud_driver.h>
unsigned int gpud_gpu_driver(void);
int gpud_gpu_initialize(void);
int gpud_gpu_open(unsigned int client_class, struct gpud_gpu_account *account, void **session);
int gpud_gpu_call(void *session, struct gpud_gpu_call *call, const struct gpud_gpu_surface_ref *surface,
    const unsigned int *timeline_ports, struct gpud_gpu_result_data *reply);
void gpud_gpu_cancel(void *session);
int gpud_gpu_poll(void *session, unsigned long long *job, unsigned long long *cookie, int *result);
void gpud_gpu_publish_outputs(void *session);
int gpud_gpu_idle(void *session);
int gpud_gpu_close(void *session);
int gpud_gpu_collect(void);
int gpud_gpu_quiet(void);
unsigned long long gpud_gpu_maintenance_due(unsigned long long now);
unsigned long long gpud_gpu_input_due(void);
void gpud_gpu_check_inputs(void *session);
int gpud_gpu_reclaim(unsigned long long timeout_ns);
int gpud_gpu_reclaim_pressure(void);
int gpud_gpu_shutdown(void);
void gpud_gpu_stats(struct gpud_gpu_stats *stats);
int gpud_gpu_wait_begin(void *session, unsigned int handle, void **wait);
int gpud_gpu_wait_ready(void *wait);
void gpud_gpu_wait_end(void *wait);
#endif
