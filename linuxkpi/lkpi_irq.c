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
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <lkpi/darwin.h>

#define LKPI_NR_IRQS	128

struct lkpi_irq_desc {
	void *service;
	int source;
	void *handle;
	irq_handler_t handler;
	irq_handler_t thread_fn;
	void *dev_id;
	const char *name;
	int disable_depth;
	bool gpu;
};

static struct lkpi_irq_desc lkpi_irqs[LKPI_NR_IRQS];
static DEFINE_MUTEX(lkpi_irq_lock);

static struct lkpi_irq_desc *
irq_desc(unsigned int irq)
{
	if (irq == 0 || irq > LKPI_NR_IRQS)
		return NULL;
	struct lkpi_irq_desc *d = &lkpi_irqs[irq - 1];
	return d->service ? d : NULL;
}

int
lkpi_irq_for(void *service, int source)
{
	int free = -1;
	mutex_lock(&lkpi_irq_lock);
	for (int i = 0; i < LKPI_NR_IRQS; i++) {
		if (lkpi_irqs[i].service == service && lkpi_irqs[i].source == source) {
			mutex_unlock(&lkpi_irq_lock);
			return i + 1;
		}
		if (lkpi_irqs[i].service == NULL && free < 0)
			free = i;
	}
	if (free < 0) {
		mutex_unlock(&lkpi_irq_lock);
		return -ENOSPC;
	}
	lkpi_irqs[free].service = lkpi_darwin_service(service);
	lkpi_irqs[free].source = source;
	mutex_unlock(&lkpi_irq_lock);
	return free + 1;
}

void
lkpi_irq_fini(void)
{
    for (int i = 0; i < LKPI_NR_IRQS; i++) {
        mutex_lock(&lkpi_irq_lock);
        struct lkpi_irq_desc *d = &lkpi_irqs[i];
        void *handle = d->handle, *service = d->service;
        d->handle = NULL;
        mutex_unlock(&lkpi_irq_lock);
        if (handle) {
            pr_warn("irq %d (%s) still requested at teardown\n", i + 1, d->name);
            lkpi_darwin_irq_detach(handle);
        }
        if (service) lkpi_darwin_service_release(service);
        mutex_lock(&lkpi_irq_lock);
        memset(d, 0, sizeof(*d));
        mutex_unlock(&lkpi_irq_lock);
    }
}

static void
lkpi_irq_run(void *arg)
{
	struct lkpi_irq_desc *d = arg;
	int irq = (int)(d - lkpi_irqs) + 1;
	irqreturn_t ret = d->handler ? d->handler(irq, d->dev_id) : IRQ_WAKE_THREAD;
	if (ret == IRQ_WAKE_THREAD && d->thread_fn)
		d->thread_fn(irq, d->dev_id);
}

int
request_threaded_irq(unsigned int irq, irq_handler_t handler, irq_handler_t thread_fn,
    unsigned long flags, const char *name, void *dev)
{
	struct lkpi_irq_desc *d = irq_desc(irq);
	if (d == NULL)
		return -EINVAL;
	if (handler == NULL && thread_fn == NULL)
		return -EINVAL;
	mutex_lock(&lkpi_irq_lock);
	if (d->handle) {
		mutex_unlock(&lkpi_irq_lock);
		return -EBUSY;
	}
	d->handler = handler;
	d->thread_fn = thread_fn;
	d->dev_id = dev;
	d->name = name;
	d->disable_depth = (flags & IRQF_NO_AUTOEN) ? 1 : 0;
	d->handle = lkpi_darwin_irq_attach(d->service, d->source, lkpi_irq_run, d, name);
	if (d->handle == NULL) {
		mutex_unlock(&lkpi_irq_lock);
		pr_err("irq %u (%s): cannot attach\n", irq, name);
		return -ENODEV;
	}
	if (d->disable_depth == 0)
		lkpi_darwin_irq_enable(d->handle);
	mutex_unlock(&lkpi_irq_lock);
	return 0;
}

const void *
free_irq(unsigned int irq, void *dev_id)
{
	struct lkpi_irq_desc *d = irq_desc(irq);
	if (d == NULL)
		return NULL;
	mutex_lock(&lkpi_irq_lock);
	void *handle = d->handle;
	const char *name = d->name;
	d->handle = NULL;
	mutex_unlock(&lkpi_irq_lock);
	if (handle)
		lkpi_darwin_irq_detach(handle);
	return name;
}

static void *
irq_disable_locked(struct lkpi_irq_desc *d)
{
	if (d->disable_depth++ == 0 && d->handle)
		lkpi_darwin_irq_disable(d->handle);
	return d->handle;
}

void
disable_irq_nosync(unsigned int irq)
{
	struct lkpi_irq_desc *d = irq_desc(irq);
	if (d == NULL)
		return;
	mutex_lock(&lkpi_irq_lock);
	irq_disable_locked(d);
	mutex_unlock(&lkpi_irq_lock);
}

void
disable_irq(unsigned int irq)
{
	struct lkpi_irq_desc *d = irq_desc(irq);
	if (d == NULL)
		return;
	mutex_lock(&lkpi_irq_lock);
	void *handle = irq_disable_locked(d);
	mutex_unlock(&lkpi_irq_lock);
	if (handle)
		lkpi_darwin_irq_sync(handle);
}

void
enable_irq(unsigned int irq)
{
	struct lkpi_irq_desc *d = irq_desc(irq);
	if (d == NULL)
		return;
	mutex_lock(&lkpi_irq_lock);
	if (d->disable_depth > 0 && --d->disable_depth == 0 && d->handle)
		lkpi_darwin_irq_enable(d->handle);
	mutex_unlock(&lkpi_irq_lock);
}

void
synchronize_irq(unsigned int irq)
{
	struct lkpi_irq_desc *d = irq_desc(irq);
	if (d == NULL)
		return;
	mutex_lock(&lkpi_irq_lock);
	void *handle = d->handle;
	mutex_unlock(&lkpi_irq_lock);
	if (handle)
		lkpi_darwin_irq_sync(handle);
}

struct lkpi_irq_devres {
	unsigned int irq;
	void *dev_id;
};

static void
devm_irq_release(struct device *dev, void *res)
{
	struct lkpi_irq_devres *dr = res;
	free_irq(dr->irq, dr->dev_id);
}

static int
devm_irq_match(struct device *dev, void *res, void *data)
{
	struct lkpi_irq_devres *dr = res, *match = data;
	return dr->irq == match->irq && dr->dev_id == match->dev_id;
}

int
devm_request_threaded_irq(struct device *dev, unsigned int irq, irq_handler_t handler,
    irq_handler_t thread_fn, unsigned long irqflags, const char *devname, void *dev_id)
{
	struct lkpi_irq_devres *dr = devres_alloc(devm_irq_release, sizeof(*dr), GFP_KERNEL);
	if (dr == NULL)
		return -ENOMEM;
	int ret = request_threaded_irq(irq, handler, thread_fn, irqflags,
	    devname ? devname : dev_name(dev), dev_id);
	if (ret) {
		devres_free(dr);
		return ret;
	}
	dr->irq = irq;
	dr->dev_id = dev_id;
	devres_add(dev, dr);
	return 0;
}

void
devm_free_irq(struct device *dev, unsigned int irq, void *dev_id)
{
	struct lkpi_irq_devres match = { irq, dev_id };
	devres_release(dev, devm_irq_release, devm_irq_match, &match);
}

void
lkpi_irq_gpu_owned(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	mutex_lock(&lkpi_irq_lock);
	for (u32 i = 0; i < pdev->num_resources; i++) {
		const struct resource *r = &pdev->resource[i];
		if (resource_type(r) == IORESOURCE_IRQ && r->start >= 1 && r->start <= LKPI_NR_IRQS)
			lkpi_irqs[r->start - 1].gpu = true;
	}
	mutex_unlock(&lkpi_irq_lock);
}

void
piegpu_interrupt_quiesce(void)
{
	void *handles[LKPI_NR_IRQS];
	unsigned int count = 0;
	mutex_lock(&lkpi_irq_lock);
	for (unsigned int i = 0; i < LKPI_NR_IRQS; i++)
		if (lkpi_irqs[i].service && lkpi_irqs[i].handle && !lkpi_irqs[i].gpu)
			handles[count++] = lkpi_irqs[i].handle;
	mutex_unlock(&lkpi_irq_lock);
	for (unsigned int i = 0; i < count; i++)
		lkpi_darwin_irq_disable(handles[i]);
	for (unsigned int i = 0; i < count; i++)
		lkpi_darwin_irq_sync(handles[i]);
}
