/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_DEVICE_CLASS_H
#define _LKPI_LINUX_DEVICE_CLASS_H
struct device;
struct class {
	const char *name;
	char *(*devnode)(const struct device *dev, umode_t *mode);
	void (*dev_release)(struct device *dev);
};
#endif
