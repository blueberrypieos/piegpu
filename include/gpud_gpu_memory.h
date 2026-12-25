/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_GPUD_GPU_MEMORY_H
#define PIEGPU_GPUD_GPU_MEMORY_H
#include "gpud_abi_compat.h"
int gpud_gpu_surface_charge(void *buffer, void *budget, unsigned long long bytes);
int gpud_gpu_surface_init(void);
void gpud_gpu_surface_flush(void);
void gpud_gpu_surface_fini(void);
unsigned int gpud_gpu_surface_display_due(void);
unsigned long long gpud_gpu_surface_display_at(void);
void gpud_gpu_surface_display_tried(void);
int gpud_gpu_surface_range(void *buffer, unsigned long long *address, unsigned long long *length);
void *gpud_gpu_surface_export(unsigned int port, unsigned int identity);
static inline unsigned int gpud_gpu_dma_bits(void)
{
    unsigned long long mask = gpud_gpu_dma_mask();
    return mask ? 64U - (unsigned int)__builtin_clzll(mask) : 0;
}
#endif
