/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_MODULEPARAM_H
#define _LKPI_LINUX_MODULEPARAM_H
#include <linux/types.h>
#include <linux/stringify.h>

struct kernel_param;
struct kernel_param_ops {
	unsigned int flags;
	int (*set)(const char *val, const struct kernel_param *kp);
	int (*get)(char *buffer, const struct kernel_param *kp);
	void (*free)(void *arg);
};
struct kernel_param {
	const char *name;
	void *arg;
};
#define module_param(name, type, perm)
#define module_param_named(name, value, type, perm)
#define module_param_named_unsafe(name, value, type, perm)
#define module_param_unsafe(name, type, perm)
#define module_param_string(name, string, len, perm)
#define module_param_cb(name, ops, arg, perm)
#define module_param_array(name, type, nump, perm)
#define core_param(name, var, type, perm)
#define MODULE_PARM_DESC(p, d)
#define __MODULE_PARM_TYPE(name, _type)
#endif
