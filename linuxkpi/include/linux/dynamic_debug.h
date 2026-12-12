/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_DYNAMIC_DEBUG_H
#define _LKPI_LINUX_DYNAMIC_DEBUG_H
#define DECLARE_DYNDBG_CLASSMAP(...)
#define DYNDBG_CLASSMAP_DEFINE(...)
#define DYNDBG_CLASSMAP_USE(...)
#define DYNAMIC_DEBUG_BRANCH(d) 0
#define dynamic_pr_debug(...) do { } while (0)
#endif
