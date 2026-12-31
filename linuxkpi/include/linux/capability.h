/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_CAPABILITY_H
#define _LKPI_LINUX_CAPABILITY_H
#include <linux/types.h>
#define CAP_SYS_RAWIO 17
#define CAP_SYS_ADMIN 21
#define CAP_SYS_NICE 23
#define CAP_PERFMON 38
bool capable(int cap);
#define perfmon_capable() capable(CAP_SYS_ADMIN)
#define ns_capable(ns, cap) capable(cap)
#endif
