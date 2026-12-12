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

#include <linux/device.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/reset.h>
#include <linux/reset-controller.h>
#include <linux/slab.h>

struct reset_control {
	struct reset_controller_dev *rcdev;
	unsigned int id;
};

static LIST_HEAD(reset_controllers);
static DEFINE_MUTEX(reset_lock);

int
reset_controller_register(struct reset_controller_dev *rcdev)
{
	INIT_LIST_HEAD(&rcdev->reset_control_head);
	if (rcdev->of_node && !rcdev->of_xlate && !rcdev->of_reset_n_cells)
		rcdev->of_reset_n_cells = 1;
	mutex_lock(&reset_lock);
	list_add_tail(&rcdev->list, &reset_controllers);
	mutex_unlock(&reset_lock);
	return 0;
}

void
reset_controller_unregister(struct reset_controller_dev *rcdev)
{
	mutex_lock(&reset_lock);
	list_del(&rcdev->list);
	mutex_unlock(&reset_lock);
}

static void
devm_reset_controller_release(struct device *dev, void *res)
{
	reset_controller_unregister(*(struct reset_controller_dev **)res);
}

int
devm_reset_controller_register(struct device *dev, struct reset_controller_dev *rcdev)
{
	struct reset_controller_dev **ptr = devres_alloc(devm_reset_controller_release, sizeof(*ptr), GFP_KERNEL);
	if (ptr == NULL)
		return -ENOMEM;
	int ret = reset_controller_register(rcdev);
	if (ret) {
		devres_free(ptr);
		return ret;
	}
	*ptr = rcdev;
	devres_add(dev, ptr);
	return 0;
}

static struct reset_control *
of_reset_get(struct device_node *node, const char *id, bool optional)
{
	int index = 0;
	if (id) {
		index = of_property_match_string(node, "reset-names", id);
		if (index < 0)
			return optional ? NULL : ERR_PTR(-ENOENT);
	}
	struct of_phandle_args args;
	int parsed=of_parse_phandle_with_args(node, "resets", "#reset-cells", index, &args);
	if (parsed) {
        if (!optional) {
            int bytes=0;
            u32 encoded=0;
            of_get_property(node,"resets",&bytes);
            int read=of_property_read_u32_index(node,"resets",0,&encoded);
            pr_err("reset lookup consumer=%s name=%s index=%d property_bytes=%d encoded_phandle=%#x read_result=%d parse_result=%d expected=0\n",
                    node->full_name,id?id:"default",index,bytes,encoded,read,parsed);
        }
		return optional ? NULL : ERR_PTR(parsed);
    }
	struct reset_controller_dev *rcdev, *found = NULL;
	mutex_lock(&reset_lock);
	list_for_each_entry(rcdev, &reset_controllers, list)
		if (rcdev->of_node == args.np) {
			found = rcdev;
			break;
		}
	mutex_unlock(&reset_lock);
	if (found == NULL) {
        char path[1024];
        int named=of_node_full_path(args.np,path,sizeof(path));
        pr_err("reset provider=%s phandle=%#x available=%u cells=%d line=%u registered=0 expected=1 result=%d\n",
                named?args.np->full_name:path,args.np->phandle,of_device_is_available(args.np),args.args_count,
                args.args_count?args.args[0]:0,-EPROBE_DEFER);
		return ERR_PTR(-EPROBE_DEFER);
    }
	int line;
	if (found->of_xlate) {
		line = found->of_xlate(found, &args);
	} else {
		line = args.args_count ? (int)args.args[0] : 0;
		if ((unsigned int)line >= found->nr_resets)
			line = -EINVAL;
	}
	if (line < 0) {
        pr_err("reset provider=%s line=%u nr_resets=%u result=%d expected line<nr_resets\n",
                args.np->full_name,args.args_count?args.args[0]:0,found->nr_resets,line);
		return ERR_PTR(line);
    }
	struct reset_control *rstc = kzalloc(sizeof(*rstc), GFP_KERNEL);
	if (rstc == NULL)
		return ERR_PTR(-ENOMEM);
	rstc->rcdev = found;
	rstc->id = line;
	return rstc;
}

struct reset_control *
of_reset_control_get(struct device_node *node, const char *id)
{
	return of_reset_get(node, id, false);
}

struct reset_control *
__reset_control_get(struct device *dev, const char *id, bool optional)
{
	if (dev->of_node == NULL)
		return optional ? NULL : ERR_PTR(-ENOENT);
	return of_reset_get(dev->of_node, id, optional);
}

void
reset_control_put(struct reset_control *rstc)
{
	if (!IS_ERR_OR_NULL(rstc))
		kfree(rstc);
}

static void
devm_reset_control_release(struct device *dev, void *res)
{
	reset_control_put(*(struct reset_control **)res);
}

struct reset_control *
__devm_reset_control_get(struct device *dev, const char *id, bool optional)
{
	struct reset_control **ptr = devres_alloc(devm_reset_control_release, sizeof(*ptr), GFP_KERNEL);
	if (ptr == NULL)
		return ERR_PTR(-ENOMEM);
	struct reset_control *rstc = __reset_control_get(dev, id, optional);
	if (IS_ERR_OR_NULL(rstc)) {
		devres_free(ptr);
		return rstc;
	}
	*ptr = rstc;
	devres_add(dev, ptr);
	return rstc;
}

int
reset_control_reset(struct reset_control *rstc)
{
	if (IS_ERR_OR_NULL(rstc))
		return IS_ERR(rstc) ? -EINVAL : 0;
	if (rstc->rcdev->ops->reset == NULL)
		return -ENOTSUPP;
	return rstc->rcdev->ops->reset(rstc->rcdev, rstc->id);
}

int
reset_control_assert(struct reset_control *rstc)
{
	if (IS_ERR_OR_NULL(rstc))
		return IS_ERR(rstc) ? -EINVAL : 0;
	if (rstc->rcdev->ops->assert == NULL)
		return -ENOTSUPP;
	return rstc->rcdev->ops->assert(rstc->rcdev, rstc->id);
}

int
reset_control_deassert(struct reset_control *rstc)
{
	if (IS_ERR_OR_NULL(rstc))
		return IS_ERR(rstc) ? -EINVAL : 0;
	if (rstc->rcdev->ops->deassert == NULL)
		return -ENOTSUPP;
	return rstc->rcdev->ops->deassert(rstc->rcdev, rstc->id);
}

int
reset_control_status(struct reset_control *rstc)
{
	if (IS_ERR_OR_NULL(rstc))
		return -EINVAL;
	if (rstc->rcdev->ops->status == NULL)
		return -ENOTSUPP;
	return rstc->rcdev->ops->status(rstc->rcdev, rstc->id);
}
