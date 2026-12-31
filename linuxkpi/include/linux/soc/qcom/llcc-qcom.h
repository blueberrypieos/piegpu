/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SOC_QCOM_LLCC_QCOM_H
#define _LKPI_LINUX_SOC_QCOM_LLCC_QCOM_H
#include <linux/types.h>
#include <linux/err.h>
#define LLCC_GPUHTW 11
#define LLCC_GPU 12
struct llcc_slice_desc;
static inline struct llcc_slice_desc *llcc_slice_getd(u32 use) { return ERR_PTR(-ENODEV); }
static inline void llcc_slice_putd(struct llcc_slice_desc *slice) { }
static inline int llcc_get_slice_id(struct llcc_slice_desc *slice) { return -EINVAL; }
static inline int llcc_slice_activate(struct llcc_slice_desc *slice) { return -EINVAL; }
static inline int llcc_slice_deactivate(struct llcc_slice_desc *slice) { return -EINVAL; }
#endif
