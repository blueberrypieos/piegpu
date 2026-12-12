/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_LINUX_MODULE_H
#define _LKPI_LINUX_MODULE_H
#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/init.h>
#include <linux/export.h>
#include <linux/moduleparam.h>
#include <linux/kmod.h>
#include <linux/stringify.h>
#include <linux/kernel.h>
struct module;
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_LICENSE(x)
#define MODULE_VERSION(x)
#define MODULE_ALIAS(x)
#define MODULE_SOFTDEP(x)
#define MODULE_FIRMWARE(x)
#define MODULE_IMPORT_NS(x)
#define MODULE_INFO(t, i)
#define MODULE_DEVICE_TABLE(type, name)
#define MODULE_PARM_DESC(p, d)

#define module_init(fn) int lkpi_module_init_##fn(void) { return fn(); }
#define module_exit(fn) void lkpi_module_exit_##fn(void) { fn(); }
#define try_module_get(m) true
#define module_put(m) do { } while (0)
#define __module_get(m) do { } while (0)
#define module_name(m) "pie-gpud"
#define symbol_get(x) (&(x))
#define symbol_put(x) do { } while (0)
#define IS_MODULE_FN(x) 0
static inline bool is_module_address(unsigned long addr) { return false; }
#define module_driver(__driver, __register, __unregister, ...) \
static int __init __driver##_init(void) { return __register(&(__driver), ##__VA_ARGS__); } \
module_init(__driver##_init); \
static void __exit __driver##_exit(void) { __unregister(&(__driver), ##__VA_ARGS__); } \
module_exit(__driver##_exit);
#endif
