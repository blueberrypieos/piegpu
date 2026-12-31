/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_GPU_DRIVER_H
#define GPUD_GPU_DRIVER_H
#include <linux/types.h>
#include <linux/list.h>
#include <linux/dma-fence.h>
#include <linux/ratelimit_types.h>
#include "gpud_gpu_backend.h"
struct file;
struct dma_buf;
struct gpud_gpu_budget;
struct gpu_bo { u32 handle, identity; u64 address, size; bool heap, executable; };
struct gpu_bo_slot {
    struct gpu_bo bo;
    unsigned short head[2], next[2];
};
struct gpu_bo_table {
    struct gpu_bo_slot *slots;
    u32 capacity, count, free_head;
};
struct gpu_perfmon { u32 id, counters; };
struct gpu_job { struct dma_fence *fence,*dependency; void *timelines; u64 id, cookie, input_deadline; unsigned int reported; int resolved; struct dma_fence_cb wake; };
struct gpu_session {
    struct list_head link;
    struct file *file;
    struct gpu_bo_table bos;
    struct gpu_perfmon perfmons[GPUD_GPU_MAX_QUERIES];
    u32 queries[GPUD_GPU_MAX_QUERIES];
    struct gpu_job jobs[GPUD_GPU_MAX_JOBS];
    u64 bytes;
    int fault;
    struct gpud_gpu_budget *budget;
    struct lkpi_log_limit log_limit;
};
struct gpud_gpu_driver_ops {
    int (*error)(struct gpu_session *);
    int (*initialize)(void);
    unsigned long long (*due)(unsigned long long);
    int (*start)(void);
    int (*stop)(int);
    int (*open)(struct gpu_session *);
    void (*close)(struct gpu_session *);
    int (*closed)(int);
    int (*check_import)(unsigned int,unsigned long long);
    int (*import)(struct gpu_session *,struct dma_buf *,unsigned int,struct gpu_bo *);
    int (*check)(struct gpu_session *,struct gpud_gpu_call *,unsigned int *,struct gpud_gpu_extension **);
    int (*submit)(struct gpu_session *,struct gpud_gpu_call *,unsigned int,struct gpud_gpu_extension *,unsigned int,unsigned int);
    int (*param)(struct gpu_session *,struct gpud_gpu_call *,struct gpud_gpu_result_data *);
    int (*heap)(struct gpu_session *,struct gpud_gpu_call *,struct gpu_bo *);
    int (*extra)(struct gpu_session *,struct gpud_gpu_call *,struct gpud_gpu_result_data *);
    int (*collect)(void);
    void (*cancel)(struct gpu_session *);
    void (*stats)(struct gpud_gpu_stats *);
    void (*reclaim_reserves)(void);
    int (*reclaim)(unsigned long long);
    int (*suspend)(unsigned long long);
    int (*resume)(unsigned int);
    int (*release)(struct gpu_session *,struct gpu_bo *);
    unsigned int submit_opcode;
};
extern const struct gpud_gpu_driver_ops gpud_panfrost_ops;
extern const struct gpud_gpu_driver_ops gpud_adreno_ops;
struct device;
struct v3d_dev;
struct piegpu_v3d_hooks {
    int (*register_driver)(void);
    void (*unregister_driver)(void);
    int (*power_resume)(struct device *dev);
    void (*sched_drain)(struct v3d_dev *v3d);
    int (*collect_pause)(struct v3d_dev *v3d);
    int (*collect_resume)(struct v3d_dev *v3d);
    int (*power_quiesce)(struct v3d_dev *v3d);
    bool (*overflow_trim)(struct v3d_dev *v3d,unsigned int limit);
};
extern const struct piegpu_v3d_hooks piegpu_v3d_hooks;
void piegpu_gpu_use_v3d(const struct piegpu_v3d_hooks *hooks);
void piegpu_gpu_use(const struct gpud_gpu_driver_ops *ops);
void piegpu_gpu_use_adreno(const struct gpud_gpu_driver_ops *ops);
struct gpu_bo *gpud_gpu_find_bo(struct gpu_session *,unsigned int);
unsigned int gpud_gpu_session_count(void);
#endif
