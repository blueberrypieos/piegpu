/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_GPU_LIFECYCLE_H
#define GPUD_GPU_LIFECYCLE_H
#include <pie/gpud_driver.h>
struct gpud_gpu_lifecycle { unsigned int state; int error; };
static inline int gpud_gpu_lifecycle_move(struct gpud_gpu_lifecycle *s,unsigned int to,int error)
{
    if (to>GPUD_GPU_FAILED) return -22;
    if (to==GPUD_GPU_FAILED && !error) error=-5;
    if (error) {
        int empty=0;
        __atomic_compare_exchange_n(&s->error,&empty,error,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    }
    unsigned int from=__atomic_load_n(&s->state,__ATOMIC_ACQUIRE);
    for (;;) {
        int failed=__atomic_load_n(&s->error,__ATOMIC_ACQUIRE);
        if (failed) { to=GPUD_GPU_FAILED; error=failed; }
        if (from==GPUD_GPU_FAILED) return error?:-5;
        if (__atomic_compare_exchange_n(&s->state,&from,to,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return error;
    }
}

int gpud_gpu_state_set(unsigned int,int);
int piegpu_gpu_state_set(unsigned int,int);
int gpud_gpu_device_error(void);
#endif
