/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_PIE_PANFROST_H
#define LKPI_PIE_PANFROST_H
#include <linux/types.h>
#include <linux/gfp.h>
struct gpud_gpu_budget;
struct drm_device;
struct drm_file;
struct dma_buf;
struct panfrost_mmu;
struct panfrost_device;
struct sg_table;
int pie_panfrost_startup(struct drm_device *);
void pie_panfrost_cancel(struct drm_file *);
int pie_panfrost_error(struct drm_device *);
void pie_panfrost_fail(struct drm_device *,int);
int pie_panfrost_wake(struct drm_device *);
int pie_panfrost_collect(struct drm_device *,int);
int pie_panfrost_file_setup(struct drm_file *,struct gpud_gpu_budget *);
int pie_panfrost_session_error(struct drm_file *);
void *pie_panfrost_table_alloc(void *,size_t,gfp_t);
void pie_panfrost_table_free(void *,void *,size_t);
int pie_panfrost_import(struct drm_device *,struct drm_file *,struct dma_buf *,u32,u32 *);
void pie_panfrost_reach(struct panfrost_mmu *,struct sg_table *,int);
int pie_panfrost_system_suspend(struct drm_device *,unsigned long long);
int pie_panfrost_system_resume(struct drm_device *,unsigned int);
int pie_panfrost_job_queues(struct panfrost_device *,int);
void pie_panfrost_mmu_detach(struct panfrost_device *);
int pie_panfrost_job_drain(struct panfrost_device *);
void pie_panfrost_recovery_stop(struct panfrost_device *);
int pie_panfrost_recovery_hold(struct panfrost_device *);
void pie_panfrost_recovery_release(struct panfrost_device *);
int pie_panfrost_recovery_busy(struct panfrost_device *);
int pie_panfrost_jobs_idle(struct drm_device *);
void pie_panfrost_unpowered(struct drm_device *);
#endif
