/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_LINUX_OF_H
#define _LKPI_LINUX_OF_H

#include <linux/types.h>
#include <linux/bitops.h>
#include <linux/errno.h>
#include <linux/kobject.h>
#include <linux/mod_devicetable.h>
#include <linux/list.h>
#include <linux/property.h>
#include <linux/err.h>
#include <asm/byteorder.h>
#include <linux/string.h>
#include <linux/cleanup.h>
#include <linux/kref.h>

typedef u32 phandle;
struct property {
	char *name;
	int length;
	void *value;
	struct property *next;
};
struct device_node {
	const char *name;
	phandle phandle;
	const char *full_name;
	struct fwnode_handle fwnode;
	struct property *properties;
	struct device_node *parent, *child, *sibling;
	struct kref kref;
	void *lkpi_entry;
	struct device_node *lkpi_next;
	bool lkpi_children_read;
};
#define MAX_PHANDLE_ARGS 16
struct of_phandle_args {
	struct device_node *np;
	int args_count;
	uint32_t args[MAX_PHANDLE_ARGS];
};
#define of_node_get(np) (np)
#define of_node_put(np) do { (void)(np); } while (0)
DEFINE_FREE(device_node, struct device_node *, if (_T) of_node_put(_T))
#define to_of_node(fwnode) container_of(fwnode, struct device_node, fwnode)
#define of_fwnode_handle(node) ((node) ? &(node)->fwnode : NULL)
static inline bool is_of_node(const struct fwnode_handle *fwnode) { return fwnode != NULL; }
struct property *of_find_property(const struct device_node *np, const char *name, int *lenp);
const void *of_get_property(const struct device_node *node, const char *name, int *lenp);
static inline bool of_property_present(const struct device_node *np, const char *propname)
{ return of_find_property(np, propname, NULL) != NULL; }
static inline bool of_property_read_bool(const struct device_node *np, const char *propname)
{ return of_property_present(np, propname); }
int of_property_read_variable_u32_array(const struct device_node *np, const char *propname,
    u32 *out_values, size_t sz_min, size_t sz_max);
int of_property_read_u32_index(const struct device_node *np, const char *propname,
    u32 index, u32 *out_value);
int of_property_read_variable_u8_array(const struct device_node *np, const char *propname,
    u8 *out_values, size_t sz_min, size_t sz_max);
int of_property_read_u64(const struct device_node *np, const char *propname, u64 *out_value);
static inline int of_property_read_u32_array(const struct device_node *np, const char *propname, u32 *out_values, size_t sz)
{ int ret = of_property_read_variable_u32_array(np, propname, out_values, sz, 0); return ret >= 0 ? 0 : ret; }
static inline int of_property_read_u8_array(const struct device_node *np, const char *propname, u8 *out_values, size_t sz)
{ int ret = of_property_read_variable_u8_array(np, propname, out_values, sz, 0); return ret >= 0 ? 0 : ret; }
static inline int of_property_read_u32(const struct device_node *np, const char *propname, u32 *out_value)
{ return of_property_read_u32_array(np, propname, out_value, 1); }
static inline int of_property_read_s32(const struct device_node *np, const char *propname, s32 *out_value)
{ return of_property_read_u32(np, propname, (u32 *)out_value); }
int of_property_read_string(const struct device_node *np, const char *propname, const char **out_string);
int of_property_read_string_helper(const struct device_node *np, const char *propname,
    const char **out_strs, size_t sz, int index);
static inline int of_property_read_string_index(const struct device_node *np, const char *propname, int index, const char **output)
{ int rc = of_property_read_string_helper(np, propname, output, 1, index); return rc < 0 ? rc : 0; }
static inline int of_property_count_strings(const struct device_node *np, const char *propname)
{ return of_property_read_string_helper(np, propname, NULL, 0, 0); }
int of_property_match_string(const struct device_node *np, const char *propname, const char *string);
const void *of_device_get_match_data(const struct device *dev);
struct device_node *of_find_matching_node_and_match(struct device_node *from,
    const struct of_device_id *matches, const struct of_device_id **match);
#define of_find_matching_node(from, matches) of_find_matching_node_and_match(from, matches, NULL)
int of_property_count_elems_of_size(const struct device_node *np, const char *propname, int elem_size);
static inline int of_property_count_u32_elems(const struct device_node *np, const char *propname)
{ return of_property_count_elems_of_size(np, propname, sizeof(u32)); }
int of_device_is_compatible(const struct device_node *device, const char *compat);
bool of_device_is_available(const struct device_node *device);
const struct of_device_id *of_match_node(const struct of_device_id *matches, const struct device_node *node);
struct device_node *of_find_compatible_node(struct device_node *from, const char *type, const char *compat);
struct device_node *of_find_node_by_phandle(phandle handle);
struct device_node *of_find_node_by_path(const char *path);

int of_node_full_path(const struct device_node *node, char *path, size_t size);
struct device_node *of_get_parent(const struct device_node *node);
struct device_node *of_get_next_child(const struct device_node *node, struct device_node *prev);
struct device_node *of_get_next_available_child(const struct device_node *node, struct device_node *prev);
struct device_node *of_get_child_by_name(const struct device_node *node, const char *name);
struct device_node *of_get_compatible_child(const struct device_node *parent, const char *compatible);
struct device_node *of_parse_phandle(const struct device_node *np, const char *phandle_name, int index);
int of_parse_phandle_with_args(const struct device_node *np, const char *list_name, const char *cells_name,
    int index, struct of_phandle_args *out_args);
int of_parse_phandle_with_fixed_args(const struct device_node *np, const char *list_name, int cells_count,
    int index, struct of_phandle_args *out_args);
int of_count_phandle_with_args(const struct device_node *np, const char *list_name, const char *cells_name);
int of_alias_get_highest_id(const char *stem);
int of_alias_get_id(struct device_node *np, const char *stem);
static inline const char *of_node_full_name(const struct device_node *np) { return np ? np->full_name : "<no-node>"; }
static inline bool of_node_name_eq(const struct device_node *np, const char *name) { return np && !strcmp(np->name, name); }
static inline bool of_node_is_root(const struct device_node *node) { return node && node->parent == NULL; }
static inline int of_n_addr_cells(struct device_node *np) { return 2; }
static inline int of_n_size_cells(struct device_node *np) { return 2; }
extern struct device_node *of_root;
extern struct device_node *of_chosen;
#define for_each_child_of_node(parent, child) \
	for (child = of_get_next_child(parent, NULL); child != NULL; child = of_get_next_child(parent, child))
#define for_each_available_child_of_node(parent, child) \
	for (child = of_get_next_available_child(parent, NULL); child != NULL; child = of_get_next_available_child(parent, child))
#define for_each_child_of_node_scoped(parent, child) \
	for (struct device_node *child = of_get_next_child(parent, NULL); child != NULL; child = of_get_next_child(parent, child))
#define for_each_available_child_of_node_scoped(parent, child) \
	for (struct device_node *child = of_get_next_available_child(parent, NULL); child != NULL; child = of_get_next_available_child(parent, child))
#define for_each_property_of_node(dn, pp) for (pp = (dn) ? (dn)->properties : NULL; pp != NULL; pp = pp->next)
#define for_each_compatible_node(dn, type, compatible) \
	for (dn = of_find_compatible_node(NULL, type, compatible); dn; dn = of_find_compatible_node(dn, type, compatible))
static inline u64 of_read_number(const __be32 *cell, int size)
{ u64 r = 0; for (; size--; cell++) r = (r << 32) | be32_to_cpu(*cell); return r; }
#define of_compat_cmp(s1, s2, l) strcasecmp((s1), (s2))
#define of_prop_cmp(s1, s2) strcmp((s1), (s2))
#define of_node_cmp(s1, s2) strcasecmp((s1), (s2))
#define OF_BAD_ADDR ((u64)-1)
#define of_have_populated_dt() true
#define of_machine_is_compatible(c) of_device_is_compatible(of_root, c)
static inline const char *of_prop_next_string(struct property *prop, const char *cur)
{ const void *curv = cur; if (!prop) return NULL; if (!cur) return prop->value;
  curv += strlen(cur) + 1; if (curv >= prop->value + prop->length) return NULL; return curv; }
#define of_property_for_each_string(np, propname, prop, s) \
	for (prop = of_find_property(np, propname, NULL), s = of_prop_next_string(prop, NULL); s; s = of_prop_next_string(prop, s))
#endif
