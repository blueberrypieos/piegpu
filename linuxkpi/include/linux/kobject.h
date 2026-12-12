/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_KOBJECT_H
#define _LKPI_LINUX_KOBJECT_H
#include <linux/types.h>
#include <linux/slab.h>
#include <linux/list.h>
#include <linux/kref.h>
#include <linux/sysfs.h>
#include <linux/completion.h>

struct kobject {
	const char *name;
	struct kobject *parent;
	struct kref kref;
};
struct kobj_type;
struct kobj_uevent_env;
enum kobject_action { KOBJ_ADD, KOBJ_REMOVE, KOBJ_CHANGE, KOBJ_MOVE, KOBJ_ONLINE, KOBJ_OFFLINE, KOBJ_BIND, KOBJ_UNBIND };
static inline int kobject_uevent(struct kobject *kobj, enum kobject_action action) { return 0; }
static inline int kobject_uevent_env(struct kobject *kobj, enum kobject_action action, char *envp[]) { return 0; }
static inline const char *kobject_name(const struct kobject *kobj) { return kobj->name; }
static inline struct kobject *kobject_get(struct kobject *k) { return k; }
static inline void kobject_put(struct kobject *k) { }
#endif
