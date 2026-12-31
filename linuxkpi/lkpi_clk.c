/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include "gpud.h"
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/printk.h>
#include <linux/slab.h>
#include <soc/bcm2835/raspberrypi-firmware.h>
#include "gpud_trace.h"
#include <lkpi/darwin.h>

enum clk_kind {
	CLK_KIND_HW,
	CLK_KIND_FIRMWARE,
	CLK_KIND_FIXED,
	CLK_KIND_GPU,
};

struct clk_core {
	struct list_head node;
	const char *name;
	enum clk_kind kind;
	const struct clk_ops *ops;
	struct clk_hw *hw;
	struct clk_core *parent;
	unsigned long flags;
	struct device_node *np;
	u32 index;
	unsigned long fixed_rate;
	unsigned long floor_rate;
	unsigned int prepare_count;
	unsigned int enable_count;
	unsigned long req_rate;
	unsigned long saved_rate;
	struct list_head clks;
};

struct clk {
	struct clk_core *core;
	struct list_head node;
	const char *con_id;
	unsigned long min_rate;
	unsigned long max_rate;
};

struct clk_provider {
	struct list_head node;
	struct device_node *np;
	struct clk_hw *(*get)(struct of_phandle_args *clkspec, void *data);
	void *data;
};

static DEFINE_MUTEX(clk_lock);
static LIST_HEAD(clk_cores);
static unsigned long v3d_request;
static bool v3d_restore_logged;
static LIST_HEAD(clk_providers);

static int
clk_fw_call(u32 tag, u32 id, u32 *rate)
{
	__le32 msg[3] = { cpu_to_le32(id), cpu_to_le32(*rate), 0 };
	size_t len = tag == RPI_FIRMWARE_SET_CLOCK_RATE ? 12 : 8;
	gpud_phase("clock.firmware.begin", id, tag);
	u64 began = lkpi_darwin_uptime_ns();
	int ret = rpi_firmware_property(NULL, tag, msg, len);
	struct lkpi_darwin_profile *profile = lkpi_darwin_profile();
	if (profile) {
		profile->firmware_calls++;
		profile->firmware_ns += lkpi_darwin_uptime_ns() - began;
	}
	gpud_phase("clock.firmware.end", id, ret);
	if (ret)
		return ret;
	*rate = le32_to_cpu(msg[1]);
	return 0;
}

static unsigned long
clk_fw_get_rate(u32 id)
{
	u32 rate = 0;
	if (clk_fw_call(RPI_FIRMWARE_GET_CLOCK_RATE, id, &rate))
		return 0;
	return rate;
}

static int
clk_fw_set_rate(u32 id, unsigned long rate)
{
	u32 r = (u32)min_t(unsigned long, rate, U32_MAX);
	return clk_fw_call(RPI_FIRMWARE_SET_CLOCK_RATE, id, &r);
}

static int
clk_fw_set_state(u32 id, bool on)
{
	u32 state = on ? BIT(0) : 0;
	return clk_fw_call(RPI_FIRMWARE_SET_CLOCK_STATE, id, &state);
}

static unsigned long
clk_fw_max_rate(u32 id)
{
	u32 rate = 0;
	if (clk_fw_call(RPI_FIRMWARE_GET_MAX_CLOCK_RATE, id, &rate))
		return 0;
	return rate;
}

unsigned int
rpi_firmware_clk_get_max_rate(struct rpi_firmware *fw, unsigned int id)
{
	unsigned long rate = clk_fw_max_rate(id);
	return rate ? (unsigned int)rate : UINT_MAX;
}

static unsigned long
clk_core_rate(struct clk_core *core)
{
	if (core == NULL)
		return 0;
	unsigned long parent_rate = clk_core_rate(core->parent);
	switch (core->kind) {
	case CLK_KIND_GPU:
	case CLK_KIND_FIXED:
		return core->fixed_rate;
	case CLK_KIND_FIRMWARE:
		return clk_fw_get_rate(core->index);
	case CLK_KIND_HW:
	default:
		if (core->ops && core->ops->recalc_rate)
			return core->ops->recalc_rate(core->hw, parent_rate);
		return parent_rate;
	}
}

static void
clk_core_range(struct clk_core *core, unsigned long *min, unsigned long *max)
{
	struct clk *clk;
	*min = core->floor_rate;
	*max = ULONG_MAX;
	list_for_each_entry(clk, &core->clks, node) {
		*min = max(*min, clk->min_rate);
		*max = min(*max, clk->max_rate);
	}
}

static int
clk_core_set_rate(struct clk_core *core, unsigned long rate)
{
	if (core == NULL)
		return 0;
	switch (core->kind) {
	case CLK_KIND_GPU:
		return rate == core->fixed_rate ? 0 : -EINVAL;
	case CLK_KIND_FIXED:
		return 0;
	case CLK_KIND_FIRMWARE:
		return clk_fw_set_rate(core->index, rate);
	case CLK_KIND_HW:
	default:
		break;
	}
	unsigned long parent_rate = clk_core_rate(core->parent);
	if (core->ops && core->ops->set_rate) {
		if (core->ops->determine_rate) {
			struct clk_rate_request req = {
				.core = core,
				.rate = rate,
				.min_rate = 0,
				.max_rate = ULONG_MAX,
				.best_parent_rate = parent_rate,
			};
			int ret = core->ops->determine_rate(core->hw, &req);
			if (ret)
				return ret;
			rate = req.rate;
		} else if (core->ops->round_rate) {
			long r = core->ops->round_rate(core->hw, rate, &parent_rate);
			if (r < 0)
				return (int)r;
			rate = r;
		}
		return core->ops->set_rate(core->hw, rate, parent_rate);
	}
	if (core->flags & CLK_SET_RATE_PARENT)
		return clk_core_set_rate(core->parent, rate);
	return 0;
}

static int
clk_core_apply(struct clk_core *core)
{
    if (core->kind == CLK_KIND_GPU) {
        unsigned long min, max;
        clk_core_range(core, &min, &max);
        return core->fixed_rate < min || core->fixed_rate > max ||
            (core->req_rate && core->req_rate != core->fixed_rate) ? -EINVAL : 0;
    }
    if (gpud_preserve_scanout()) return 0;
	unsigned long min, max;
	clk_core_range(core, &min, &max);
	if (min > max)
		return -EINVAL;
	unsigned long cur = clk_core_rate(core);
	unsigned long want = core->req_rate ? core->req_rate : cur;
	want = clamp(want, min, max);
	if (want == cur)
		return 0;
	return clk_core_set_rate(core, want);
}

static struct clk_core *
clk_core_alloc(const char *name, enum clk_kind kind)
{
	struct clk_core *core = kzalloc(sizeof(*core), GFP_KERNEL);
	if (core == NULL)
		return NULL;
	core->name = kstrdup(name ? name : "clk", GFP_KERNEL);
	core->kind = kind;
	INIT_LIST_HEAD(&core->clks);
	list_add_tail(&core->node, &clk_cores);
	return core;
}

static struct clk_core *clk_core_from_spec(struct of_phandle_args *spec);

static struct clk_core *
clk_hw_find_parent(struct device *dev, struct device_node *np, const struct clk_init_data *init)
{
	if (init->num_parents == 0)
		return NULL;
	if (init->parent_hws && init->parent_hws[0])
		return init->parent_hws[0]->core;
	if (init->parent_data) {
		const struct clk_parent_data *pd = &init->parent_data[0];
		if (pd->hw)
			return pd->hw->core;
		struct device_node *node = np ? np : dev ? dev->of_node : NULL;
		int index = pd->index;
		if (pd->fw_name && node)
			index = of_property_match_string(node, "clock-names", pd->fw_name);
		struct of_phandle_args spec;
		if (node && index >= 0 &&
		    of_parse_phandle_with_args(node, "clocks", "#clock-cells", index, &spec) == 0)
			return clk_core_from_spec(&spec);
	}
	if (init->parent_names && init->parent_names[0]) {
		struct clk_core *core;
		list_for_each_entry(core, &clk_cores, node)
			if (!strcmp(core->name, init->parent_names[0]))
				return core;
	}
	return NULL;
}

static int
__clk_hw_register(struct device *dev, struct device_node *np, struct clk_hw *hw)
{
	const struct clk_init_data *init = hw->init;
	if (init == NULL || init->ops == NULL)
		return -EINVAL;
	mutex_lock(&clk_lock);
	struct clk_core *core = clk_core_alloc(init->name, CLK_KIND_HW);
	if (core == NULL) {
		mutex_unlock(&clk_lock);
		return -ENOMEM;
	}
	core->ops = init->ops;
	core->hw = hw;
	core->flags = init->flags;
	core->parent = clk_hw_find_parent(dev, np, init);
	hw->core = core;
	mutex_unlock(&clk_lock);
	return 0;
}

int
clk_hw_register(struct device *dev, struct clk_hw *hw)
{
	return __clk_hw_register(dev, NULL, hw);
}

int
of_clk_hw_register(struct device_node *node, struct clk_hw *hw)
{
	return __clk_hw_register(NULL, node, hw);
}

static void
clk_core_free_locked(struct clk_core *core)
{
	struct clk_core *c;
	list_for_each_entry(c, &clk_cores, node)
		if (c->parent == core)
			c->parent = NULL;
	if (!list_empty(&core->clks))
		pr_warn("clk: %s unregistered with consumers\n", core->name);
	struct clk *clk, *n;
	list_for_each_entry_safe(clk, n, &core->clks, node) {
		list_del_init(&clk->node);
		clk->core = NULL;
	}
	list_del(&core->node);
	kfree(core->name);
	kfree(core);
}

void
clk_hw_unregister(struct clk_hw *hw)
{
	if (hw == NULL || hw->core == NULL)
		return;
	mutex_lock(&clk_lock);
	clk_core_free_locked(hw->core);
	hw->core = NULL;
	mutex_unlock(&clk_lock);
}

static void
devm_clk_hw_release(struct device *dev, void *res)
{
	clk_hw_unregister(*(struct clk_hw **)res);
}

int
devm_clk_hw_register(struct device *dev, struct clk_hw *hw)
{
	struct clk_hw **ptr = devres_alloc(devm_clk_hw_release, sizeof(*ptr), GFP_KERNEL);
	if (ptr == NULL)
		return -ENOMEM;
	int ret = clk_hw_register(dev, hw);
	if (ret) {
		devres_free(ptr);
		return ret;
	}
	*ptr = hw;
	devres_add(dev, ptr);
	return 0;
}

const char *
clk_hw_get_name(const struct clk_hw *hw)
{
	return hw->core ? hw->core->name : NULL;
}

unsigned long
clk_hw_get_rate(const struct clk_hw *hw)
{
	mutex_lock(&clk_lock);
	unsigned long rate = clk_core_rate(hw->core);
	mutex_unlock(&clk_lock);
	return rate;
}

struct clk_hw *
clk_hw_get_parent(const struct clk_hw *hw)
{
	return hw->core && hw->core->parent ? hw->core->parent->hw : NULL;
}

struct clk_hw *
__clk_get_hw(struct clk *clk)
{
	return clk && clk->core ? clk->core->hw : NULL;
}

int
of_clk_add_hw_provider(struct device_node *np,
    struct clk_hw *(*get)(struct of_phandle_args *clkspec, void *data), void *data)
{
	struct clk_provider *p = kzalloc(sizeof(*p), GFP_KERNEL);
	if (p == NULL)
		return -ENOMEM;
	p->np = np;
	p->get = get;
	p->data = data;
	mutex_lock(&clk_lock);
	list_add_tail(&p->node, &clk_providers);
	mutex_unlock(&clk_lock);
	return 0;
}

void
of_clk_del_provider(struct device_node *np)
{
	struct clk_provider *p, *n;
	mutex_lock(&clk_lock);
	list_for_each_entry_safe(p, n, &clk_providers, node)
		if (p->np == np) {
			list_del(&p->node);
			kfree(p);
		}
	mutex_unlock(&clk_lock);
}

static void
devm_of_clk_release(struct device *dev, void *res)
{
	of_clk_del_provider(*(struct device_node **)res);
}

int
devm_of_clk_add_hw_provider(struct device *dev,
    struct clk_hw *(*get)(struct of_phandle_args *clkspec, void *data), void *data)
{
	struct device_node **ptr = devres_alloc(devm_of_clk_release, sizeof(*ptr), GFP_KERNEL);
	if (ptr == NULL)
		return -ENOMEM;
	int ret = of_clk_add_hw_provider(dev->of_node, get, data);
	if (ret) {
		devres_free(ptr);
		return ret;
	}
	*ptr = dev->of_node;
	devres_add(dev, ptr);
	return 0;
}

struct clk_hw *
of_clk_hw_onecell_get(struct of_phandle_args *clkspec, void *data)
{
	struct clk_hw_onecell_data *hw_data = data;
	unsigned int idx = clkspec->args_count ? clkspec->args[0] : 0;
	if (idx >= hw_data->num)
		return ERR_PTR(-EINVAL);
	return hw_data->hws[idx];
}

struct clk_hw *
of_clk_hw_simple_get(struct of_phandle_args *clkspec, void *data)
{
	return data;
}

static struct clk_core *
clk_core_from_spec(struct of_phandle_args *spec)
{
	struct clk_provider *p;
	list_for_each_entry(p, &clk_providers, node) {
		if (p->np != spec->np)
			continue;
		struct clk_hw *hw = p->get(spec, p->data);
		if (IS_ERR_OR_NULL(hw) || hw->core == NULL)
			return ERR_PTR(-EINVAL);
		return hw->core;
	}
	enum clk_kind kind;
	if (of_device_is_compatible(spec->np, "raspberrypi,firmware-clocks"))
		kind = CLK_KIND_FIRMWARE;
	else if (of_device_is_compatible(spec->np, "fixed-clock"))
		kind = CLK_KIND_FIXED;
	else
		return ERR_PTR(-EPROBE_DEFER);
	u32 index = spec->args_count ? spec->args[0] : 0;
	struct clk_core *core;
	list_for_each_entry(core, &clk_cores, node)
		if (core->kind == kind && core->np == spec->np && core->index == index)
			return core;
	char name[48];
	const char *out = NULL;
	if (kind == CLK_KIND_FIXED)
		of_property_read_string(spec->np, "clock-output-names", &out);
	if (out)
		snprintf(name, sizeof(name), "%s", out);
	else
		snprintf(name, sizeof(name), "%s-%u", kind == CLK_KIND_FIRMWARE ? "fw-clk" : spec->np->name,
		    index);
	core = clk_core_alloc(name, kind);
	if (core == NULL)
		return ERR_PTR(-ENOMEM);
	core->np = spec->np;
	core->index = index;
	if (kind == CLK_KIND_FIXED) {
		u32 rate = 0;
		of_property_read_u32(spec->np, "clock-frequency", &rate);
		core->fixed_rate = rate;
	}

	if (kind == CLK_KIND_FIRMWARE && index == RPI_FIRMWARE_M2MC_CLK_ID) {
		core->floor_rate = 120000000;
		if (clk_fw_get_rate(index) < core->floor_rate)
			clk_fw_set_rate(index, core->floor_rate);
	}
	return core;
}

static struct clk *
clk_create(struct clk_core *core, const char *con_id)
{
	struct clk *clk = kzalloc(sizeof(*clk), GFP_KERNEL);
	if (clk == NULL)
		return ERR_PTR(-ENOMEM);
	clk->core = core;
	clk->con_id = con_id;
	clk->max_rate = ULONG_MAX;
	list_add_tail(&clk->node, &core->clks);
	return clk;
}

static struct clk_core *
clk_gpu_core(struct device_node *np)
{
	struct clk_core *core;
	list_for_each_entry(core, &clk_cores, node)
		if (core->kind == CLK_KIND_GPU && core->np == np)
			return core;
	lkpi_u64 rate = 0;
	int error = lkpi_darwin_mali_clock(&rate);
	if (error) return ERR_PTR(error);
	if (!rate || (lkpi_u64)(unsigned long)rate != rate) return ERR_PTR(-ERANGE);
	core = clk_core_alloc("managed-gpu", CLK_KIND_GPU);
	if (!core) return ERR_PTR(-ENOMEM);
	core->np = np;
	core->fixed_rate = rate;
	return core;
}

static struct clk *
of_clk_get_locked(struct device_node *np, int index, const char *con_id)
{
	struct of_phandle_args spec;
	if (np == NULL || index < 0)
		return ERR_PTR(-ENOENT);
	if (of_parse_phandle_with_args(np, "clocks", "#clock-cells", index, &spec))
		return ERR_PTR(-ENOENT);
	struct clk_core *core;
	if (of_device_is_compatible(np, "arm,mali-bifrost") ||
	    of_device_is_compatible(np, "arm,mali-valhall-jm") ||
	    of_device_is_compatible(np, "allwinner,sun50i-h616-mali")) {
		const char *name = NULL;
		if (index && (of_property_read_string_index(np, "clock-names", index, &name) ||
		    (strcmp(name, "core") && strcmp(name, "bus")))) {
			of_node_put(spec.np);
			return ERR_PTR(-ENOENT);
		}
		core = clk_gpu_core(np);
	} else {
		core = clk_core_from_spec(&spec);
	}
	of_node_put(spec.np);
	if (IS_ERR(core))
		return ERR_CAST(core);
	return clk_create(core, con_id);
}

struct clk *
of_clk_get(struct device_node *np, int index)
{
	mutex_lock(&clk_lock);
	struct clk *clk = of_clk_get_locked(np, index, NULL);
	mutex_unlock(&clk_lock);
	return clk;
}

struct clk *
of_clk_get_by_name(struct device_node *np, const char *name)
{
	int index = name ? of_property_match_string(np, "clock-names", name) : 0;
	if (index < 0)
		return ERR_PTR(-ENOENT);
	mutex_lock(&clk_lock);
	struct clk *clk = of_clk_get_locked(np, index, name);
	mutex_unlock(&clk_lock);
	return clk;
}

struct clk *
clk_get(struct device *dev, const char *id)
{
	if (dev == NULL || dev->of_node == NULL)
		return ERR_PTR(-ENOENT);
	return of_clk_get_by_name(dev->of_node, id);
}

struct clk *
clk_get_optional(struct device *dev, const char *id)
{
	struct clk *clk = clk_get(dev, id);
	return clk == ERR_PTR(-ENOENT) ? NULL : clk;
}

void
clk_put(struct clk *clk)
{
	if (IS_ERR_OR_NULL(clk))
		return;
	mutex_lock(&clk_lock);
	if (clk->core) {
		list_del(&clk->node);
		clk_core_apply(clk->core);
	}
	mutex_unlock(&clk_lock);
	kfree(clk);
}

static void
devm_clk_release(struct device *dev, void *res)
{
	clk_put(*(struct clk **)res);
}

static struct clk *
devm_clk_wrap(struct device *dev, struct clk *clk)
{
	if (IS_ERR_OR_NULL(clk))
		return clk;
	struct clk **ptr = devres_alloc(devm_clk_release, sizeof(*ptr), GFP_KERNEL);
	if (ptr == NULL) {
		clk_put(clk);
		return ERR_PTR(-ENOMEM);
	}
	*ptr = clk;
	devres_add(dev, ptr);
	return clk;
}

struct clk *
devm_clk_get(struct device *dev, const char *id)
{
	return devm_clk_wrap(dev, clk_get(dev, id));
}

struct clk *
devm_clk_get_optional(struct device *dev, const char *id)
{
	return devm_clk_wrap(dev, clk_get_optional(dev, id));
}

static void
devm_clk_disable_release(struct device *dev, void *res)
{
	struct clk *clk = *(struct clk **)res;
	clk_disable_unprepare(clk);
	clk_put(clk);
}

static void
devm_clk_unprepare_release(struct device *dev, void *res)
{
	struct clk *clk = *(struct clk **)res;
	clk_unprepare(clk);
	clk_put(clk);
}

struct clk *
devm_clk_get_enabled(struct device *dev, const char *id)
{
	struct clk *clk = clk_get(dev, id);
	if (IS_ERR(clk))
		return clk;
	int ret = clk_prepare_enable(clk);
	if (ret) {
		clk_put(clk);
		return ERR_PTR(ret);
	}
	struct clk **ptr = devres_alloc(devm_clk_disable_release, sizeof(*ptr), GFP_KERNEL);
	if (ptr == NULL) {
		clk_disable_unprepare(clk);
		clk_put(clk);
		return ERR_PTR(-ENOMEM);
	}
	*ptr = clk;
	devres_add(dev, ptr);
	return clk;
}

struct clk *
devm_clk_get_prepared(struct device *dev, const char *id)
{
	struct clk *clk = clk_get(dev, id);
	if (IS_ERR(clk))
		return clk;
	int ret = clk_prepare(clk);
	if (ret) {
		clk_put(clk);
		return ERR_PTR(ret);
	}
	struct clk **ptr = devres_alloc(devm_clk_unprepare_release, sizeof(*ptr), GFP_KERNEL);
	if (ptr == NULL) {
		clk_unprepare(clk);
		clk_put(clk);
		return ERR_PTR(-ENOMEM);
	}
	*ptr = clk;
	devres_add(dev, ptr);
	return clk;
}

static int
devm_clk_match(struct device *dev, void *res, void *data)
{
	return *(struct clk **)res == data;
}

void
devm_clk_put(struct device *dev, struct clk *clk)
{
	devres_release(dev, devm_clk_release, devm_clk_match, clk);
}

static int
clk_v3d_apply(struct clk_core *core)
{
	unsigned long rate = clk_fw_get_rate(core->index);
	unsigned long target = v3d_request;
	if (target == 0 && lkpi_darwin_boot_arg("piedrm_v3d_maxclk", 1) != 0) {
		unsigned long max = clk_fw_max_rate(core->index);
		if (core->saved_rate == 0)
			core->saved_rate = rate;
		target = max > core->saved_rate ? max : core->saved_rate;
	} else if (target == 0)
		target = core->saved_rate;
	else if (core->saved_rate == 0)
		core->saved_rate = rate;
	int ret = target != 0 && target != rate ? clk_fw_set_rate(core->index, target) : 0;
	pr_info("clk: V3D's clock at %lu MHz (it was at %lu MHz)\n",
	    clk_fw_get_rate(core->index) / 1000000, rate / 1000000);
	return ret;
}

int
lkpi_clk_v3d_request(unsigned long rate)
{
	struct clk_core *core;
	int ret = 0;
	mutex_lock(&clk_lock);
	unsigned long previous = v3d_request;
	v3d_request = rate;
	list_for_each_entry(core, &clk_cores, node)
		if (core->kind == CLK_KIND_FIRMWARE && core->index == RPI_FIRMWARE_V3D_CLK_ID &&
		    core->prepare_count > 0 && ret == 0)
			ret = clk_v3d_apply(core);
	if (ret)
		v3d_request = previous;
	mutex_unlock(&clk_lock);
	return ret;
}

static int
clk_core_prepare(struct clk_core *core)
{
	if (core == NULL)
		return 0;
	if (core->prepare_count++ > 0)
		return 0;
	int ret = clk_core_prepare(core->parent);
	if (ret == 0 && core->kind == CLK_KIND_FIRMWARE)
		ret = clk_fw_set_state(core->index, true);
	if (ret == 0 && core->kind == CLK_KIND_FIRMWARE && core->index == RPI_FIRMWARE_V3D_CLK_ID)
		if (clk_v3d_apply(core) && !v3d_restore_logged) {
			pr_err("clk: V3D clock restore failed; using firmware rate\n");
			v3d_restore_logged = true;
		}
	if (ret == 0 && core->ops && core->ops->prepare)
		ret = core->ops->prepare(core->hw);
	if (ret)
		core->prepare_count--;
	return ret;
}

static void
clk_core_unprepare(struct clk_core *core)
{
	if (core == NULL || core->prepare_count == 0)
		return;
	if (--core->prepare_count > 0)
		return;
    if (gpud_preserve_scanout()) { clk_core_unprepare(core->parent); return; }
	if (core->ops && core->ops->unprepare)
		core->ops->unprepare(core->hw);

	if (core->kind == CLK_KIND_FIRMWARE && core->index == RPI_FIRMWARE_M2MC_CLK_ID)
		clk_fw_set_state(core->index, false);
	if (core->kind == CLK_KIND_FIRMWARE && core->index == RPI_FIRMWARE_V3D_CLK_ID &&
	    core->saved_rate != 0) {
		clk_fw_set_rate(core->index, core->saved_rate);
		core->saved_rate = 0;
	}
	clk_core_unprepare(core->parent);
}

static int
clk_core_enable(struct clk_core *core)
{
	if (core == NULL)
		return 0;
	if (core->enable_count++ > 0)
		return 0;
	int ret = clk_core_enable(core->parent);
	if (ret == 0 && core->ops && core->ops->enable)
		ret = core->ops->enable(core->hw);
	if (ret)
		core->enable_count--;
	return ret;
}

static void
clk_core_disable(struct clk_core *core)
{
	if (core == NULL || core->enable_count == 0)
		return;
	if (--core->enable_count > 0)
		return;
    if (gpud_preserve_scanout()) { clk_core_disable(core->parent); return; }
	if (core->ops && core->ops->disable)
		core->ops->disable(core->hw);
	clk_core_disable(core->parent);
}

int
clk_prepare(struct clk *clk)
{
	if (IS_ERR_OR_NULL(clk))
		return 0;
	mutex_lock(&clk_lock);
	int ret = clk_core_prepare(clk->core);
	mutex_unlock(&clk_lock);
	return ret;
}

void
clk_unprepare(struct clk *clk)
{
	if (IS_ERR_OR_NULL(clk))
		return;
	mutex_lock(&clk_lock);
	clk_core_unprepare(clk->core);
	mutex_unlock(&clk_lock);
}

int
clk_enable(struct clk *clk)
{
	if (IS_ERR_OR_NULL(clk))
		return 0;
	mutex_lock(&clk_lock);
	int ret = clk_core_enable(clk->core);
	mutex_unlock(&clk_lock);
	return ret;
}

void
clk_disable(struct clk *clk)
{
	if (IS_ERR_OR_NULL(clk))
		return;
	mutex_lock(&clk_lock);
	clk_core_disable(clk->core);
	mutex_unlock(&clk_lock);
}

bool
__clk_is_enabled(struct clk *clk)
{
	return !IS_ERR_OR_NULL(clk) && clk->core && clk->core->enable_count > 0;
}

unsigned long
clk_get_rate(struct clk *clk)
{
	if (IS_ERR_OR_NULL(clk))
		return 0;
	mutex_lock(&clk_lock);
	unsigned long rate = clk_core_rate(clk->core);
	mutex_unlock(&clk_lock);
	return rate;
}

int
clk_set_rate(struct clk *clk, unsigned long rate)
{
	if (IS_ERR_OR_NULL(clk) || clk->core == NULL)
		return 0;
	mutex_lock(&clk_lock);
	if (clk->core->kind == CLK_KIND_GPU && rate != clk->core->fixed_rate) {
		mutex_unlock(&clk_lock);
		return -EINVAL;
	}
	clk->core->req_rate = rate;
	int ret = clk_core_apply(clk->core);
	mutex_unlock(&clk_lock);
	return ret;
}

long
clk_round_rate(struct clk *clk, unsigned long rate)
{
	if (IS_ERR_OR_NULL(clk) || clk->core == NULL)
		return 0;
	struct clk_core *core = clk->core;
	long r = rate;
	mutex_lock(&clk_lock);
	if (core->kind == CLK_KIND_FIXED || core->kind == CLK_KIND_GPU) {
		r = core->fixed_rate;
	} else if (core->kind == CLK_KIND_HW && core->ops && core->ops->round_rate) {
		unsigned long parent_rate = clk_core_rate(core->parent);
		r = core->ops->round_rate(core->hw, rate, &parent_rate);
	} else if (core->kind == CLK_KIND_HW && !(core->ops && core->ops->set_rate) &&
	    !(core->flags & CLK_SET_RATE_PARENT)) {
		r = clk_core_rate(core);
	}
	mutex_unlock(&clk_lock);
	return r;
}

int
clk_set_rate_range(struct clk *clk, unsigned long min, unsigned long max)
{
	if (IS_ERR_OR_NULL(clk) || clk->core == NULL)
		return 0;
	if (min > max)
		return -EINVAL;
	mutex_lock(&clk_lock);
	unsigned long omin = clk->min_rate, omax = clk->max_rate;
	clk->min_rate = min;
	clk->max_rate = max;
	int ret = clk_core_apply(clk->core);
	if (ret) {
		clk->min_rate = omin;
		clk->max_rate = omax;
	}
	mutex_unlock(&clk_lock);
	return ret;
}

int
clk_set_min_rate(struct clk *clk, unsigned long rate)
{
	if (IS_ERR_OR_NULL(clk))
		return 0;
	return clk_set_rate_range(clk, rate, clk->max_rate);
}

int
clk_set_max_rate(struct clk *clk, unsigned long rate)
{
	if (IS_ERR_OR_NULL(clk))
		return 0;
	return clk_set_rate_range(clk, clk->min_rate, rate);
}

struct clk *
clk_get_parent(struct clk *clk)
{
	return NULL;
}

static int
clk_gate_endisable(struct clk_hw *hw, int enable)
{
	struct clk_gate *gate = to_clk_gate(hw);
	int set = (gate->flags & CLK_GATE_SET_TO_DISABLE) ? !enable : enable;
	unsigned long flags = 0;
	if (gate->lock)
		spin_lock_irqsave(gate->lock, flags);
	u32 reg;
	if (gate->flags & CLK_GATE_HIWORD_MASK) {
		reg = BIT(gate->bit_idx + 16);
		if (set)
			reg |= BIT(gate->bit_idx);
	} else {
		reg = readl(gate->reg);
		if (set)
			reg |= BIT(gate->bit_idx);
		else
			reg &= ~BIT(gate->bit_idx);
	}
	writel(reg, gate->reg);
	if (gate->lock)
		spin_unlock_irqrestore(gate->lock, flags);
	return 0;
}

static int
clk_gate_enable(struct clk_hw *hw)
{
	return clk_gate_endisable(hw, 1);
}

static void
clk_gate_disable(struct clk_hw *hw)
{
	clk_gate_endisable(hw, 0);
}

static int
clk_gate_is_enabled(struct clk_hw *hw)
{
	struct clk_gate *gate = to_clk_gate(hw);
	u32 reg = readl(gate->reg) & BIT(gate->bit_idx);
	if (gate->flags & CLK_GATE_SET_TO_DISABLE)
		reg ^= BIT(gate->bit_idx);
	return reg ? 1 : 0;
}

const struct clk_ops clk_gate_ops = {
	.enable = clk_gate_enable,
	.disable = clk_gate_disable,
	.is_enabled = clk_gate_is_enabled,
};

struct clk_hw *
__clk_hw_register_gate(struct device *dev, struct device_node *np, const char *name,
    const char *parent_name, const struct clk_hw *parent_hw, const struct clk_parent_data *parent_data,
    unsigned long flags, void __iomem *reg, u8 bit_idx, u8 clk_gate_flags, spinlock_t *lock)
{
	struct clk_gate *gate = kzalloc(sizeof(*gate), GFP_KERNEL);
	if (gate == NULL)
		return ERR_PTR(-ENOMEM);
	struct clk_init_data init = {
		.name = name,
		.ops = &clk_gate_ops,
		.flags = flags,
		.parent_names = parent_name ? &parent_name : NULL,
		.parent_hws = parent_hw ? &parent_hw : NULL,
		.parent_data = parent_data,
		.num_parents = (parent_name || parent_hw || parent_data) ? 1 : 0,
	};
	gate->reg = reg;
	gate->bit_idx = bit_idx;
	gate->flags = clk_gate_flags;
	gate->lock = lock;
	gate->hw.init = &init;
	int ret = np ? of_clk_hw_register(np, &gate->hw) : clk_hw_register(dev, &gate->hw);
	gate->hw.init = NULL;
	if (ret) {
		kfree(gate);
		return ERR_PTR(ret);
	}
	return &gate->hw;
}

void
clk_hw_unregister_gate(struct clk_hw *hw)
{
	if (hw == NULL)
		return;
	clk_hw_unregister(hw);
	kfree(to_clk_gate(hw));
}

void lkpi_clk_fini(void);
void
lkpi_clk_fini(void)
{
	mutex_lock(&clk_lock);
	while (!list_empty(&clk_cores))
		clk_core_free_locked(list_first_entry(&clk_cores, struct clk_core, node));
	mutex_unlock(&clk_lock);
}
