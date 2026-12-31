/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_DEVICE_H
#define _LKPI_LINUX_DEVICE_H

#include <linux/types.h>
#include <linux/kobject.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/kref.h>
#include <linux/gfp.h>
#include <linux/err.h>
#include <linux/dev_printk.h>
#include <linux/device/bus.h>
#include <linux/device/class.h>
#include <linux/device/driver.h>
#include <linux/device/devres.h>
#include <linux/ioport.h>
#include <linux/pm.h>
#include <linux/overflow.h>
#include <linux/cleanup.h>
#include <linux/seq_file.h>
#include <linux/module.h>

struct device_node;
struct fwnode_handle;
struct device_attribute;
struct device_dma_parameters {
	unsigned int max_segment_size;
	unsigned int min_align_mask;
	unsigned long segment_boundary_mask;
};
struct device_type {
	const char *name;
	const struct attribute_group **groups;
	void (*release)(struct device *dev);
};
struct dev_pm_info {
	int usage_count;
	bool runtime_enabled;
	enum rpm_status runtime_status;
	bool no_callbacks;
	bool use_autosuspend;
	unsigned int autosuspend_ms;
	u64 last_busy_ns;
};
struct device {
	struct kobject kobj;
	struct device *parent;
	const char *init_name;
	const struct device_type *type;
	const struct bus_type *bus;
	struct device_driver *driver;
	void *platform_data;
	void *driver_data;
	struct dev_pm_info power;
	struct dev_pm_domain *pm_domain;
	u64 *dma_mask;
	u64 coherent_dma_mask;
	u64 bus_dma_limit;
	struct device_dma_parameters *dma_parms;
	struct list_head dma_pools;
	struct device_node *of_node;
	struct fwnode_handle *fwnode;
	dev_t devt;
	u32 id;
	spinlock_t devres_lock;
	struct list_head devres_head;
	const struct class *class;
	const struct attribute_group **groups;
	void (*release)(struct device *dev);
	bool dma_coherent;
	bool lkpi_initialized;
	char lkpi_name[64];
	void *lkpi_service;
	void *lkpi_dma_service;
	u64 lkpi_dma_reach;
	bool lkpi_dma_told;
};

static inline const char *dev_name(const struct device *dev)
{ return dev->kobj.name ? dev->kobj.name : dev->init_name ? dev->init_name : "(device)"; }
__printf(2, 3) int dev_set_name(struct device *dev, const char *name, ...);
const char *dev_driver_string(const struct device *dev);
static inline void *dev_get_drvdata(const struct device *dev) { return dev->driver_data; }
static inline void dev_set_drvdata(struct device *dev, void *data) { dev->driver_data = data; }
static inline void *dev_get_platdata(const struct device *dev) { return dev->platform_data; }
static inline struct device_node *dev_of_node(struct device *dev) { return dev->of_node; }
static inline int dev_to_node(struct device *dev) { return -1; }
static inline void set_dev_node(struct device *dev, int node) { }
static inline bool device_is_registered(struct device *dev) { return dev->lkpi_initialized; }
static inline void device_lock(struct device *dev) { }
static inline void device_unlock(struct device *dev) { }
static inline int device_trylock(struct device *dev) { return 1; }
static inline void device_lock_assert(struct device *dev) { }
#define dev_fwnode(dev) ((dev)->fwnode)
void device_initialize(struct device *dev);
int device_add(struct device *dev);
void device_del(struct device *dev);
int device_register(struct device *dev);
void device_unregister(struct device *dev);
struct device *get_device(struct device *dev);
void put_device(struct device *dev);
static inline bool device_match_of_node(struct device *dev, const void *np) { return dev->of_node == np; }
static inline int device_match_name(struct device *dev, const void *name) { return !strcmp(dev_name(dev), name); }
static inline int device_match_fwnode(struct device *dev, const void *fwnode) { return dev->fwnode == fwnode; }
static inline int device_match_any(struct device *dev, const void *unused) { return 1; }
int device_create_file(struct device *dev, const struct device_attribute *attr);
void device_remove_file(struct device *dev, const struct device_attribute *attr);
static inline int device_add_groups(struct device *dev, const struct attribute_group **groups) { return 0; }
static inline void device_remove_groups(struct device *dev, const struct attribute_group **groups) { }
static inline int devm_device_add_group(struct device *dev, const struct attribute_group *grp) { return 0; }
#define DL_FLAG_PM_RUNTIME BIT(2)
struct device_link;
static inline void device_link_del(struct device_link *link) { }
static inline struct device_link *device_link_add(struct device *consumer, struct device *supplier, u32 flags)
{ return consumer && supplier ? (struct device_link *)consumer : NULL; }
static inline int device_property_read_u32(struct device *dev, const char *propname, u32 *val) { return -EINVAL; }
static inline bool device_property_present(const struct device *dev, const char *propname) { return false; }
static inline bool dev_is_platform(const struct device *dev) { return true; }
static inline int dev_is_pci(const struct device *dev) { return 0; }
#define dev_set_removable(dev, r) do { } while (0)
#define device_set_wakeup_capable(dev, c) do { } while (0)
#define device_set_wakeup_enable(dev, c) do { } while (0)
#define device_init_wakeup(dev, c) 0
struct device_attribute {
	struct attribute attr;
	ssize_t (*show)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*store)(struct device *dev, struct device_attribute *attr, const char *buf, size_t count);
};
#define DEVICE_ATTR(_name, _mode, _show, _store) struct device_attribute dev_attr_##_name = __ATTR(_name, _mode, _show, _store)
#define DEVICE_ATTR_RO(_name) struct device_attribute dev_attr_##_name = __ATTR_RO(_name)
#define DEVICE_ATTR_RW(_name) struct device_attribute dev_attr_##_name = __ATTR_RW(_name)
#define DEVICE_ATTR_WO(_name) struct device_attribute dev_attr_##_name = __ATTR_WO(_name)
DEFINE_FREE(put_device, struct device *, if (_T) put_device(_T))
#endif
