/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SYSFS_H
#define _LKPI_LINUX_SYSFS_H
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/stat.h>
struct kobject;
struct attribute {
	const char *name;
	umode_t mode;
};
struct attribute_group {
	const char *name;
	umode_t (*is_visible)(struct kobject *, struct attribute *, int);
	struct attribute **attrs;
	struct bin_attribute **bin_attrs;
};
struct bin_attribute {
	struct attribute attr;
	size_t size;
};
#define __ATTR(_name, _mode, _show, _store) { .attr = { .name = __stringify(_name), .mode = (_mode) }, .show = _show, .store = _store }
#define __ATTR_RO(_name) { .attr = { .name = __stringify(_name), .mode = 0444 }, .show = _name##_show }
#define __ATTR_WO(_name) { .attr = { .name = __stringify(_name), .mode = 0200 }, .store = _name##_store }
#define __ATTR_RW(_name) __ATTR(_name, 0644, _name##_show, _name##_store)
#define ATTRIBUTE_GROUPS(_name)
static inline int sysfs_create_group(struct kobject *kobj, const struct attribute_group *grp) { return 0; }
static inline void sysfs_remove_group(struct kobject *kobj, const struct attribute_group *grp) { }
static inline int sysfs_create_link(struct kobject *kobj, struct kobject *target, const char *name) { return 0; }
static inline void sysfs_remove_link(struct kobject *kobj, const char *name) { }
static inline void sysfs_notify(struct kobject *kobj, const char *dir, const char *attr) { }
__printf(2, 3) int sysfs_emit(char *buf, const char *fmt, ...);
__printf(3, 4) int sysfs_emit_at(char *buf, int at, const char *fmt, ...);
#endif
