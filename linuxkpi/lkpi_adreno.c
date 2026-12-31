/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/adreno-smmu-priv.h>
#include <linux/clk.h>
#include <linux/ctype.h>
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/io-pgtable.h>
#include <linux/iommu.h>
#include <linux/kernel.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/pm_domain.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>
#include <linux/soc/qcom/ubwc.h>
#include <linux/string.h>
#include <soc/qcom/cmd-db.h>
#include <lkpi/adreno.h>
#include <lkpi/adreno_maps.h>
#include <lkpi/darwin.h>
#include <lkpi/panfrost.h>
#include "gpud_gpu_lifecycle.h"
#include "gpud_gpu_memory.h"

int devm_clk_bulk_get_all(struct device *dev, struct clk_bulk_data **clocks)
{
	*clocks = NULL;
	int bytes = 0;
	const char *names = of_get_property(dev->of_node, "clock-names", &bytes);
	if (!names)
		return 0;
	if (bytes <= 0 || names[bytes - 1])
		return -EINVAL;
	int count = of_property_count_strings(dev->of_node, "clock-names");
	if (count <= 0)
		return -EINVAL;
	struct clk_bulk_data *list = devm_kcalloc(dev, count, sizeof(*list), GFP_KERNEL);
	if (!list)
		return -ENOMEM;
	for (int i = 0; i < count; i++) {
		int error = of_property_read_string_index(dev->of_node, "clock-names", i, &list[i].id);
		if (error)
			return error;
	}
	*clocks = list;
	return count;
}

struct power_domain {
	struct device dev;
	struct notifier_block *notifier;
};
static DEFINE_MUTEX(power_lock);
static struct power_domain *cx_domain;
static bool powered, ended;

bool lkpi_adreno_powered(void)
{
	mutex_lock(&power_lock);
	bool on = powered;
	mutex_unlock(&power_lock);
	return on;
}
int lkpi_adreno_power_end(void)
{
	mutex_lock(&power_lock);
	int error = lkpi_adreno_power(0);
	if (!error) {
		powered = false;
		ended = true;
	}
	mutex_unlock(&power_lock);
	return error;
}

int clk_bulk_prepare_enable(int count, const struct clk_bulk_data *clocks)
{
	if (!count)
		return 0;
	mutex_lock(&power_lock);
	int error = ended ? -ENODEV : powered ? -EBUSY : lkpi_adreno_power(1);
	if (!error)
		powered = true;
	mutex_unlock(&power_lock);
	return error;
}
void clk_bulk_disable_unprepare(int count, const struct clk_bulk_data *clocks)
{
	if (!count)
		return;
	mutex_lock(&power_lock);
	int error = powered ? lkpi_adreno_power(0) : 0;
	if (!error) {
		powered = false;
		if (cx_domain)
			cx_domain->notifier->notifier_call(cx_domain->notifier, GENPD_NOTIFY_OFF, NULL);
	}
	mutex_unlock(&power_lock);
	if (error) {
		pr_err("Adreno power off result=%d\n", error);
		gpud_gpu_retirement_fail(error);
	}
}

static void domain_release(struct device *dev) { kfree(container_of(dev, struct power_domain, dev)); }
struct device *dev_pm_domain_attach_by_name(struct device *dev, const char *name)
{
	if (of_property_match_string(dev->of_node, "power-domain-names", name) < 0)
		return ERR_PTR(-ENODEV);
	struct power_domain *domain = kzalloc(sizeof(*domain), GFP_KERNEL);
	if (!domain)
		return ERR_PTR(-ENOMEM);
	device_initialize(&domain->dev);
	dev_set_name(&domain->dev, "adreno-%s", name);
	domain->dev.release = domain_release;
	return &domain->dev;
}
int dev_pm_genpd_add_notifier(struct device *dev, struct notifier_block *block)
{
	struct power_domain *domain = container_of(dev, struct power_domain, dev);
	mutex_lock(&power_lock);
	int error = domain->notifier ? -EEXIST : 0;
	if (!error) {
		domain->notifier = block;
		cx_domain = domain;
	}
	mutex_unlock(&power_lock);
	return error;
}
int dev_pm_genpd_remove_notifier(struct device *dev)
{
	struct power_domain *domain = container_of(dev, struct power_domain, dev);
	mutex_lock(&power_lock);
	domain->notifier = NULL;
	if (cx_domain == domain)
		cx_domain = NULL;
	mutex_unlock(&power_lock);
	return 0;
}

int request_firmware(const struct firmware **firmware, const char *name, struct device *dev)
{
	*firmware = NULL;
	struct firmware *image = kzalloc(sizeof(*image), GFP_KERNEL);
	if (!image)
		return -ENOMEM;
	int error = lkpi_adreno_firmware(name, &image->priv, &image->size);
	if (error) {
		kfree(image);
		return error;
	}
	image->data = image->priv;
	*firmware = image;
	return 0;
}
void release_firmware(const struct firmware *firmware)
{
	if (IS_ERR_OR_NULL(firmware))
		return;
	lkpi_darwin_free(firmware->priv, firmware->size);
	kfree(firmware);
}

static struct device_node *gpu_node(void) { return of_find_compatible_node(NULL, NULL, "qcom,adreno"); }
u32 cmd_db_read_addr(const char *name)
{
	struct device_node *node = gpu_node();
	u32 address = 0;
	int index = node ? of_property_match_string(node, "pie,cmd-db-names", name) : -ENODEV;
	if (index >= 0 && of_property_read_u32_index(node, "pie,cmd-db-addresses", index, &address))
		address = 0;
	of_node_put(node);
	return address;
}
const void *cmd_db_read_aux_data(const char *name, size_t *length)
{
	char property[32];
	int bytes = 0;
	struct device_node *node = gpu_node();
	const void *data = NULL;
	if (node && snprintf(property, sizeof(property), "pie,cmd-db-%s", name) < (int)sizeof(property))
		data = of_get_property(node, property, &bytes);
	of_node_put(node);
	if (length)
		*length = data ? bytes : 0;
	return data ? data : ERR_PTR(-ENODEV);
}

static const struct qcom_ubwc_cfg_data sm8250_ubwc = {
	.ubwc_enc_version = UBWC_4_0,
	.ubwc_dec_version = UBWC_4_0,
	.ubwc_swizzle = UBWC_SWIZZLE_ENABLE_LVL2 | UBWC_SWIZZLE_ENABLE_LVL3,
	.ubwc_bank_spread = true,
	.highest_bank_bit = 16,
	.macrotile_mode = true,
};
const struct qcom_ubwc_cfg_data *qcom_ubwc_config_get_data(void)
{
	struct device_node *root = of_find_node_by_path("/");
	bool known = root && of_device_is_compatible(root, "qcom,sm8250");
	of_node_put(root);
	return known ? &sm8250_ubwc : ERR_PTR(-EINVAL);
}

#define TABLE_BITS 48
#define SMALL_PAGE SZ_4K
#define LARGE_PAGE SZ_2M
struct adreno_domain {
	struct iommu_domain base;
	struct adreno_domain *next;
	struct device *dev;
	enum lkpi_adreno_space space;
	struct io_pgtable_ops *ops;
	struct lkpi_adreno_maps *maps;
	struct adreno_smmu_priv *priv;
	iommu_fault_handler_t handler;
	void *handler_argument;
	bool client;
};
#define to_domain(d) container_of(d, struct adreno_domain, base)
static struct lkpi_panfrost_pool *table_pool;
static unsigned int table_users;
static DEFINE_MUTEX(domain_lock);
static struct adreno_domain *attached;

static void *table_alloc(void *cookie, size_t size, gfp_t flags)
{ return lkpi_panfrost_pool_alloc(table_pool, size, flags); }
static void table_free(void *cookie, void *pages, size_t size)
{ lkpi_panfrost_pool_free(table_pool, pages, size); }

static void space_flush(enum lkpi_adreno_space space)
{
	int error = lkpi_adreno_table_flush(space);
	if (!error)
		return;
	pr_err("Adreno translation flush space=%u result=%d\n", space, error);
	gpud_gpu_retirement_fail(error);
}
static void domain_flush(const struct adreno_domain *domain)
{
	space_flush(domain->space);
	if (domain->client)
		space_flush(LKPI_ADRENO_CLIENT);
}
static void flush_all(void *cookie) { domain_flush(cookie); }
static void flush_walk(unsigned long address, size_t size, size_t granule, void *cookie) { domain_flush(cookie); }
static void flush_page(struct iommu_iotlb_gather *gather, unsigned long address, size_t granule, void *cookie) { }
static const struct iommu_flush_ops flush_ops = {
	.tlb_flush_all = flush_all,
	.tlb_flush_walk = flush_walk,
	.tlb_add_page = flush_page,
};

static const struct io_pgtable_cfg *driver_config(const void *cookie)
{
	const struct adreno_domain *domain = cookie;
	return &io_pgtable_ops_to_pgtable(domain->ops)->cfg;
}
static int client_config(const void *cookie, const struct io_pgtable_cfg *cfg)
{
	struct adreno_domain *domain = (struct adreno_domain *)cookie;
	int error = lkpi_adreno_table_set(LKPI_ADRENO_CLIENT, cfg ? cfg->arm_lpae_s1_cfg.ttbr : 0);
	if (!error)
		domain->client = cfg != NULL;
	else if (!cfg)
		gpud_gpu_retirement_fail(error);
	return error;
}

bool device_iommu_mapped(struct device *dev) { return dev->of_node && of_property_present(dev->of_node, "iommus"); }
struct iommu_domain *iommu_paging_domain_alloc(struct device *dev)
{
	struct adreno_domain *domain = kzalloc(sizeof(*domain), GFP_KERNEL);
	if (!domain)
		return ERR_PTR(-ENOMEM);
	domain->space = of_device_is_compatible(dev->of_node, "qcom,adreno-gmu") ? LKPI_ADRENO_GMU : LKPI_ADRENO_DRIVER;
	if (domain->space == LKPI_ADRENO_DRIVER) {
		domain->base.geometry.aperture_start = ~0UL << TABLE_BITS;
		domain->base.geometry.aperture_end = ~0UL;
	} else {
		domain->base.geometry.aperture_end = (1UL << TABLE_BITS) - 1;
	}
	domain->base.geometry.force_aperture = true;
	return &domain->base;
}
void iommu_domain_free(struct iommu_domain *base)
{
	struct adreno_domain *domain = to_domain(base);
	if (!domain->ops) {
		kfree(domain);
		return;
	}
	domain->priv = NULL;
	get_device(domain->dev);
	mutex_lock(&domain_lock);
	domain->next = attached;
	attached = domain;
	mutex_unlock(&domain_lock);
}
int iommu_set_pgtable_quirks(struct iommu_domain *base, unsigned long quirks) { return quirks ? -EOPNOTSUPP : 0; }

static int pool_retain(void)
{
	mutex_lock(&domain_lock);
	if (!table_users)
		table_pool = lkpi_panfrost_pool_create_shared();
	int error = table_pool ? 0 : -ENOMEM;
	if (!error)
		table_users++;
	mutex_unlock(&domain_lock);
	return error;
}
static void pool_release(void)
{
	mutex_lock(&domain_lock);
	if (!--table_users) {
		lkpi_panfrost_pool_destroy(table_pool);
		table_pool = NULL;
	}
	mutex_unlock(&domain_lock);
}
int iommu_attach_device(struct iommu_domain *base, struct device *dev)
{
	struct adreno_domain *domain = to_domain(base);
	if (domain->ops)
		return -EBUSY;
	struct lkpi_adreno_maps *maps = lkpi_adreno_maps_create();
	int error = maps ? pool_retain() : -ENOMEM;
	if (error) {
		lkpi_adreno_maps_end(maps);
		return error;
	}
	struct io_pgtable_cfg cfg = {
		.quirks = domain->space == LKPI_ADRENO_DRIVER ? IO_PGTABLE_QUIRK_ARM_TTBR1 : 0,
		.pgsize_bitmap = SMALL_PAGE | LARGE_PAGE,
		.ias = TABLE_BITS,
		.oas = 36,
		.coherent_walk = false,
		.tlb = &flush_ops,
		.iommu_dev = dev,
		.alloc = table_alloc,
		.free = table_free,
	};
	struct io_pgtable_ops *ops = alloc_io_pgtable_ops(ARM_64_LPAE_S1, &cfg, domain);
	if (!ops) {
		pool_release();
		lkpi_adreno_maps_end(maps);
		return -ENOMEM;
	}
	error = lkpi_adreno_table_set(domain->space, cfg.arm_lpae_s1_cfg.ttbr);
	if (error) {
		free_io_pgtable_ops(ops);
		pool_release();
		lkpi_adreno_maps_end(maps);
		return error;
	}
	domain->ops = ops;
	domain->maps = maps;
	domain->dev = dev;
	if (domain->space == LKPI_ADRENO_DRIVER) {
		domain->priv = dev_get_drvdata(dev);
		*domain->priv = (struct adreno_smmu_priv){
			.cookie = domain, .get_ttbr1_cfg = driver_config, .set_ttbr0_cfg = client_config,
		};
	}
	return 0;
}
void iommu_detach_device(struct iommu_domain *base, struct device *dev)
{
	struct adreno_domain *domain = to_domain(base);
	if (!domain->ops)
		return;
	int error = lkpi_adreno_table_set(domain->space, 0);
	if (error) {
		pr_err("Adreno table detach space=%u result=%d\n", domain->space, error);
		gpud_gpu_retirement_fail(error);
		return;
	}
	if (domain->priv)
		*domain->priv = (struct adreno_smmu_priv){ 0 };
	free_io_pgtable_ops(domain->ops);
	domain->ops = NULL;
	lkpi_adreno_maps_end(domain->maps);
	domain->maps = NULL;
	pool_release();
}
void lkpi_adreno_domains_free(void)
{
	mutex_lock(&domain_lock);
	struct adreno_domain *domain = attached, *next;
	attached = NULL;
	mutex_unlock(&domain_lock);
	for (; domain; domain = next) {
		struct device *dev = domain->dev;
		next = domain->next;
		iommu_detach_device(&domain->base, dev);
		iommu_domain_free(&domain->base);
		put_device(dev);
	}
}

int lkpi_adreno_reach(phys_addr_t physical, size_t length, u64 *bus)
{
	if (!lkpi_darwin_dma_address(NULL, physical, bus))
		return -ERANGE;
	return lkpi_errno_from_bsd(gpud_gpu_validate_dma(physical, *bus, length));
}
static unsigned long domain_address(const struct adreno_domain *domain, unsigned long address)
{
	return domain->space == LKPI_ADRENO_DRIVER ? address | (~0UL << TABLE_BITS) : address;
}
static size_t step_size(unsigned long address, size_t length, size_t *count)
{
	if (!(address & (LARGE_PAGE - 1)) && length >= LARGE_PAGE) {
		*count = length / LARGE_PAGE;
		return LARGE_PAGE;
	}
	size_t edge = LARGE_PAGE - (address & (LARGE_PAGE - 1));
	*count = min(edge, length) / SMALL_PAGE;
	return SMALL_PAGE;
}
static int segment_map(struct adreno_domain *domain, unsigned long address, phys_addr_t physical, size_t length,
    int prot, size_t *done)
{
	u64 bus;
	int error = lkpi_adreno_reach(physical, length, &bus);
	if (!error && (((address | bus | length) & (SMALL_PAGE - 1)) || !length))
		error = -EINVAL;
	while (!error && length) {
		size_t count, mapped = 0;
		size_t size = step_size(address, length, &count);
		if (size == LARGE_PAGE && (bus & (LARGE_PAGE - 1))) {
			size = SMALL_PAGE;
			count = LARGE_PAGE / SMALL_PAGE;
		}
		error = domain->ops->map_pages(domain->ops, address, bus, size, count, prot, GFP_KERNEL, &mapped);
		if (!error && !mapped)
			error = -EIO;
		address += mapped;
		bus += mapped;
		length -= mapped;
		*done += mapped;
	}
	return error;
}
ssize_t iommu_map_sgtable(struct iommu_domain *base, unsigned long address, struct sg_table *table, int prot)
{
	struct adreno_domain *domain = to_domain(base);
	struct scatterlist *segment;
	unsigned int i;
	size_t done = 0, noted = 0;
	int error = domain->ops ? 0 : -ENODEV;
	address = domain_address(domain, address);
	for_each_sgtable_sg(table, segment, i) {
		if (error)
			break;
		error = lkpi_adreno_maps_add(domain->maps, address + done, segment->length, sg_page(segment));
		if (error)
			break;
		noted = done + segment->length;
		error = segment_map(domain, address + done, sg_phys(segment), segment->length, prot, &done);
	}
	if (!error)
		return done;
	if (done && iommu_unmap(base, address, done) != done)
		gpud_gpu_retirement_fail(-EIO);
	if (noted > done)
		lkpi_adreno_maps_drop(domain->maps, address + done, noted - done);
	return error;
}
size_t iommu_unmap(struct iommu_domain *base, unsigned long address, size_t size)
{
	struct adreno_domain *domain = to_domain(base);
	size_t done = 0;
	if (!domain->ops || ((address | size) & (SMALL_PAGE - 1)))
		return 0;
	address = domain_address(domain, address);
	while (done < size) {
		size_t count, step = step_size(address + done, size - done, &count);
		size_t removed = domain->ops->unmap_pages(domain->ops, address + done, step, count, NULL);
		if (!removed)
			break;
		done += removed;
	}
	domain_flush(domain);
	lkpi_adreno_maps_drop(domain->maps, address, done);
	return done;
}
void iommu_flush_iotlb_all(struct iommu_domain *base) { domain_flush(to_domain(base)); }
void iommu_set_fault_handler(struct iommu_domain *base, iommu_fault_handler_t handler, void *argument)
{
	struct adreno_domain *domain = to_domain(base);
	domain->handler_argument = argument;
	domain->handler = handler;
}

int kmem_cache_alloc_bulk(struct kmem_cache *s, gfp_t flags, size_t count, void **objects)
{
	for (size_t i = 0; i < count; i++) {
		objects[i] = kmem_cache_alloc(s, flags);
		if (!objects[i]) {
			kmem_cache_free_bulk(s, i, objects);
			return 0;
		}
	}
	return count;
}
void kmem_cache_free_bulk(struct kmem_cache *s, size_t count, void **objects)
{
	while (count--)
		kmem_cache_free(s, objects[count]);
}
int sscanf(const char *text, const char *format, ...)
{
	va_list arguments;
	int found = 0;
	va_start(arguments, format);
	while (*format) {
		if (*format != '%') {
			if (*format++ != *text++)
				break;
			continue;
		}
		unsigned int width = 0, digits = 0, base;
		u64 value = 0;
		for (format++; isdigit(*format); format++)
			width = width * 10 + *format - '0';
		base = *format == 'u' ? 10 : *format == 'x' ? 16 : 0;
		if (!base)
			break;
		format++;
		for (; (!width || digits < width) && isxdigit(*text); text++, digits++) {
			int digit = hex_to_bin(*text);
			if (digit >= (int)base)
				break;
			value = value * base + digit;
			if (value > U32_MAX)
				break;
		}
		if (!digits || value > U32_MAX)
			break;
		*va_arg(arguments, unsigned int *) = value;
		found++;
	}
	va_end(arguments);
	return found;
}
