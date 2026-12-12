/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_APERTURE_H
#define _LKPI_LINUX_APERTURE_H
#include <linux/types.h>
struct platform_device;
struct device;

static inline int devm_aperture_acquire_for_platform_device(struct platform_device *pdev,
    resource_size_t base, resource_size_t size) { return 0; }
int aperture_remove_all_conflicting_devices(const char *name);
static inline int aperture_remove_conflicting_devices(resource_size_t base, resource_size_t size, const char *name)
{ return aperture_remove_all_conflicting_devices(name); }
static inline int aperture_remove_conflicting_pci_devices(void *pdev, const char *name) { return 0; }
#endif
