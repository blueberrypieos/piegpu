/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_GPU_ADDRESS_H
#define GPUD_GPU_ADDRESS_H
#define GPUD_GPU_PTE_BITS 36U
#define GPUD_GPU_PTE_PFN_MASK 0x00ffffffU
static inline unsigned long long gpud_gpu_address_mask(unsigned int bits)
{
    if (bits<30 || bits>45) return 0;
    if (bits>GPUD_GPU_PTE_BITS) bits=GPUD_GPU_PTE_BITS;
    return (1ULL<<bits)-1;
}
static inline int gpud_gpu_address_fits(unsigned long long bus,unsigned long long length,unsigned long long mask)
{
    return length && mask && bus<=mask && length-1<=mask-bus;
}
static inline unsigned long long gpud_gpu_pte_address(unsigned int pte)
{
    return (unsigned long long)(pte&GPUD_GPU_PTE_PFN_MASK)<<12;
}
#endif
