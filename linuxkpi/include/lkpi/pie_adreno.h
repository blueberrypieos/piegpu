/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_PIE_ADRENO_H
#define LKPI_PIE_ADRENO_H
#include <linux/types.h>
struct device;
struct dma_buf;
struct drm_device;
struct drm_file;
struct drm_gpuvm;
struct msm_gem_submit;
struct msm_gpu;
struct msm_ringbuffer;
#define PIE_ADRENO_RING_WORDS 8192U
#define PIE_ADRENO_RING_LIMIT (PIE_ADRENO_RING_WORDS - 1U - 128U)
#define PIE_ADRENO_RING_JOBS 8U
#define PIE_ADRENO_JOB_WORDS(commands) (64ULL + 4ULL * (commands) + 3ULL * (((commands) + 31ULL) / 32ULL))
#define PIE_ADRENO_JOB_CREDITS(commands) (PIE_ADRENO_JOB_WORDS(commands) > PIE_ADRENO_RING_LIMIT / PIE_ADRENO_RING_JOBS ? \
	(u32)PIE_ADRENO_JOB_WORDS(commands) : PIE_ADRENO_RING_LIMIT / PIE_ADRENO_RING_JOBS)
void pie_adreno_restart_wait(struct msm_gpu *);
int pie_adreno_job_begin(struct msm_gpu *, struct msm_gem_submit *);
bool pie_adreno_ring_room(struct msm_gem_submit *, unsigned long long wait_ns);
void pie_adreno_job_unpin(struct msm_gem_submit *);
void pie_adreno_job_failed(struct msm_gem_submit *);
bool pie_adreno_job_cancelled(struct msm_gem_submit *);
void pie_adreno_jobs_fail(struct msm_gpu *);
void pie_adreno_table_used(struct drm_gpuvm *, u32 job);
void pie_adreno_tables_drop(struct msm_ringbuffer *);
void pie_adreno_work_end(struct msm_gpu *);
struct device *pie_adreno_gmu(struct drm_device *);
int pie_adreno_file_setup(struct drm_device *, struct drm_file *);
void pie_adreno_cancel(struct drm_file *);
int pie_adreno_session_error(struct drm_file *);
int pie_adreno_import(struct drm_device *, struct drm_file *, struct dma_buf *, u32 *handle, u64 *address);
int pie_adreno_collect(struct drm_device *);
unsigned long long pie_adreno_due(struct drm_device *, unsigned long long now);
int pie_adreno_quiesce(struct drm_device *, unsigned long long deadline);
int pie_adreno_unquiesce(struct drm_device *);
#endif
