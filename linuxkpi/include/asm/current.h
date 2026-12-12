/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_ASM_CURRENT_H
#define _LKPI_ASM_CURRENT_H
struct task_struct;
struct task_struct *lkpi_current(void);
#define current lkpi_current()
#define get_current() lkpi_current()
#endif
