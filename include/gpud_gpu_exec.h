/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_GPU_EXEC_H
#define GPUD_GPU_EXEC_H
#include <pie/gpud_gpu.h>
static inline int gpud_gpu_exec_size(unsigned int flags,unsigned long long size,unsigned long long *alignment)
{
    *alignment=16384;
    if (flags&~GPUD_GPU_IMPORT_EXECUTABLE || !size || size%16384) return -22;
    if (!(flags&GPUD_GPU_IMPORT_EXECUTABLE)) return 0;
    if (size>(16ULL<<20)) return -7;
    while (*alignment<size) *alignment<<=1;
    return 0;
}
static inline int gpud_gpu_exec_address(unsigned int flags,unsigned long long size,unsigned long long address)
{
    unsigned long long alignment;
    int error=gpud_gpu_exec_size(flags,size,&alignment);
    if (error) return error;
    if (!(flags&GPUD_GPU_IMPORT_EXECUTABLE)) return 0;
    if (address&(alignment-1)) return -22;
    if (address>0xffffffffULL || size>(1ULL<<32)-address || size>(16ULL<<20)-(address&((16ULL<<20)-1))) return -34;
    return 0;
}
#endif
