/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_CPUMASK_H
#define _LKPI_LINUX_CPUMASK_H
#include <linux/bitmap.h>
typedef struct cpumask { unsigned long bits[1]; } cpumask_t;
#define cpu_online_mask ((const struct cpumask *)NULL)
#define cpu_possible_mask ((const struct cpumask *)NULL)
#define for_each_possible_cpu(cpu) for ((cpu) = 0; (cpu) < 4; (cpu)++)
#define for_each_online_cpu(cpu) for_each_possible_cpu(cpu)
#define cpumask_of(cpu) ((const struct cpumask *)NULL)
#endif
