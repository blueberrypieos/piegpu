/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_DEVFREQ_H
#define LKPI_DEVFREQ_H
struct devfreq;
struct dev_pm_qos_request { int unused; };
struct devfreq_simple_ondemand_data { unsigned int upthreshold, downdifferential; };
#endif
