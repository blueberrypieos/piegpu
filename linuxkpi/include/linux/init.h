/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_INIT_H
#define _LKPI_LINUX_INIT_H
#include <linux/compiler.h>
#include <linux/types.h>

#define __initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define __exitcall(fn) void lkpi_exitcall_##fn(void) { fn(); }
#define core_initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define postcore_initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define arch_initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define subsys_initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define fs_initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define device_initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define late_initcall(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define late_initcall_sync(fn) int lkpi_initcall_##fn(void) { return fn(); }
#define __setup(str, fn)
#define early_param(str, fn)
#endif
