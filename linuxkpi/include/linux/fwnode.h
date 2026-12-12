/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_FWNODE_H
#define _LKPI_LINUX_FWNODE_H
#include <linux/types.h>
struct fwnode_operations;
struct fwnode_handle {
	struct fwnode_handle *secondary;
	const struct fwnode_operations *ops;
	struct device *dev;
	u8 flags;
};
struct fwnode_endpoint {
	unsigned int port;
	unsigned int id;
	const struct fwnode_handle *local_fwnode;
};
#define fwnode_handle_put(f) do { } while (0)
#define fwnode_handle_get(f) (f)
#endif
