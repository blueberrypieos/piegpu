/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_INTERCONNECT_H
#define _LKPI_LINUX_INTERCONNECT_H
#include <linux/types.h>
struct device;
struct icc_path;
#define Bps_to_icc(x) ((x) / 1000)
#define kBps_to_icc(x) (x)
#define MBps_to_icc(x) ((x) * 1000)
static inline struct icc_path *of_icc_get(struct device *dev, const char *name) { return NULL; }
static inline struct icc_path *devm_of_icc_get(struct device *dev, const char *name) { return NULL; }
static inline void icc_put(struct icc_path *path) { }
static inline int icc_set_bw(struct icc_path *path, u32 average, u32 peak) { return 0; }
#endif
