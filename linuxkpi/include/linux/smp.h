/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SMP_H
#define _LKPI_LINUX_SMP_H
#include <linux/types.h>
int lkpi_cpu_id(void);
#define smp_processor_id() lkpi_cpu_id()
#define raw_smp_processor_id() lkpi_cpu_id()
#define get_cpu() lkpi_cpu_id()
#define put_cpu() do { } while (0)
#define num_online_cpus() 4
#define num_possible_cpus() 4
#define nr_cpu_ids 4
#define on_each_cpu(f, i, w) do { (f)(i); } while (0)
#endif
