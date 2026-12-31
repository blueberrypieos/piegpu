/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SOC_QCOM_QCOM_AOSS_H
#define _LKPI_LINUX_SOC_QCOM_QCOM_AOSS_H
#include <linux/err.h>
struct device;
struct qmp;
static inline struct qmp *qmp_get(struct device *dev) { return ERR_PTR(-ENODEV); }
static inline void qmp_put(struct qmp *qmp) { }
#define qmp_send(qmp, format...) (-ENODEV)
#endif
