/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_GPUD_GPU_SUSPEND_H
#define PIEGPU_GPUD_GPU_SUSPEND_H
#include "gpud_abi_compat.h"
int gpud_gpu_suspend(unsigned long long deadline);
int gpud_gpu_resume(unsigned int flags);
#endif
