/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/pm_opp.h>
#include <linux/slab.h>
#include <linux/sort.h>
#include <linux/string.h>

#define OPP_LIMIT 32
#define OPP_ALL_PARTS 0xfU
struct dev_pm_opp {
	unsigned long freq;
	u32 level, peak_kbps;
	struct device_node *np;
};
struct opp_table {
	struct device *dev;
	struct opp_table *next;
	u32 supported;
	unsigned int count;
	struct dev_pm_opp entries[OPP_LIMIT];
};
static struct opp_table *tables;
static DEFINE_MUTEX(tables_lock);

static struct opp_table *table_find(struct device *dev)
{
	mutex_lock(&tables_lock);
	struct opp_table *table = tables;
	while (table && table->dev != dev)
		table = table->next;
	mutex_unlock(&tables_lock);
	return table;
}
static void table_release(void *data)
{
	struct opp_table *table = data, **link;
	mutex_lock(&tables_lock);
	for (link = &tables; *link && *link != table; link = &(*link)->next)
		;
	if (*link)
		*link = table->next;
	mutex_unlock(&tables_lock);
	for (unsigned int i = 0; i < table->count; i++)
		of_node_put(table->entries[i].np);
	kfree(table);
}
static struct opp_table *table_get(struct device *dev)
{
	struct opp_table *table = table_find(dev);
	if (table)
		return table;
	table = kzalloc(sizeof(*table), GFP_KERNEL);
	if (!table)
		return ERR_PTR(-ENOMEM);
	table->dev = dev;
	mutex_lock(&tables_lock);
	table->next = tables;
	tables = table;
	mutex_unlock(&tables_lock);
	int error = devm_add_action_or_reset(dev, table_release, table);
	return error ? ERR_PTR(error) : table;
}
static int entry_order(const void *a, const void *b)
{
	const struct dev_pm_opp *x = a, *y = b;
	return x->freq < y->freq ? -1 : x->freq > y->freq;
}
static int entry_add(struct opp_table *table, struct dev_pm_opp entry)
{
	for (unsigned int i = 0; i < table->count; i++)
		if (table->entries[i].freq == entry.freq)
			return -EEXIST;
	if (table->count == OPP_LIMIT)
		return -ENOSPC;
	table->entries[table->count++] = entry;
	sort(table->entries, table->count, sizeof(entry), entry_order, NULL);
	return 0;
}
static bool entry_supported(const struct opp_table *table, struct device_node *np)
{
	u32 mask;
	if (of_property_read_u32(np, "opp-supported-hw", &mask))
		return true;
	return table->supported ? (mask & table->supported) != 0 : (mask & OPP_ALL_PARTS) == OPP_ALL_PARTS;
}
static void table_limit(struct opp_table *table)
{
	if (!of_device_is_compatible(table->dev->of_node, "qcom,adreno"))
		return;
	while (table->count > 1)
		of_node_put(table->entries[--table->count].np);
}
int devm_pm_opp_of_add_table(struct device *dev)
{
	struct opp_table *table = table_get(dev);
	if (IS_ERR(table))
		return PTR_ERR(table);
	struct device_node *list = of_parse_phandle(dev->of_node, "operating-points-v2", 0);
	if (!list)
		return -ENODEV;
	int error = 0;
	for (struct device_node *np = of_get_next_child(list, NULL); np; np = of_get_next_child(list, np)) {
		struct dev_pm_opp entry = { .np = np };
		u64 rate;
		if (!of_device_is_available(np) || of_property_read_u64(np, "opp-hz", &rate) || !rate ||
		    !entry_supported(table, np))
			continue;
		entry.freq = rate;
		of_property_read_u32(np, "opp-level", &entry.level);
		of_property_read_u32(np, "opp-peak-kBps", &entry.peak_kbps);
		error = entry_add(table, entry);
		if (error) {
			of_node_put(np);
			break;
		}
		of_node_get(np);
	}
	of_node_put(list);
	if (error)
		return error;
	table_limit(table);
	return table->count ? 0 : -ENODEV;
}
int devm_pm_opp_set_clkname(struct device *dev, const char *name) { return 0; }
int devm_pm_opp_set_supported_hw(struct device *dev, const u32 *versions, unsigned int count)
{
	if (count != 1 || !versions[0])
		return -EINVAL;
	struct opp_table *table = table_get(dev);
	if (IS_ERR(table))
		return PTR_ERR(table);
	if (table->count)
		return -EBUSY;
	table->supported = versions[0];
	return 0;
}
int dev_pm_opp_of_find_icc_paths(struct device *dev, void *table) { return 0; }
int dev_pm_opp_add(struct device *dev, unsigned long freq, unsigned long volt)
{
	struct opp_table *table = table_get(dev);
	return IS_ERR(table) ? PTR_ERR(table) : entry_add(table, (struct dev_pm_opp){ .freq = freq });
}
int dev_pm_opp_get_opp_count(struct device *dev)
{
	struct opp_table *table = table_find(dev);
	return table && table->count ? (int)table->count : -ENODEV;
}
struct dev_pm_opp *dev_pm_opp_find_freq_exact(struct device *dev, unsigned long freq, bool available)
{
	struct opp_table *table = table_find(dev);
	if (!table)
		return ERR_PTR(-ENODEV);
	for (unsigned int i = 0; available && i < table->count; i++)
		if (table->entries[i].freq == freq)
			return &table->entries[i];
	return ERR_PTR(-ERANGE);
}
struct dev_pm_opp *dev_pm_opp_find_freq_ceil(struct device *dev, unsigned long *freq)
{
	struct opp_table *table = table_find(dev);
	if (!table)
		return ERR_PTR(-ENODEV);
	for (unsigned int i = 0; i < table->count; i++)
		if (table->entries[i].freq >= *freq) {
			*freq = table->entries[i].freq;
			return &table->entries[i];
		}
	return ERR_PTR(-ERANGE);
}
struct dev_pm_opp *dev_pm_opp_find_freq_floor(struct device *dev, unsigned long *freq)
{
	struct opp_table *table = table_find(dev);
	if (!table)
		return ERR_PTR(-ENODEV);
	for (unsigned int i = table->count; i--;)
		if (table->entries[i].freq <= *freq) {
			*freq = table->entries[i].freq;
			return &table->entries[i];
		}
	return ERR_PTR(-ERANGE);
}
struct dev_pm_opp *dev_pm_opp_find_bw_ceil(struct device *dev, unsigned int *bw, int index)
{
	struct opp_table *table = table_find(dev);
	struct dev_pm_opp *found = NULL;
	if (!table || index)
		return ERR_PTR(-ENODEV);
	for (unsigned int i = 0; i < table->count; i++) {
		struct dev_pm_opp *entry = &table->entries[i];
		if (entry->peak_kbps >= *bw && (!found || entry->peak_kbps < found->peak_kbps))
			found = entry;
	}
	if (!found)
		return ERR_PTR(-ERANGE);
	*bw = found->peak_kbps;
	return found;
}
unsigned long dev_pm_opp_get_freq(struct dev_pm_opp *opp) { return IS_ERR_OR_NULL(opp) ? 0 : opp->freq; }
unsigned int dev_pm_opp_get_level(struct dev_pm_opp *opp) { return IS_ERR_OR_NULL(opp) ? 0 : opp->level; }
unsigned long dev_pm_opp_get_bw(struct dev_pm_opp *opp, bool peak, int index)
{ return IS_ERR_OR_NULL(opp) || !peak || index ? 0 : opp->peak_kbps; }
struct device_node *dev_pm_opp_get_of_node(struct dev_pm_opp *opp)
{ return IS_ERR_OR_NULL(opp) ? NULL : of_node_get(opp->np); }
void dev_pm_opp_put(struct dev_pm_opp *opp) { }
int dev_pm_opp_set_opp(struct device *dev, struct dev_pm_opp *opp) { return 0; }
int dev_pm_opp_set_rate(struct device *dev, unsigned long freq) { return 0; }
