/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/delay.h>
#include <linux/pm_runtime.h>
#include <linux/pm_domain.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/slab.h>
#include <linux/notifier.h>
#include <linux/kdev_t.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>

static void lkpi_pm_runtime_reinit(struct device *dev);

static void
lkpi_device_release(struct kref *kref)
{
	struct device *dev = container_of(kref, struct device, kobj.kref);
	devres_release_all(dev);
	if (dev->lkpi_dma_service) {
		lkpi_darwin_service_release(dev->lkpi_dma_service);
		dev->lkpi_dma_service = NULL;
	}
	if (dev->release)
		dev->release(dev);
	else if (dev->type && dev->type->release)
		dev->type->release(dev);
	else if (dev->class && dev->class->dev_release)
		dev->class->dev_release(dev);
}

void
device_initialize(struct device *dev)
{
	kref_init(&dev->kobj.kref);
	spin_lock_init(&dev->devres_lock);
	INIT_LIST_HEAD(&dev->devres_head);
	INIT_LIST_HEAD(&dev->dma_pools);
	dev->power.runtime_status = RPM_SUSPENDED;
	if (dev->dma_mask == NULL)
		dev->dma_mask = &dev->coherent_dma_mask;
}

int
dev_set_name(struct device *dev, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(dev->lkpi_name, sizeof(dev->lkpi_name), fmt, ap);
	va_end(ap);
	dev->kobj.name = dev->lkpi_name;
	return 0;
}

struct device *
get_device(struct device *dev)
{
	if (dev)
		kref_get(&dev->kobj.kref);
	return dev;
}

void
put_device(struct device *dev)
{
	if (dev)
		kref_put(&dev->kobj.kref, lkpi_device_release);
}

int
device_add(struct device *dev)
{
    if (dev->init_name && dev->kobj.name == NULL)
        dev_set_name(dev, "%s", dev->init_name);
    get_device(dev->parent);
    dev->lkpi_initialized = true;
    return 0;
}

void
device_del(struct device *dev)
{
    if (dev->lkpi_initialized) {
        dev->lkpi_initialized = false;
        put_device(dev->parent);
    }
}

int
device_register(struct device *dev)
{
	device_initialize(dev);
	return device_add(dev);
}

void
device_unregister(struct device *dev)
{
	device_del(dev);
	put_device(dev);
}

int
device_create_file(struct device *dev, const struct device_attribute *attr)
{
	return 0;
}

void
device_remove_file(struct device *dev, const struct device_attribute *attr)
{
}

struct devres {
	struct list_head entry;
	dr_release_t release;
	const char *name;
	size_t size;
	int group;
	void *group_id;
	unsigned long long data[];
};
#define DEVRES_GROUP_NONE	0
#define DEVRES_GROUP_OPEN	1
#define DEVRES_GROUP_CLOSE	2

void *
__devres_alloc_node(dr_release_t release, size_t size, gfp_t gfp, int nid, const char *name)
{
	struct devres *dr = kmalloc(sizeof(*dr) + size, gfp | __GFP_ZERO);
	if (dr == NULL)
		return NULL;
	INIT_LIST_HEAD(&dr->entry);
	dr->release = release;
	dr->name = name;
	dr->size = size;
	return dr->data;
}

void
devres_free(void *res)
{
	if (res) {
		struct devres *dr = container_of(res, struct devres, data);
		kfree(dr);
	}
}

void
devres_add(struct device *dev, void *res)
{
	struct devres *dr = container_of(res, struct devres, data);
	spin_lock(&dev->devres_lock);
	list_add_tail(&dr->entry, &dev->devres_head);
	spin_unlock(&dev->devres_lock);
}

static struct devres *
devres_find_locked(struct device *dev, dr_release_t release, dr_match_t match, void *match_data)
{
	struct devres *dr;
	list_for_each_entry_reverse(dr, &dev->devres_head, entry) {
		if (dr->group != DEVRES_GROUP_NONE || dr->release != release)
			continue;
		if (match && !match(dev, dr->data, match_data))
			continue;
		return dr;
	}
	return NULL;
}

void *
devres_find(struct device *dev, dr_release_t release, dr_match_t match, void *match_data)
{
	spin_lock(&dev->devres_lock);
	struct devres *dr = devres_find_locked(dev, release, match, match_data);
	spin_unlock(&dev->devres_lock);
	return dr ? dr->data : NULL;
}

void *
devres_remove(struct device *dev, dr_release_t release, dr_match_t match, void *match_data)
{
	spin_lock(&dev->devres_lock);
	struct devres *dr = devres_find_locked(dev, release, match, match_data);
	if (dr)
		list_del_init(&dr->entry);
	spin_unlock(&dev->devres_lock);
	return dr ? dr->data : NULL;
}

int
devres_destroy(struct device *dev, dr_release_t release, dr_match_t match, void *match_data)
{
	void *res = devres_remove(dev, release, match, match_data);
	if (res == NULL)
		return -ENOENT;
	devres_free(res);
	return 0;
}

int
devres_release(struct device *dev, dr_release_t release, dr_match_t match, void *match_data)
{
	void *res = devres_remove(dev, release, match, match_data);
	if (res == NULL)
		return -ENOENT;
	release(dev, res);
	devres_free(res);
	return 0;
}

static struct devres *
devres_group_marker(struct device *dev, void *id, int kind)
{
	struct devres *dr;
	list_for_each_entry_reverse(dr, &dev->devres_head, entry)
		if (dr->group == kind && (id == NULL || dr->group_id == id))
			return dr;
	return NULL;
}

void *
devres_open_group(struct device *dev, void *id, gfp_t gfp)
{
	struct devres *g = kzalloc(sizeof(*g), gfp);
	if (g == NULL)
		return NULL;
	g->group = DEVRES_GROUP_OPEN;
	g->group_id = id ? id : g;
	g->name = "group";
	spin_lock(&dev->devres_lock);
	list_add_tail(&g->entry, &dev->devres_head);
	spin_unlock(&dev->devres_lock);
	return g->group_id;
}

void
devres_close_group(struct device *dev, void *id)
{
	struct devres *c = kzalloc(sizeof(*c), GFP_KERNEL);
	if (c == NULL)
		return;
	spin_lock(&dev->devres_lock);
	struct devres *g = devres_group_marker(dev, id, DEVRES_GROUP_OPEN);
	if (g == NULL) {
		spin_unlock(&dev->devres_lock);
		kfree(c);
		return;
	}
	c->group = DEVRES_GROUP_CLOSE;
	c->group_id = g->group_id;
	c->name = "group end";
	list_add_tail(&c->entry, &dev->devres_head);
	spin_unlock(&dev->devres_lock);
}

void
devres_remove_group(struct device *dev, void *id)
{
	spin_lock(&dev->devres_lock);
	struct devres *g = devres_group_marker(dev, id, DEVRES_GROUP_OPEN);
	struct devres *c = g ? devres_group_marker(dev, g->group_id, DEVRES_GROUP_CLOSE) : NULL;
	if (g)
		list_del(&g->entry);
	if (c)
		list_del(&c->entry);
	spin_unlock(&dev->devres_lock);
	kfree(g);
	kfree(c);
}

int
devres_release_group(struct device *dev, void *id)
{
	LIST_HEAD(todo);
	int n = 0;
	spin_lock(&dev->devres_lock);
	struct devres *g = devres_group_marker(dev, id, DEVRES_GROUP_OPEN);
	if (g == NULL) {
		spin_unlock(&dev->devres_lock);
		return -ENOENT;
	}
	void *gid = g->group_id;
	struct devres *dr, *next;
	list_for_each_entry_safe(dr, next, &g->entry, entry) {
		if (&dr->entry == &dev->devres_head)
			break;
		list_move_tail(&dr->entry, &todo);
		if (dr->group == DEVRES_GROUP_CLOSE && dr->group_id == gid)
			break;
	}
	list_del(&g->entry);
	spin_unlock(&dev->devres_lock);
	kfree(g);
	while (!list_empty(&todo)) {
		dr = list_last_entry(&todo, struct devres, entry);
		list_del(&dr->entry);
		if (dr->group == DEVRES_GROUP_NONE) {
			if (dr->release)
				dr->release(dev, dr->data);
			n++;
		}
		kfree(dr);
	}
	return n;
}

void
devres_release_all(struct device *dev)
{
	if (dev->devres_head.next == NULL)
		return;
	for (;;) {
		spin_lock(&dev->devres_lock);
		if (list_empty(&dev->devres_head)) {
			spin_unlock(&dev->devres_lock);
			break;
		}
		struct devres *dr = list_last_entry(&dev->devres_head, struct devres, entry);
		list_del_init(&dr->entry);
		spin_unlock(&dev->devres_lock);
		if (dr->group == DEVRES_GROUP_NONE && dr->release)
			dr->release(dev, dr->data);
		kfree(dr);
	}
}

static void
devm_kmalloc_release(struct device *dev, void *res)
{
}

void *
devm_kmalloc(struct device *dev, size_t size, gfp_t gfp)
{
	void *p = __devres_alloc_node(devm_kmalloc_release, size, gfp, -1, "devm_kmalloc");
	if (p)
		devres_add(dev, p);
	return p;
}

static int
devm_kmalloc_match(struct device *dev, void *res, void *data)
{
	return res == data;
}

void
devm_kfree(struct device *dev, const void *p)
{
	devres_destroy(dev, devm_kmalloc_release, devm_kmalloc_match, (void *)p);
}

void *
devm_krealloc(struct device *dev, void *ptr, size_t size, gfp_t gfp)
{
	void *n = devm_kmalloc(dev, size, gfp);
	if (n && ptr) {
		struct devres *dr = container_of(ptr, struct devres, data);
		memcpy(n, ptr, min(size, dr->size));
		devm_kfree(dev, ptr);
	}
	return n;
}

void *
devm_kmemdup(struct device *dev, const void *src, size_t len, gfp_t gfp)
{
	void *p = devm_kmalloc(dev, len, gfp);
	if (p)
		memcpy(p, src, len);
	return p;
}

char *
devm_kstrdup(struct device *dev, const char *s, gfp_t gfp)
{
	return s ? devm_kmemdup(dev, s, strlen(s) + 1, gfp) : NULL;
}

char *
devm_kvasprintf(struct device *dev, gfp_t gfp, const char *fmt, va_list ap)
{
	va_list aq;
	va_copy(aq, ap);
	int n = vsnprintf(NULL, 0, fmt, aq);
	va_end(aq);
	char *p = devm_kmalloc(dev, n + 1, gfp);
	if (p)
		vsnprintf(p, n + 1, fmt, ap);
	return p;
}

char *
devm_kasprintf(struct device *dev, gfp_t gfp, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	char *p = devm_kvasprintf(dev, gfp, fmt, ap);
	va_end(ap);
	return p;
}

struct action_devres {
	void *data;
	void (*action)(void *);
};

static void
devm_action_release(struct device *dev, void *res)
{
	struct action_devres *d = res;
	d->action(d->data);
}

static int
devm_action_match(struct device *dev, void *res, void *p)
{
	struct action_devres *d = res, *t = p;
	return d->action == t->action && d->data == t->data;
}

int
devm_add_action(struct device *dev, void (*action)(void *), void *data)
{
	struct action_devres *d = devres_alloc(devm_action_release, sizeof(*d), GFP_KERNEL);
	if (d == NULL)
		return -ENOMEM;
	d->data = data;
	d->action = action;
	devres_add(dev, d);
	return 0;
}

int
devm_add_action_or_reset(struct device *dev, void (*action)(void *), void *data)
{
	int ret = devm_add_action(dev, action, data);
	if (ret)
		action(data);
	return ret;
}

void
devm_remove_action(struct device *dev, void (*action)(void *), void *data)
{
	struct action_devres d = { .data = data, .action = action };
	devres_destroy(dev, devm_action_release, devm_action_match, &d);
}

void
devm_release_action(struct device *dev, void (*action)(void *), void *data)
{
	struct action_devres d = { .data = data, .action = action };
	devres_release(dev, devm_action_release, devm_action_match, &d);
}

struct resource iomem_resource = {
	.name = "PCI mem",
	.start = 0,
	.end = -1,
	.flags = IORESOURCE_MEM,
};

struct resource *
__request_region(struct resource *parent, resource_size_t start, resource_size_t n, const char *name, int flags)
{
	struct resource *res = kzalloc(sizeof(*res), GFP_KERNEL);
	if (res == NULL)
		return NULL;
	res->name = name;
	res->start = start;
	res->end = start + n - 1;
	res->flags = IORESOURCE_MEM | IORESOURCE_BUSY;
	return res;
}

void
__release_region(struct resource *parent, resource_size_t start, resource_size_t n)
{
}

struct region_devres {
	struct resource *res;
};

static void
devm_region_release(struct device *dev, void *res)
{
	kfree(((struct region_devres *)res)->res);
}

struct resource *
__devm_request_region(struct device *dev, struct resource *parent, resource_size_t start,
    resource_size_t n, const char *name)
{
	struct region_devres *dr = devres_alloc(devm_region_release, sizeof(*dr), GFP_KERNEL);
	if (dr == NULL)
		return NULL;
	dr->res = __request_region(parent, start, n, name, 0);
	if (dr->res == NULL) {
		devres_free(dr);
		return NULL;
	}
	devres_add(dev, dr);
	return dr->res;
}

struct lkpi_iomap {
	struct list_head entry;
	void *va;
	void *handle;
};
static LIST_HEAD(lkpi_iomaps);
static DEFINE_SPINLOCK(lkpi_iomaps_lock);

static void *
lkpi_map(phys_addr_t pa, size_t size, int cache)
{
	struct lkpi_iomap *m = kzalloc(sizeof(*m), GFP_KERNEL);
	if (m == NULL)
		return NULL;
	m->va = lkpi_darwin_map_phys(pa, size, cache, &m->handle);
	if (m->va == NULL) {
		kfree(m);
		return NULL;
	}
	spin_lock(&lkpi_iomaps_lock);
	list_add(&m->entry, &lkpi_iomaps);
	spin_unlock(&lkpi_iomaps_lock);
	return m->va;
}

static void
lkpi_unmap(const volatile void *va)
{
	struct lkpi_iomap *m, *found = NULL;
	spin_lock(&lkpi_iomaps_lock);
	list_for_each_entry(m, &lkpi_iomaps, entry)
		if (m->va == va) {
			list_del(&m->entry);
			found = m;
			break;
		}
	spin_unlock(&lkpi_iomaps_lock);
	if (found == NULL) {
		pr_err("iounmap of %p, which was not mapped\n", va);
		return;
	}
	lkpi_darwin_unmap_phys(found->handle);
	kfree(found);
}

void __iomem *ioremap(phys_addr_t offset, size_t size) { return lkpi_map(offset, size, LKPI_CACHE_DEVICE); }
void __iomem *ioremap_wc(phys_addr_t offset, size_t size) { return lkpi_map(offset, size, LKPI_CACHE_WC); }
void __iomem *ioremap_np(phys_addr_t offset, size_t size) { return lkpi_map(offset, size, LKPI_CACHE_DEVICE); }
void iounmap(volatile void __iomem *addr) { if (addr) lkpi_unmap(addr); }

void *
memremap(resource_size_t offset, size_t size, unsigned long flags)
{
	return lkpi_map(offset, size, flags & MEMREMAP_WB ? LKPI_CACHE_DEFAULT : LKPI_CACHE_WC);
}

void
memunmap(void *addr)
{
	if (addr)
		lkpi_unmap(addr);
}

struct iomap_devres {
	void *va;
};

static void
devm_iomap_release(struct device *dev, void *res)
{
	lkpi_unmap(((struct iomap_devres *)res)->va);
}

static void *
devm_map(struct device *dev, phys_addr_t pa, size_t size, int cache)
{
	struct iomap_devres *dr = devres_alloc(devm_iomap_release, sizeof(*dr), GFP_KERNEL);
	if (dr == NULL)
		return NULL;
	dr->va = lkpi_map(pa, size, cache);
	if (dr->va == NULL) {
		devres_free(dr);
		return NULL;
	}
	devres_add(dev, dr);
	return dr->va;
}

static int
devm_iomap_match(struct device *dev, void *res, void *data)
{
	return ((struct iomap_devres *)res)->va == data;
}

void __iomem *devm_ioremap(struct device *dev, resource_size_t offset, resource_size_t size)
{ return devm_map(dev, offset, size, LKPI_CACHE_DEVICE); }
void __iomem *devm_ioremap_wc(struct device *dev, resource_size_t offset, resource_size_t size)
{ return devm_map(dev, offset, size, LKPI_CACHE_WC); }
void devm_iounmap(struct device *dev, void __iomem *addr)
{ devres_release(dev, devm_iomap_release, devm_iomap_match, (void __force *)addr); }

void *
devm_memremap(struct device *dev, resource_size_t offset, size_t size, unsigned long flags)
{
	void *va = devm_map(dev, offset, size, flags & MEMREMAP_WB ? LKPI_CACHE_DEFAULT : LKPI_CACHE_WC);
	return va ? va : ERR_PTR(-ENXIO);
}

void
devm_memunmap(struct device *dev, void *addr)
{
	devres_release(dev, devm_iomap_release, devm_iomap_match, addr);
}

void __iomem *
devm_ioremap_resource(struct device *dev, const struct resource *res)
{
	void __iomem *va = devm_ioremap(dev, res->start, resource_size(res));
	return va ? va : IOMEM_ERR_PTR(-ENOMEM);
}

void
memcpy_fromio(void *to, const volatile void __iomem *from, size_t count)
{
    lkpi_darwin_io_copy(to, (const void *)from, count, 0, 0);
}
void
memcpy_toio(volatile void __iomem *to, const void *from, size_t count)
{
    lkpi_darwin_io_copy((void *)to, from, count, 1, 0);
}
void
memset_io(volatile void __iomem *dst, int value, size_t count)
{
    lkpi_darwin_io_copy((void *)dst, NULL, count, 2, value);
}

static LIST_HEAD(lkpi_platform_drivers);
static LIST_HEAD(lkpi_platform_devices);
static DEFINE_MUTEX(lkpi_platform_lock);
static DEFINE_MUTEX(lkpi_probe_mutex);
static struct task_struct *lkpi_probe_owner;
static int lkpi_probe_depth;

struct lkpi_pdev {
	struct platform_device pdev;
	struct list_head entry;
	bool deferred;
	char name[64];
};

const struct bus_type platform_bus_type = { .name = "platform" };

static void
probe_lock(void)
{
	if (lkpi_probe_owner == current) {
		lkpi_probe_depth++;
		return;
	}
	mutex_lock(&lkpi_probe_mutex);
	lkpi_probe_owner = current;
	lkpi_probe_depth = 1;
}

static void
probe_unlock(void)
{
	if (--lkpi_probe_depth == 0) {
		lkpi_probe_owner = NULL;
		mutex_unlock(&lkpi_probe_mutex);
	}
}

static const struct of_device_id *
platform_match_of(struct platform_driver *drv, struct platform_device *pdev)
{
	if (drv->driver.of_match_table && pdev->dev.of_node)
		return of_match_node(drv->driver.of_match_table, pdev->dev.of_node);
	return NULL;
}

static bool
platform_match(struct platform_driver *drv, struct platform_device *pdev)
{
	if (platform_match_of(drv, pdev))
		return true;
	if (pdev->dev.of_node)
		return false;
	if (drv->id_table) {
		for (const struct platform_device_id *id = drv->id_table; id->name[0]; id++)
			if (!strcmp(pdev->name, id->name)) {
				pdev->id_entry = id;
				return true;
			}
	}
	return drv->driver.name && !strcmp(pdev->name, drv->driver.name);
}

static int platform_refresh_resources(struct platform_device *pdev)
{
    if (!pdev->dev.of_node || !pdev->dev.lkpi_service) return 0;
    unsigned int index=0;
    for (unsigned int i=0;i<pdev->num_resources;i++) {
        struct resource *res=&pdev->resource[i];
        if (resource_type(res)!=IORESOURCE_MEM) continue;
        u64 start,length;
        if (lkpi_darwin_mem_range(pdev->dev.lkpi_service,index++,&start,&length)<0 ||
            !length || start>~(u64)0-(length-1)) return -ENODEV;
        res->start=start; res->end=start+length-1;
    }
    return 0;
}

static int platform_probe(struct platform_driver *drv, struct platform_device *pdev)
{
	struct lkpi_pdev *p = container_of(pdev, struct lkpi_pdev, pdev);
	if (pdev->dev.driver)
		return 0;
	int error = platform_refresh_resources(pdev);
	if (error) {
		pr_err("%s: resource refresh for %s failed: %d\n", drv->driver.name, pdev->name, error);
		return error;
	}
	pdev->dev.driver = &drv->driver;
	u64 began = lkpi_darwin_uptime_ns();
	error = drv->probe ? drv->probe(pdev) : 0;
	lkpi_darwin_profile_probe(pdev->name, lkpi_darwin_uptime_ns() - began);
	if (error) {
		if (error == -EPROBE_DEFER)
			p->deferred = true;
		else if (error != -ENODEV)
			pr_err("%s: probe of %s failed: %d\n", drv->driver.name, pdev->name, error);
		drv->lkpi_probe_error = error == -EPROBE_DEFER ? 0 : error;
		devres_release_all(&pdev->dev);
		lkpi_pm_runtime_reinit(&pdev->dev);
		pdev->dev.driver = NULL;
		pdev->dev.driver_data = NULL;
		return error;
	}
	p->deferred = false;
	drv->lkpi_probe_error = 0;
	return 0;
}

int
lkpi_platform_probe_error(const char *driver)
{
	struct platform_driver *drv;
	int error = 0;
	mutex_lock(&lkpi_platform_lock);
	list_for_each_entry(drv, &lkpi_platform_drivers, lkpi_entry)
		if (drv->driver.name && !strcmp(drv->driver.name, driver))
			error = drv->lkpi_probe_error;
	mutex_unlock(&lkpi_platform_lock);
	return error;
}

static int
platform_attach(struct platform_device *pdev)
{
	struct platform_driver *drv;
	int error = -ENODEV;
	mutex_lock(&lkpi_platform_lock);
	struct platform_driver *drivers[32];
	int n = 0;
	list_for_each_entry(drv, &lkpi_platform_drivers, lkpi_entry)
		if (n < (int)ARRAY_SIZE(drivers) && platform_match(drv, pdev))
			drivers[n++] = drv;
	mutex_unlock(&lkpi_platform_lock);
	for (int i = 0; i < n && pdev->dev.driver == NULL; i++)
		error = platform_probe(drivers[i], pdev);
	return pdev->dev.driver ? 0 : error;
}

static bool lkpi_retrying;

static bool lkpi_probe_held;

static void
platform_retry_deferred(void)
{
	if (lkpi_retrying)
		return;
	lkpi_retrying = true;
	bool progress;
	do {
		progress = false;
		struct lkpi_pdev *p;
		struct platform_device *todo[32];
		int n = 0;
		mutex_lock(&lkpi_platform_lock);
		list_for_each_entry(p, &lkpi_platform_devices, entry)
			if (p->deferred && p->pdev.dev.driver == NULL && n < (int)ARRAY_SIZE(todo))
				todo[n++] = &p->pdev;
		mutex_unlock(&lkpi_platform_lock);
		for (int i = 0; i < n; i++)
			if (platform_attach(todo[i]) == 0)
				progress = true;
	} while (progress);
	lkpi_retrying = false;
}

static void
platform_unbind(struct platform_device *pdev)
{
	struct device_driver *d = pdev->dev.driver;
	if (d == NULL)
		return;
	struct platform_driver *drv = to_platform_driver(d);
	if (drv->remove)
		drv->remove(pdev);
	devres_release_all(&pdev->dev);
	lkpi_pm_runtime_reinit(&pdev->dev);
	pdev->dev.driver = NULL;
	pdev->dev.driver_data = NULL;
}

int
__platform_driver_register(struct platform_driver *drv, struct module *owner)
{
	struct lkpi_pdev *p;
	drv->driver.bus = &platform_bus_type;
	drv->lkpi_probe_error = 0;
	probe_lock();
	mutex_lock(&lkpi_platform_lock);
	list_add_tail(&drv->lkpi_entry, &lkpi_platform_drivers);
	struct platform_device *todo[32];
	int n = 0;
	list_for_each_entry(p, &lkpi_platform_devices, entry)
		if (p->pdev.dev.driver == NULL && platform_match(drv, &p->pdev) && n < (int)ARRAY_SIZE(todo))
			todo[n++] = &p->pdev;
	mutex_unlock(&lkpi_platform_lock);
	bool probed = false;
	for (int i = 0; i < n; i++)
		if (platform_probe(drv, todo[i]) == 0)
			probed = true;
	if (probed)
		platform_retry_deferred();
	probe_unlock();
	return 0;
}

void
platform_driver_unregister(struct platform_driver *drv)
{
	struct lkpi_pdev *p;
	probe_lock();
	for (;;) {
		struct platform_device *bound = NULL;
		mutex_lock(&lkpi_platform_lock);
		list_for_each_entry_reverse(p, &lkpi_platform_devices, entry)
			if (p->pdev.dev.driver == &drv->driver) {
				bound = &p->pdev;
				break;
			}
		mutex_unlock(&lkpi_platform_lock);
		if (bound == NULL)
			break;
		platform_unbind(bound);
	}
	mutex_lock(&lkpi_platform_lock);
	list_del(&drv->lkpi_entry);
	mutex_unlock(&lkpi_platform_lock);
	probe_unlock();
}

struct device *
platform_find_device_by_driver(struct device *start, const struct device_driver *drv)
{
	struct platform_driver *pdrv = to_platform_driver(drv);
	struct lkpi_pdev *p;
	struct device *found = NULL;
	bool past = start == NULL;
	mutex_lock(&lkpi_platform_lock);
	list_for_each_entry(p, &lkpi_platform_devices, entry) {
		if (!past) {
			past = &p->pdev.dev == start;
			continue;
		}
		if (platform_match(pdrv, &p->pdev)) {
			found = get_device(&p->pdev.dev);
			break;
		}
	}
	mutex_unlock(&lkpi_platform_lock);
	return found;
}

int
__platform_register_drivers(struct platform_driver * const *drivers, unsigned int count, struct module *owner)
{
	for (unsigned int i = 0; i < count; i++) {
		int error = __platform_driver_register(drivers[i], owner);
		if (error) {
			while (i-- > 0)
				platform_driver_unregister(drivers[i]);
			return error;
		}
	}
	return 0;
}

void
platform_unregister_drivers(struct platform_driver * const *drivers, unsigned int count)
{
	while (count-- > 0)
		platform_driver_unregister(drivers[count]);
}

static void
platform_device_release(struct device *dev)
{
	struct lkpi_pdev *p = container_of(to_platform_device(dev), struct lkpi_pdev, pdev);
	if (p->pdev.dev.of_node && p->pdev.dev.lkpi_service)
		lkpi_darwin_service_release(p->pdev.dev.lkpi_service);
	kfree(p->pdev.resource);
	kfree(p->pdev.dev.platform_data);
	kfree(p);
}

struct platform_device *
platform_device_alloc(const char *name, int id)
{
	struct lkpi_pdev *p = kzalloc(sizeof(*p), GFP_KERNEL);
	if (p == NULL)
		return NULL;
	strscpy(p->name, name, sizeof(p->name));
	p->pdev.name = p->name;
	p->pdev.id = id;
	INIT_LIST_HEAD(&p->entry);
	device_initialize(&p->pdev.dev);
	p->pdev.dev.release = platform_device_release;
	p->pdev.dev.dma_parms = &p->pdev.dma_parms;
	p->pdev.dev.coherent_dma_mask = 0xffffffffULL;
	return &p->pdev;
}

int
platform_device_add_resources(struct platform_device *pdev, const struct resource *res, unsigned int num)
{
	struct resource *r = NULL;
	if (res) {
		r = kmemdup(res, sizeof(*res) * num, GFP_KERNEL);
		if (r == NULL)
			return -ENOMEM;
	}
	kfree(pdev->resource);
	pdev->resource = r;
	pdev->num_resources = num;
	return 0;
}

int
platform_device_add_data(struct platform_device *pdev, const void *data, size_t size)
{
	void *d = NULL;
	if (data) {
		d = kmemdup(data, size, GFP_KERNEL);
		if (d == NULL)
			return -ENOMEM;
	}
	kfree(pdev->dev.platform_data);
	pdev->dev.platform_data = d;
	return 0;
}

int
platform_device_add(struct platform_device *pdev)
{
	struct lkpi_pdev *p = container_of(pdev, struct lkpi_pdev, pdev);
	if (pdev->id == PLATFORM_DEVID_NONE)
		dev_set_name(&pdev->dev, "%s", pdev->name);
	else
		dev_set_name(&pdev->dev, "%s.%d", pdev->name, pdev->id);
	pdev->dev.bus = &platform_bus_type;
	int error = device_add(&pdev->dev);
	if (error)
		return error;
	probe_lock();
	mutex_lock(&lkpi_platform_lock);
	list_add_tail(&p->entry, &lkpi_platform_devices);
	mutex_unlock(&lkpi_platform_lock);
	if (lkpi_probe_held)
		p->deferred = true;
	else if (platform_attach(pdev) == 0)
		platform_retry_deferred();
	probe_unlock();
	return 0;
}

void
platform_device_del(struct platform_device *pdev)
{
	struct lkpi_pdev *p = container_of(pdev, struct lkpi_pdev, pdev);
	probe_lock();
	platform_unbind(pdev);
	mutex_lock(&lkpi_platform_lock);
	list_del_init(&p->entry);
	mutex_unlock(&lkpi_platform_lock);
	probe_unlock();
	device_del(&pdev->dev);
}

void
platform_device_put(struct platform_device *pdev)
{
	if (pdev)
		put_device(&pdev->dev);
}

int
platform_device_register(struct platform_device *pdev)
{
	device_initialize(&pdev->dev);
	return platform_device_add(pdev);
}

void
platform_device_unregister(struct platform_device *pdev)
{
	if (pdev == NULL)
		return;
	platform_device_del(pdev);
	platform_device_put(pdev);
}

struct platform_device *
platform_device_register_resndata(struct device *parent, const char *name, int id,
    const struct resource *res, unsigned int num, const void *data, size_t size)
{
	struct platform_device *pdev = platform_device_alloc(name, id);
	if (pdev == NULL)
		return ERR_PTR(-ENOMEM);
	pdev->dev.parent = parent;
	int error = platform_device_add_resources(pdev, res, num);
	if (!error)
		error = platform_device_add_data(pdev, data, size);
	if (!error)
		error = platform_device_add(pdev);
	if (error) {
		platform_device_put(pdev);
		return ERR_PTR(error);
	}
	return pdev;
}

struct resource *
platform_get_resource(struct platform_device *dev, unsigned int type, unsigned int num)
{
	for (u32 i = 0; i < dev->num_resources; i++) {
		struct resource *r = &dev->resource[i];
		if (type == resource_type(r) && num-- == 0)
			return r;
	}
	return NULL;
}

struct resource *
platform_get_resource_byname(struct platform_device *dev, unsigned int type, const char *name)
{
	for (u32 i = 0; i < dev->num_resources; i++) {
		struct resource *r = &dev->resource[i];
		if (type == resource_type(r) && r->name && !strcmp(r->name, name))
			return r;
	}
	return NULL;
}

void __iomem *
devm_platform_get_and_ioremap_resource(struct platform_device *pdev, unsigned int index, struct resource **res)
{
	struct resource *r = platform_get_resource(pdev, IORESOURCE_MEM, index);
	if (res)
		*res = r;
	if (r == NULL)
		return IOMEM_ERR_PTR(-EINVAL);
	return devm_ioremap_resource(&pdev->dev, r);
}

void __iomem *
devm_platform_ioremap_resource(struct platform_device *pdev, unsigned int index)
{
	return devm_platform_get_and_ioremap_resource(pdev, index, NULL);
}

void __iomem *
devm_platform_ioremap_resource_byname(struct platform_device *pdev, const char *name)
{
	struct resource *r = platform_get_resource_byname(pdev, IORESOURCE_MEM, name);
	if (r == NULL)
		return IOMEM_ERR_PTR(-EINVAL);
	return devm_ioremap_resource(&pdev->dev, r);
}

int
platform_get_irq_optional(struct platform_device *dev, unsigned int num)
{
	struct resource *r = platform_get_resource(dev, IORESOURCE_IRQ, num);
	return r ? (int)r->start : -ENXIO;
}

int
platform_get_irq(struct platform_device *dev, unsigned int num)
{
	int irq = platform_get_irq_optional(dev, num);
	if (irq < 0)
		dev_err(&dev->dev, "IRQ index %u not found\n", num);
	return irq;
}

int
platform_get_irq_byname(struct platform_device *dev, const char *name)
{
	struct resource *r = platform_get_resource_byname(dev, IORESOURCE_IRQ, name);
	if (r == NULL) {
		dev_err(&dev->dev, "IRQ %s not found\n", name);
		return -ENXIO;
	}
	return (int)r->start;
}

static struct platform_device *lkpi_of_pdevs[64];
static unsigned int lkpi_of_npdevs;

static bool
of_node_has_pdev(struct device_node *np)
{
	for (unsigned int i = 0; i < lkpi_of_npdevs; i++)
		if (lkpi_of_pdevs[i]->dev.of_node == np)
			return true;
	return false;
}

static struct platform_device *
of_platform_device_make(struct device_node *np)
{
	void *service = lkpi_darwin_service(np->lkpi_entry);
	if (service == NULL)
		return ERR_PTR(-ENODEV);
	struct resource res[24];
	unsigned int n = 0;
	for (int i = 0; n < ARRAY_SIZE(res); i++) {
		u64 pa, len;
		if (lkpi_darwin_mem_range(service, i, &pa, &len) < 0)
			break;
		const char *name = NULL;
		of_property_read_string_index(np, "reg-names", i, &name);
		res[n++] = (struct resource)DEFINE_RES_MEM_NAMED(pa, len, name ? name : np->full_name);
	}
	int reg_bytes=0;
	const void *reg=of_get_property(np,"reg",&reg_bytes);
	if (!n && reg && reg_bytes>0) {
		pr_info("%s: skipping register-bearing node: PIEGfx memory_regions=%u expected>0 reg_bytes=%d\n",np->full_name,n,reg_bytes);
		lkpi_darwin_service_release(service);
		return ERR_PTR(-ENODEV);
	}
	int nirq = lkpi_darwin_irq_count(service);
	for (int i = 0; i < nirq && n < ARRAY_SIZE(res); i++) {
		int irq = lkpi_irq_for(service, i);
		if (irq < 0)
			break;
		const char *name = NULL;
		of_property_read_string_index(np, "interrupt-names", i, &name);
		res[n++] = (struct resource)DEFINE_RES_IRQ_NAMED(irq, name ? name : np->full_name);
	}
	struct platform_device *pdev = platform_device_alloc(np->full_name, PLATFORM_DEVID_NONE);
	if (pdev == NULL) {
		lkpi_darwin_service_release(service);
		return ERR_PTR(-ENOMEM);
	}
	pdev->dev.of_node = np;
	pdev->dev.fwnode = &np->fwnode;
	pdev->dev.lkpi_service = service;
	int error = platform_device_add_resources(pdev, res, n);
	if (!error)
		error = platform_device_add(pdev);
	if (error) {
		platform_device_put(pdev);
		return ERR_PTR(error);
	}
	return pdev;
}

static bool
of_node_matches(struct device_node *np)
{
	struct platform_driver *drv;
	bool match = false;
	mutex_lock(&lkpi_platform_lock);
	list_for_each_entry(drv, &lkpi_platform_drivers, lkpi_entry)
		if (drv->driver.of_match_table && of_match_node(drv->driver.of_match_table, np)) {
			match = true;
			break;
		}
	mutex_unlock(&lkpi_platform_lock);
	return match;
}

static void
of_populate_walk(struct device_node *np)
{
	for (struct device_node *c = of_get_next_child(np, NULL); c; c = of_get_next_child(np, c)) {
		if (of_property_present(c, "compatible") && of_device_is_available(c) &&
		    of_node_matches(c) && !of_node_has_pdev(c) &&
		    lkpi_of_npdevs < ARRAY_SIZE(lkpi_of_pdevs)) {
			struct platform_device *pdev = of_platform_device_make(c);
			if (IS_ERR(pdev) && PTR_ERR(pdev)!=-ENODEV)
				pr_warn("%s: no platform device: %ld\n", c->full_name, PTR_ERR(pdev));
			else if (!IS_ERR(pdev))
				lkpi_of_pdevs[lkpi_of_npdevs++] = pdev;
		}
		of_populate_walk(c);
	}
}

int
lkpi_of_platform_populate(void)
{
	struct device_node *root = of_find_node_by_path("/");
	if (root == NULL)
		return -ENODEV;
	probe_lock();
	lkpi_probe_held = true;
	of_populate_walk(root);
	lkpi_probe_held = false;
	platform_retry_deferred();
	probe_unlock();
	return 0;
}

void
lkpi_of_platform_depopulate(void)
{
	while (lkpi_of_npdevs > 0)
		platform_device_unregister(lkpi_of_pdevs[--lkpi_of_npdevs]);
}

struct platform_device *
of_find_device_by_node(struct device_node *np)
{
	struct platform_device *found = NULL;
	if (np == NULL)
		return NULL;
	probe_lock();
	for (unsigned int i = 0; i < lkpi_of_npdevs && found == NULL; i++)
		if (lkpi_of_pdevs[i]->dev.of_node == np)
			found = lkpi_of_pdevs[i];
	if (found == NULL && of_device_is_available(np) && lkpi_of_npdevs < ARRAY_SIZE(lkpi_of_pdevs)) {
		found = of_platform_device_make(np);
		if (IS_ERR(found))
			found = NULL;
		else
			lkpi_of_pdevs[lkpi_of_npdevs++] = found;
	}
	if (found)
		get_device(&found->dev);
	probe_unlock();
	return found;
}

const struct of_device_id *
of_match_device(const struct of_device_id *matches, const struct device *dev)
{
	if (!matches || !dev->of_node)
		return NULL;
	return of_match_node(matches, dev->of_node);
}

const void *
of_device_get_match_data(const struct device *dev)
{
	const struct of_device_id *match = of_match_device(dev->driver ? dev->driver->of_match_table : NULL, dev);
	return match ? match->data : NULL;
}

static int
notifier_add(struct notifier_block **nl, struct notifier_block *n)
{
	while (*nl && n->priority <= (*nl)->priority)
		nl = &(*nl)->next;
	n->next = *nl;
	*nl = n;
	return 0;
}

static int
notifier_remove(struct notifier_block **nl, struct notifier_block *n)
{
	while (*nl) {
		if (*nl == n) {
			*nl = n->next;
			return 0;
		}
		nl = &(*nl)->next;
	}
	return -ENOENT;
}

static int
notifier_call(struct notifier_block *nb, unsigned long val, void *v)
{
	int ret = NOTIFY_DONE;
	while (nb) {
		struct notifier_block *next = nb->next;
		ret = nb->notifier_call(nb, val, v);
		if (ret & NOTIFY_STOP_MASK)
			break;
		nb = next;
	}
	return ret;
}

int
blocking_notifier_chain_register(struct blocking_notifier_head *nh, struct notifier_block *nb)
{
	down_write(&nh->rwsem);
	int r = notifier_add(&nh->head, nb);
	up_write(&nh->rwsem);
	return r;
}

int
blocking_notifier_chain_unregister(struct blocking_notifier_head *nh, struct notifier_block *nb)
{
	down_write(&nh->rwsem);
	int r = notifier_remove(&nh->head, nb);
	up_write(&nh->rwsem);
	return r;
}

int
blocking_notifier_call_chain(struct blocking_notifier_head *nh, unsigned long val, void *v)
{
	down_read(&nh->rwsem);
	int r = notifier_call(nh->head, val, v);
	up_read(&nh->rwsem);
	return r;
}

int
atomic_notifier_chain_register(struct atomic_notifier_head *nh, struct notifier_block *nb)
{
	spin_lock(&nh->lock);
	int r = notifier_add(&nh->head, nb);
	spin_unlock(&nh->lock);
	return r;
}

int
atomic_notifier_chain_unregister(struct atomic_notifier_head *nh, struct notifier_block *nb)
{
	spin_lock(&nh->lock);
	int r = notifier_remove(&nh->head, nb);
	spin_unlock(&nh->lock);
	synchronize_rcu();
	return r;
}

int
atomic_notifier_call_chain(struct atomic_notifier_head *nh, unsigned long val, void *v)
{
	rcu_read_lock();
	int r = notifier_call(rcu_dereference_raw(nh->head), val, v);
	rcu_read_unlock();
	return r;
}

static DEFINE_MUTEX(lkpi_pm_lock);

struct device *
dev_pm_domain_attach_by_id(struct device *dev, unsigned int index)
{
	if (!dev || !dev->of_node) return ERR_PTR(-ENODEV);
	struct of_phandle_args args;
	int error = of_parse_phandle_with_args(dev->of_node, "power-domains", "#power-domain-cells", index, &args);
	if (error) return ERR_PTR(error);
	of_node_put(args.np);
	return get_device(dev);
}

void
dev_pm_domain_detach(struct device *dev, bool power_off)
{
	(void)power_off;
	if (!IS_ERR_OR_NULL(dev)) put_device(dev);
}

static const struct dev_pm_ops *
lkpi_pm_ops(struct device *dev)
{
	return dev->driver ? dev->driver->pm : NULL;
}

void
pm_runtime_enable(struct device *dev)
{
	mutex_lock(&lkpi_pm_lock);
	dev->power.runtime_enabled = true;
	mutex_unlock(&lkpi_pm_lock);
}

static int
lkpi_pm_suspend_locked(struct device *dev)
{
    const struct dev_pm_ops *ops=lkpi_pm_ops(dev);
    enum rpm_status status=__atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE);
    if (status==RPM_SUSPENDED) return 0;
    if (status!=RPM_ACTIVE || __atomic_load_n(&dev->power.usage_count,__ATOMIC_ACQUIRE)) return -EBUSY;
    __atomic_store_n(&dev->power.runtime_status,RPM_SUSPENDING,__ATOMIC_RELEASE);
    mutex_unlock(&lkpi_pm_lock);
    int error=ops && ops->runtime_suspend && !dev->power.no_callbacks?ops->runtime_suspend(dev):0;
    mutex_lock(&lkpi_pm_lock);
    __atomic_store_n(&dev->power.runtime_status,error?RPM_ACTIVE:RPM_SUSPENDED,__ATOMIC_RELEASE);
    return error;
}
int pm_runtime_suspend(struct device *dev)
{
    mutex_lock(&lkpi_pm_lock);
    int error=dev->power.runtime_enabled?lkpi_pm_suspend_locked(dev):0;
    mutex_unlock(&lkpi_pm_lock); return error;
}
void pm_runtime_mark_last_busy(struct device *dev)
{ __atomic_store_n(&dev->power.last_busy_ns,lkpi_darwin_uptime_ns(),__ATOMIC_RELEASE); }
int lkpi_pm_runtime_poll(struct device *dev)
{
    u64 now=lkpi_darwin_uptime_ns(),last=__atomic_load_n(&dev->power.last_busy_ns,__ATOMIC_ACQUIRE);
    if (!dev->power.use_autosuspend || now<last || now-last<(u64)dev->power.autosuspend_ms*1000000) return 0;
    return pm_runtime_suspend(dev);
}
u64 lkpi_pm_runtime_due(struct device *dev, u64 now)
{
    if (!dev->power.use_autosuspend || __atomic_load_n(&dev->power.usage_count,__ATOMIC_ACQUIRE)) return now;
    u64 last=__atomic_load_n(&dev->power.last_busy_ns,__ATOMIC_ACQUIRE),delay=(u64)dev->power.autosuspend_ms*1000000;
    return last>~0ULL-1-delay?~0ULL-1:last+delay;
}
int pm_runtime_put_autosuspend(struct device *dev)
{
    if (!dev->power.use_autosuspend) return pm_runtime_put_sync(dev);
    pm_runtime_mark_last_busy(dev);
    int count=__atomic_sub_fetch(&dev->power.usage_count,1,__ATOMIC_ACQ_REL);
    if (WARN_ON(count<0)) return -EINVAL;
    return 0;
}

void
pm_runtime_disable(struct device *dev)
{
	mutex_lock(&lkpi_pm_lock);
	dev->power.runtime_enabled = false;
	mutex_unlock(&lkpi_pm_lock);
}

int
pm_runtime_force_suspend(struct device *dev)
{
	const struct dev_pm_ops *ops = lkpi_pm_ops(dev);
	pm_runtime_disable(dev);
	if (pm_runtime_status_suspended(dev))
		return 0;
	int error = ops && ops->runtime_suspend && !dev->power.no_callbacks ? ops->runtime_suspend(dev) : 0;
	if (error) {
		pm_runtime_enable(dev);
		return error;
	}
	__atomic_store_n(&dev->power.runtime_status, RPM_SUSPENDED, __ATOMIC_RELEASE);
	return 0;
}

int
pm_runtime_force_resume(struct device *dev)
{
	const struct dev_pm_ops *ops = lkpi_pm_ops(dev);
	int error = 0;
	if (pm_runtime_status_suspended(dev) && __atomic_load_n(&dev->power.usage_count, __ATOMIC_ACQUIRE) > 0) {
		error = ops && ops->runtime_resume && !dev->power.no_callbacks ? ops->runtime_resume(dev) : 0;
		if (!error)
			__atomic_store_n(&dev->power.runtime_status, RPM_ACTIVE, __ATOMIC_RELEASE);
	}
	pm_runtime_enable(dev);
	return error;
}

static void
lkpi_pm_runtime_reinit(struct device *dev)
{
	mutex_lock(&lkpi_pm_lock);
	__atomic_store_n(&dev->power.usage_count, 0, __ATOMIC_RELEASE);
	dev->power.runtime_enabled = false;
	dev->power.use_autosuspend = false;
	dev->power.autosuspend_ms = 0;
	__atomic_store_n(&dev->power.runtime_status, RPM_SUSPENDED, __ATOMIC_RELEASE);
	mutex_unlock(&lkpi_pm_lock);
}

static void
lkpi_pm_disable_action(void *data)
{
	pm_runtime_disable(data);
}

int
devm_pm_runtime_enable(struct device *dev)
{
	pm_runtime_enable(dev);
	return devm_add_action_or_reset(dev, lkpi_pm_disable_action, dev);
}

int
pm_runtime_get_sync(struct device *dev)
{
    int error=0;
    mutex_lock(&lkpi_pm_lock);
    while (__atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE)==RPM_RESUMING ||
           __atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE)==RPM_SUSPENDING) {
        mutex_unlock(&lkpi_pm_lock); lkpi_darwin_delay_us(100); mutex_lock(&lkpi_pm_lock);
    }
    __atomic_add_fetch(&dev->power.usage_count,1,__ATOMIC_ACQ_REL);
    if (dev->power.runtime_enabled && pm_runtime_status_suspended(dev)) {
        const struct dev_pm_ops *ops=lkpi_pm_ops(dev);
        __atomic_store_n(&dev->power.runtime_status,RPM_RESUMING,__ATOMIC_RELEASE);
        mutex_unlock(&lkpi_pm_lock);
        if (ops && ops->runtime_resume && !dev->power.no_callbacks) error=ops->runtime_resume(dev);
        mutex_lock(&lkpi_pm_lock);
        if (!error) pm_runtime_mark_last_busy(dev);
        __atomic_store_n(&dev->power.runtime_status,error?RPM_SUSPENDED:RPM_ACTIVE,__ATOMIC_RELEASE);
    } else if (__atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE)==RPM_ACTIVE) error=1;
    mutex_unlock(&lkpi_pm_lock); return error;
}

int
pm_runtime_resume_and_get(struct device *dev)
{
	int error = pm_runtime_get_sync(dev);
	if (error < 0) {
		mutex_lock(&lkpi_pm_lock);
		__atomic_sub_fetch(&dev->power.usage_count,1,__ATOMIC_ACQ_REL);
		mutex_unlock(&lkpi_pm_lock);
		return error;
	}
	return 0;
}

int
pm_runtime_put_sync(struct device *dev)
{
	mutex_lock(&lkpi_pm_lock);
	int error=0;
	if (__atomic_load_n(&dev->power.usage_count,__ATOMIC_ACQUIRE)>0 &&
        __atomic_sub_fetch(&dev->power.usage_count,1,__ATOMIC_ACQ_REL)==0 && dev->power.runtime_enabled)
        error=lkpi_pm_suspend_locked(dev);
	mutex_unlock(&lkpi_pm_lock);
	return error;
}

int
pm_runtime_get_if_active(struct device *dev)
{
	int ret;
	mutex_lock(&lkpi_pm_lock);
	const struct dev_pm_ops *ops = lkpi_pm_ops(dev);
	enum rpm_status status=__atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE);
	ret = status!=RPM_RESUMING && status!=RPM_SUSPENDING && ((dev->power.runtime_enabled && status==RPM_ACTIVE) || !dev->power.runtime_enabled ||
	    ops == NULL || dev->power.no_callbacks);
	if (ret)
		__atomic_add_fetch(&dev->power.usage_count,1,__ATOMIC_ACQ_REL);
	mutex_unlock(&lkpi_pm_lock);
	return ret;
}

int
pm_runtime_get_if_in_use(struct device *dev)
{
	int ret;
	mutex_lock(&lkpi_pm_lock);
	ret = __atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE)==RPM_ACTIVE && dev->power.runtime_enabled && __atomic_load_n(&dev->power.usage_count,__ATOMIC_ACQUIRE)>0;
	if (ret)
		__atomic_add_fetch(&dev->power.usage_count,1,__ATOMIC_ACQ_REL);
	mutex_unlock(&lkpi_pm_lock);
	return ret;
}
