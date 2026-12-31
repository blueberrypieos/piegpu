/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_FIRMWARE_H
#define _LKPI_LINUX_FIRMWARE_H
#include <linux/types.h>
struct device;
struct firmware {
	size_t size;
	const u8 *data;
	void *priv;
};
/* Usage: name is relative to /usr/share/firmware. It may hold directories,
 * but no ".." and no leading slash. The file must be a regular file. */
int request_firmware(const struct firmware **firmware, const char *name, struct device *dev);
#define request_firmware_direct(firmware, name, dev) request_firmware(firmware, name, dev)
void release_firmware(const struct firmware *firmware);
#endif
