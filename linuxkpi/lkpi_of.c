/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/ctype.h>
#include <linux/io.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>
#include "gpud_registry.h"

struct device_node *of_root;
struct device_node *of_chosen;
static struct device_node *lkpi_of_nodes;
static DEFINE_MUTEX(lkpi_of_lock);

static struct device_node *
of_node_for(void *entry, struct device_node *parent)
{
	struct device_node *np;
	for (np = lkpi_of_nodes; np; np = np->lkpi_next)
		if (np->lkpi_entry == entry) {
			lkpi_darwin_of_put(entry);
			return np;
		}
	np = kzalloc(sizeof(*np), GFP_KERNEL);
	if (np == NULL) {
		lkpi_darwin_of_put(entry);
		return NULL;
	}
	np->lkpi_entry = entry;
	np->parent = parent;
	char name[64];
	lkpi_darwin_of_name(entry, name, sizeof(name));
	np->full_name = kasprintf(GFP_KERNEL, "%s", parent == NULL ? "/" : name);
	char *at = kstrdup(np->full_name, GFP_KERNEL);
	if (at && strchr(at, '@'))
		*strchr(at, '@') = '\0';
	np->name = at ? at : "";
	kref_init(&np->kref);

	struct property **pp = &np->properties;
	for (int i = 0;; i++) {
		char pname[64];
		const void *value;
		int len;
		if (lkpi_darwin_of_prop(entry, i, pname, sizeof(pname), &value, &len) < 0)
			break;
		struct property *p = kzalloc(sizeof(*p) + len + 1, GFP_KERNEL);
		if (p == NULL)
			break;
		p->name = kstrdup(pname, GFP_KERNEL);
		p->length = len;
		p->value = p + 1;
		memcpy(p->value, value, len);
		*pp = p;
		pp = &p->next;
		if (!strcmp(pname, "AAPL,phandle") && len == 4) {
            __le32 native;
            memcpy(&native, value, sizeof(native));
            np->phandle = le32_to_cpu(native);
        }
	}
	np->lkpi_next = lkpi_of_nodes;
	lkpi_of_nodes = np;
	return np;
}

static struct device_node *
of_root_node(void)
{
	if (of_root == NULL) {
		void *root = lkpi_darwin_of_root();
		if (root)
			of_root = of_node_for(root, NULL);
	}
	return of_root;
}

struct of_children {
	struct device_node *parent;
	struct device_node **tail;
};

static int
of_child_add(void *context, void *entry)
{
	struct of_children *children = context;
	struct device_node *c = of_node_for(entry, children->parent);
	if (c == NULL)
		return -ENOMEM;
	*children->tail = c;
	children->tail = &c->sibling;
	return 0;
}

static void
of_read_children(struct device_node *np)
{
	if (np->lkpi_children_read)
		return;
	np->lkpi_children_read = true;
	struct lkpi_darwin_profile *profile = lkpi_darwin_profile();
	lkpi_u64 began = profile ? lkpi_darwin_uptime_ns() : 0;
	struct of_children children = { np, &np->child };
	int count = lkpi_darwin_of_children(np->lkpi_entry, of_child_add, &children);
	if (profile) {
		profile->dt_ns += lkpi_darwin_uptime_ns() - began;
		if (count > 0)
			profile->dt_nodes += count;
	}
}

void
lkpi_of_fini(void)
{
	mutex_lock(&lkpi_of_lock);
	while (lkpi_of_nodes) {
		struct device_node *np = lkpi_of_nodes;
		lkpi_of_nodes = np->lkpi_next;
		for (struct property *p = np->properties, *n; p; p = n) {
			n = p->next;
			kfree(p->name);
			kfree(p);
		}
		lkpi_darwin_of_put(np->lkpi_entry);
		kfree(np->full_name);
		kfree(np->name);
		kfree(np);
	}
	of_root = NULL;
	mutex_unlock(&lkpi_of_lock);
}

struct device_node *
lkpi_of_node_from_entry(void *entry)
{
	mutex_lock(&lkpi_of_lock);
	struct device_node *np = of_node_for(entry, NULL);
	mutex_unlock(&lkpi_of_lock);
	return np;
}

struct property *
of_find_property(const struct device_node *np, const char *name, int *lenp)
{
	if (np == NULL)
		return NULL;
	for (struct property *p = np->properties; p; p = p->next)
		if (!strcmp(p->name, name)) {
			if (lenp)
				*lenp = p->length;
			return p;
		}
	return NULL;
}

const void *
of_get_property(const struct device_node *np, const char *name, int *lenp)
{
	struct property *p = of_find_property(np, name, lenp);
	return p ? p->value : NULL;
}

static bool
registry_native_cells(const char *name)
{
    return !strcmp(name, "reg") || !strcmp(name, "#address-cells") || !strcmp(name, "#size-cells") ||
        !strcmp(name, "AAPL,phandle") || !strcmp(name, "interrupts") || !strcmp(name, "interrupt-parent") ||
        !strcmp(name, "#interrupt-cells") || !strcmp(name, "interrupt-map") || !strcmp(name, "interrupt-map-mask");
}
static u32
registry_u32(const char *propname, const void *data)
{
    u32 value;
    memcpy(&value, data, sizeof(value));
    return registry_native_cells(propname) ? le32_to_cpu((__le32)value) : be32_to_cpu((__be32)value);
}

int
of_property_read_u32_index(const struct device_node *np, const char *propname,
    u32 index, u32 *out_value)
{
    struct property *p = of_find_property(np, propname, NULL);
    if (!p || !out_value)
        return -EINVAL;
    if (p->length < 0 || index >= (size_t)p->length / sizeof(u32))
        return -EOVERFLOW;
    *out_value = registry_u32(propname, (const u8 *)p->value + index * sizeof(u32));
    return 0;
}

int
of_property_read_variable_u32_array(const struct device_node *np, const char *propname,
    u32 *out_values, size_t sz_min, size_t sz_max)
{
	struct property *p = of_find_property(np, propname, NULL);
	if (p == NULL || p->length < 0 || (sz_min && !out_values))
		return -EINVAL;
	size_t sz = p->length / sizeof(u32);
	if (sz < sz_min)
		return -EOVERFLOW;
	if (sz_max && sz > sz_max)
		sz = sz_max;
	if (!sz_max)
		sz = sz_min;
    for (size_t i = 0; i < sz; i++)
        out_values[i] = registry_u32(propname, (const u8 *)p->value + i * sizeof(u32));
	return sz;
}

int
of_property_read_variable_u8_array(const struct device_node *np, const char *propname,
    u8 *out_values, size_t sz_min, size_t sz_max)
{
	struct property *p = of_find_property(np, propname, NULL);
	if (p == NULL)
		return -EINVAL;
	size_t sz = p->length;
	if (sz < sz_min)
		return -EOVERFLOW;
	if (!sz_max)
		sz = sz_min;
	else if (sz > sz_max)
		sz = sz_max;
	memcpy(out_values, p->value, sz);
	return sz;
}

int
of_property_read_u64(const struct device_node *np, const char *propname, u64 *out_value)
{
	struct property *p = of_find_property(np, propname, NULL);
	if (p == NULL)
		return -EINVAL;
	if (p->length < 8)
		return -EOVERFLOW;
    if (registry_native_cells(propname)) {
        __le64 value;
        memcpy(&value, p->value, sizeof(value));
        *out_value = le64_to_cpu(value);
    } else {
        *out_value = of_read_number(p->value, 2);
    }
	return 0;
}

int
of_property_read_string(const struct device_node *np, const char *propname, const char **out_string)
{
	struct property *p = of_find_property(np, propname, NULL);
	if (p == NULL)
		return -EINVAL;
	if (!p->value || p->length<=0 || strnlen(p->value, p->length) >= (size_t)p->length)
		return -EILSEQ;
	*out_string = p->value;
	return 0;
}

int
of_property_read_string_helper(const struct device_node *np, const char *propname,
    const char **out_strs, size_t sz, int skip)
{
	struct property *p = of_find_property(np, propname, NULL);
	if (p == NULL)
		return -EINVAL;
	const char *s = p->value, *end = s + p->length;
	int i = 0, n = 0;
	for (; s < end && (!out_strs || i < skip + (int)sz); i++, s += strnlen(s, end - s) + 1) {
		if (i >= skip && out_strs)
			out_strs[n++] = s;
		else if (i >= skip)
			n++;
	}
	if (!out_strs)
		return n;
	return n <= 0 ? -ENODATA : n;
}

int
of_property_match_string(const struct device_node *np, const char *propname, const char *string)
{
	struct property *p = of_find_property(np, propname, NULL);
	if (p == NULL)
		return -EINVAL;
	const char *s = p->value, *end = s + p->length;
	for (int i = 0; s < end; i++, s += strlen(s) + 1)
		if (!strcmp(s, string))
			return i;
	return -ENODATA;
}

int
of_property_count_elems_of_size(const struct device_node *np, const char *propname, int elem_size)
{
	struct property *p = of_find_property(np, propname, NULL);
	if (p == NULL)
		return -EINVAL;
	if (p->length % elem_size)
		return -EINVAL;
	return p->length / elem_size;
}

int
of_device_is_compatible(const struct device_node *np, const char *compat)
{
	return np && of_property_match_string(np, "compatible", compat) >= 0;
}

bool
of_device_is_available(const struct device_node *np)
{
	if (np == NULL)
		return false;
	struct property *status=of_find_property(np,"status",NULL);
	return gpud_status_available(status!=NULL,status?status->value:NULL,status?status->length:0);
}

const struct of_device_id *
of_match_node(const struct of_device_id *matches, const struct device_node *node)
{
	if (!matches || !node)
		return NULL;
	const struct of_device_id *best = NULL;
	int best_index = -1;
	for (; matches->name[0] || matches->type[0] || matches->compatible[0]; matches++)
		if (matches->compatible[0]) {
			int index = of_property_match_string(node, "compatible", matches->compatible);
			if (index >= 0 && (!best || index < best_index)) {
				best = matches;
				best_index = index;
			}
		}
	return best;
}

static struct device_node *
of_walk_next(struct device_node *np)
{
	of_read_children(np);
	if (np->child)
		return np->child;
	while (np) {
		if (np->sibling)
			return np->sibling;
		np = np->parent;
	}
	return NULL;
}

struct device_node *
of_find_compatible_node(struct device_node *from, const char *type, const char *compat)
{
	mutex_lock(&lkpi_of_lock);
	struct device_node *np = from ? of_walk_next(from) : of_root_node();
	for (; np; np = of_walk_next(np))
		if (of_device_is_compatible(np, compat))
			break;
	mutex_unlock(&lkpi_of_lock);
	return np;
}

struct device_node *
of_find_matching_node_and_match(struct device_node *from, const struct of_device_id *matches,
    const struct of_device_id **match)
{
	mutex_lock(&lkpi_of_lock);
	struct device_node *np = from ? of_walk_next(from) : of_root_node();
	for (; np; np = of_walk_next(np)) {
		const struct of_device_id *m = of_match_node(matches, np);
		if (m) {
			if (match)
				*match = m;
			break;
		}
	}
	mutex_unlock(&lkpi_of_lock);
	return np;
}

struct device_node *
of_find_node_by_phandle(phandle handle)
{
	if (!handle)
		return NULL;
	mutex_lock(&lkpi_of_lock);
	struct device_node *np = of_root_node();
	for (; np; np = of_walk_next(np))
		if (np->phandle == handle)
			break;
	mutex_unlock(&lkpi_of_lock);
	return np;
}

struct device_node *
of_find_node_by_path(const char *path)
{
	mutex_lock(&lkpi_of_lock);
	struct device_node *np = of_root_node();
	while (np && *path) {
		while (*path == '/')
			path++;
		if (!*path)
			break;
		size_t len = strcspn(path, "/");
		of_read_children(np);
		struct device_node *c;
		for (c = np->child; c; c = c->sibling)
			if ((strlen(c->full_name) == len && !strncmp(c->full_name, path, len)) ||
			    (strlen(c->name) == len && !strncmp(c->name, path, len)))
				break;
		np = c;
		path += len;
	}
	mutex_unlock(&lkpi_of_lock);
	return np;
}

int
of_node_full_path(const struct device_node *node, char *path, size_t size)
{
    if (!node || !size) return -EINVAL;
    if (!node->parent) {
        if (size < 2) return -ENOSPC;
        strscpy(path, "/", size);
        return 0;
    }
    int error = of_node_full_path(node->parent, path, size);
    if (error) return error;
    if (strcmp(path, "/") && strlcat(path, "/", size) >= size) return -ENOSPC;
    return strlcat(path, node->full_name, size) >= size ? -ENOSPC : 0;
}

struct device_node *
of_get_parent(const struct device_node *node)
{
	return node ? node->parent : NULL;
}

struct device_node *
of_get_next_child(const struct device_node *node, struct device_node *prev)
{
	if (node == NULL)
		return NULL;
	mutex_lock(&lkpi_of_lock);
	of_read_children((struct device_node *)node);
	struct device_node *next = prev ? prev->sibling : node->child;
	mutex_unlock(&lkpi_of_lock);
	return next;
}

struct device_node *
of_get_next_available_child(const struct device_node *node, struct device_node *prev)
{
	struct device_node *c = prev;
	while ((c = of_get_next_child(node, c)) != NULL)
		if (of_device_is_available(c))
			break;
	return c;
}

struct device_node *
of_get_child_by_name(const struct device_node *node, const char *name)
{
	struct device_node *c = NULL;
	while ((c = of_get_next_child(node, c)) != NULL)
		if (of_node_name_eq(c, name))
			break;
	return c;
}

struct device_node *
of_get_compatible_child(const struct device_node *parent, const char *compatible)
{
	struct device_node *c = NULL;
	while ((c = of_get_next_child(parent, c)) != NULL)
		if (of_device_is_compatible(c, compatible))
			break;
	return c;
}

int
of_parse_phandle_with_args(const struct device_node *np, const char *list_name, const char *cells_name,
    int index, struct of_phandle_args *out_args)
{
    int len;
    const void *list = of_get_property(np, list_name, &len);
    if (!list || index < 0 || len < 0 || len % 4)
        return -ENOENT;
    for (u32 offset = 0, cur = 0; offset < (u32)len / 4; cur++) {
        phandle ph = registry_u32(list_name, (const u8 *)list + 4 * offset++);
        struct device_node *target = ph ? of_find_node_by_phandle(ph) : NULL;
        if (!target)
            return -ENOENT;
        u32 count = 0;
        if (cells_name && of_property_read_u32(target, cells_name, &count))
            return -EINVAL;
        if (count > MAX_PHANDLE_ARGS || count > (u32)len / 4 - offset)
            return -EINVAL;
        if (cur == (u32)index) {
            if (out_args) {
                out_args->np = target;
                out_args->args_count = count;
                for (u32 i = 0; i < count; i++)
                    out_args->args[i] = registry_u32(list_name, (const u8 *)list + 4 * (offset + i));
            }
            return 0;
        }
        offset += count;
    }
    return -ENOENT;
}

int
of_parse_phandle_with_fixed_args(const struct device_node *np, const char *list_name, int cells_count,
    int index, struct of_phandle_args *out_args)
{
    int len;
    const void *list = of_get_property(np, list_name, &len);
    if (!list || index < 0 || cells_count < 0 || cells_count > MAX_PHANDLE_ARGS || len < 0 || len % 4)
        return -EINVAL;
    size_t stride = 1 + cells_count;
    if ((size_t)index >= (size_t)len / 4 / stride)
        return -ENOENT;
    list = (const u8 *)list + (size_t)index * stride * 4;
    struct device_node *target = of_find_node_by_phandle(registry_u32(list_name, list));
    if (!target)
        return -ENOENT;
    if (out_args) {
        out_args->np = target;
        out_args->args_count = cells_count;
        for (int i = 0; i < cells_count; i++)
            out_args->args[i] = registry_u32(list_name, (const u8 *)list + 4 * (i + 1));
    }
    return 0;
}

struct device_node *
of_parse_phandle(const struct device_node *np, const char *name, int index)
{
    struct of_phandle_args args;
    if (of_parse_phandle_with_fixed_args(np, name, 0, index, &args))
        return NULL;
    return args.np;
}

int
of_count_phandle_with_args(const struct device_node *np, const char *list_name, const char *cells_name)
{
	int n = 0;
	while (of_parse_phandle_with_args(np, list_name, cells_name, n, NULL) == 0)
		n++;
	return n ? n : -ENOENT;
}

int
of_alias_get_id(struct device_node *np, const char *stem)
{
	struct device_node *aliases = of_find_node_by_path("/aliases");
	if (aliases == NULL || np == NULL)
		return -ENODEV;
	size_t sl = strlen(stem);
	for (struct property *p = aliases->properties; p; p = p->next) {
		if (strncmp(p->name, stem, sl) || !isdigit(p->name[sl]))
			continue;
		if (of_find_node_by_path(p->value) == np)
			return simple_strtol(p->name + sl, NULL, 10);
	}
	return -ENODEV;
}

int
of_alias_get_highest_id(const char *stem)
{
	struct device_node *aliases = of_find_node_by_path("/aliases");
	int id = -ENODEV;
	if (aliases == NULL)
		return id;
	size_t sl = strlen(stem);
	for (struct property *p = aliases->properties; p; p = p->next)
		if (!strncmp(p->name, stem, sl) && isdigit(p->name[sl]))
			id = max_t(int, id, simple_strtol(p->name + sl, NULL, 10));
	return id;
}

int
of_address_to_resource(struct device_node *dev, int index, struct resource *r)
{
    if (!dev || index < 0 || !r)
        return -EINVAL;
    int len;
    const void *reg = of_get_property(dev, "reg", &len);
    if (!reg || len <= 0 || len % 16 || (unsigned int)index >= (unsigned int)len / 16)
        return -EINVAL;
    __le64 pair[2];
    memcpy(pair, (const u8 *)reg + (size_t)index * 16, sizeof(pair));
    u64 start = le64_to_cpu(pair[0]), size = le64_to_cpu(pair[1]);
    if (!size || start > U64_MAX - (size - 1))
        return -EINVAL;
    *r = (struct resource){ .start = start, .end = start + size - 1,
        .flags = IORESOURCE_MEM, .name = dev->full_name };
    return 0;
}

void __iomem *
of_iomap(struct device_node *node, int index)
{
	struct resource r;
	if (of_address_to_resource(node, index, &r))
		return NULL;
	return ioremap(r.start, resource_size(&r));
}

int
of_dma_configure(struct device *dev, struct device_node *np, bool force_dma)
{
	(void)force_dma;
	if (dev == NULL || np == NULL)
		return -EINVAL;
	void *service = lkpi_darwin_service(np->lkpi_entry);
	if (service == NULL) {
		dev_err(dev, "DMA through %s: it is not an IOService\n", np->full_name);
		return -ENODEV;
	}
	u64 reach = 0;
	int windows = lkpi_darwin_dma_reach(service, &reach);
	if (windows && reach == 0) {
		dev_err(dev, "DMA through %s: its dma-ranges reach no RAM from address 0\n", np->full_name);
		lkpi_darwin_service_release(service);
		return -EINVAL;
	}
	if (dev->lkpi_dma_service)
		lkpi_darwin_service_release(dev->lkpi_dma_service);
	dev->lkpi_dma_service = service;
	dev->lkpi_dma_reach = windows ? reach : 0;
	if (windows)
		dev_info(dev, "DMA through %s: RAM below %#llx, at its bus addresses\n", np->full_name,
		    (unsigned long long)reach);
	else
		dev_info(dev, "DMA through %s: at the CPU's addresses\n", np->full_name);
	return 0;
}
