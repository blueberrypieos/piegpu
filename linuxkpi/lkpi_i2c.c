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
#include <linux/i2c.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/of.h>

static LIST_HEAD(i2c_adapters);
static DEFINE_MUTEX(i2c_lock);
static int i2c_next_nr;

static void
i2c_adapter_release(struct device *dev)
{
}

int
i2c_add_adapter(struct i2c_adapter *adap)
{
	device_initialize(&adap->dev);
	adap->dev.release = i2c_adapter_release;
	rt_mutex_init(&adap->bus_lock);
	if (adap->timeout == 0)
		adap->timeout = HZ;
	mutex_lock(&i2c_lock);
	adap->nr = i2c_next_nr++;
	list_add_tail(&adap->lkpi_entry, &i2c_adapters);
	mutex_unlock(&i2c_lock);
	if (adap->dev.kobj.name == NULL)
		dev_set_name(&adap->dev, "i2c-%d", adap->nr);
	return 0;
}

void
i2c_del_adapter(struct i2c_adapter *adap)
{
	mutex_lock(&i2c_lock);
	list_del(&adap->lkpi_entry);
	mutex_unlock(&i2c_lock);
	if (kref_read(&adap->dev.kobj.kref) > 1)
		pr_warn("%s removed while in use\n", adap->name);
	put_device(&adap->dev);
}

struct i2c_adapter *
i2c_get_adapter(int nr)
{
	struct i2c_adapter *adap, *found = NULL;
	mutex_lock(&i2c_lock);
	list_for_each_entry(adap, &i2c_adapters, lkpi_entry)
		if (adap->nr == nr) {
			found = adap;
			get_device(&adap->dev);
			break;
		}
	mutex_unlock(&i2c_lock);
	return found;
}

void
i2c_put_adapter(struct i2c_adapter *adap)
{
	if (adap)
		put_device(&adap->dev);
}

struct i2c_adapter *
of_find_i2c_adapter_by_node(struct device_node *node)
{
	struct i2c_adapter *adap, *found = NULL;
	mutex_lock(&i2c_lock);
	list_for_each_entry(adap, &i2c_adapters, lkpi_entry)
		if (adap->dev.of_node == node) {
			found = adap;
			get_device(&adap->dev);
			break;
		}
	mutex_unlock(&i2c_lock);
	return found;
}

struct i2c_adapter *
of_get_i2c_adapter_by_node(struct device_node *node)
{
	return of_find_i2c_adapter_by_node(node);
}
