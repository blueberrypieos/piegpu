/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_GPUD_ABI_COMPAT_H
#define PIEGPU_GPUD_ABI_COMPAT_H
#include <pie/gpud_platform.h>
#include <pie/gpud_driver.h>
#ifndef gpud_gpu_budget
#define gpud_gpu_budget gpud_gpu_account
#endif
struct gpud_memory_budget {
    unsigned long long objects, bytes, object_limit, byte_limit;
};
#define PIEGPU_DMA_MASK_DEFAULT ((1ULL << 30) - 1)
#define PIEGPU_TARGET_HVS 2U
#define PIEGPU_TARGET_REACH_VERIFIED (1U << 2)
#define PIEGPU_TARGET_PLANE_FORMATS (1U << 3)
static inline unsigned long long piegpu_gpu_dma_mask(void)
{
    struct gpud_target_info info;
    return gpud_platform_target(GPUD_TARGET_GPU, &info) ? PIEGPU_DMA_MASK_DEFAULT : info.dma_mask;
}
static inline int piegpu_gpu_target_flags(unsigned int flags)
{
    struct gpud_target_info info;
    return !gpud_platform_target(GPUD_TARGET_GPU, &info) && (info.flags & flags) == flags;
}
static inline int piegpu_plane_formats(void)
{
    struct gpud_target_info info;
    return !gpud_platform_target(PIEGPU_TARGET_HVS, &info) && (info.flags & PIEGPU_TARGET_PLANE_FORMATS);
}
#define gpud_gpu_dma_mask() piegpu_gpu_dma_mask()
#define gpud_gpu_dma_verified() piegpu_gpu_target_flags(PIEGPU_TARGET_REACH_VERIFIED)
#define gpud_v3d_stay_powered() piegpu_gpu_target_flags(GPUD_TARGET_KEEP_POWERED)
static inline struct gpud_gpu_memory_status piegpu_memory_status(void)
{
    struct gpud_gpu_memory_status status;
    gpud_gpu_memory_status(&status);
    return status;
}
static inline void piegpu_retirement_held(unsigned int *objects, unsigned long long *bytes)
{
    struct gpud_gpu_memory_status status = piegpu_memory_status();
    *objects = (unsigned int)status.held_objects;
    *bytes = status.held_bytes;
}
static inline void piegpu_memory_budget(struct gpud_memory_budget *budget)
{
    struct gpud_gpu_memory_status status = piegpu_memory_status();
    budget->objects = status.objects;
    budget->bytes = status.bytes;
    budget->object_limit = status.object_limit;
    budget->byte_limit = status.byte_limit;
}
#define gpud_gpu_mmu_active() gpud_gpu_mmu(1)
#define gpud_gpu_mmu_disabled() gpud_gpu_mmu(0)
#define gpud_gpu_retire_buffers() gpud_gpu_retire(0, 0)
#define gpud_gpu_retry_buffers() gpud_gpu_retire(GPUD_GPU_RETIRE_DUE, 0)
#define gpud_gpu_retire_batch(limit) gpud_gpu_retire(GPUD_GPU_RETIRE_DUE | GPUD_GPU_RETIRE_YIELD, (limit))
#define gpud_gpu_release_chunk() (piegpu_memory_status().batch)
#define gpud_gpu_retirement_pending() (piegpu_memory_status().pending != 0)
#define gpud_gpu_retirement_held piegpu_retirement_held
#define gpud_memory_budget(budget) piegpu_memory_budget(budget)
#define gpud_interrupt_quiesce piegpu_interrupt_quiesce
#define gpud_gpu_suspend_drain piegpu_gpu_suspend_drain
#define gpud_gpu_reach_session piegpu_gpu_reach_session
void piegpu_interrupt_quiesce(void);
int piegpu_gpu_suspend_drain(int (*idle)(void *), void *context, unsigned long long deadline,
    unsigned long long (*now)(void), void (*pause)(void));
unsigned long long piegpu_gpu_reach_session(void);
#ifdef __KERNEL__
int lkpi_errno_to_bsd(int linux_errno);
int lkpi_errno_from_bsd(int bsd_errno);
static inline int piegpu_retirement_error(void) { return lkpi_errno_from_bsd(gpud_gpu_retirement_error()); }
static inline void piegpu_retirement_fail(int error) { gpud_gpu_retirement_fail(error ? -lkpi_errno_to_bsd(error) : 0); }
static inline int piegpu_validate_dma(unsigned long long address, unsigned long long bus, unsigned long long length)
{
    return lkpi_errno_from_bsd(gpud_gpu_validate_dma(address, bus, length));
}
#define gpud_gpu_retirement_error piegpu_retirement_error
#define gpud_gpu_retirement_fail piegpu_retirement_fail
#define gpud_gpu_validate_dma piegpu_validate_dma
#endif
#endif
