/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_OF_GRAPH_H
#define _LKPI_LINUX_OF_GRAPH_H
#include <linux/of.h>
struct of_endpoint {
	unsigned int port;
	unsigned int id;
	const struct device_node *local_node;
};
struct device_node *of_graph_get_next_endpoint(const struct device_node *parent, struct device_node *previous);
struct device_node *of_graph_get_remote_node(const struct device_node *node, u32 port, u32 endpoint);
struct device_node *of_graph_get_remote_port_parent(const struct device_node *node);
struct device_node *of_graph_get_remote_endpoint(const struct device_node *node);
struct device_node *of_graph_get_port_by_id(struct device_node *node, u32 id);
struct device_node *of_graph_get_endpoint_by_regs(const struct device_node *parent, int port_reg, int reg);
int of_graph_parse_endpoint(const struct device_node *node, struct of_endpoint *endpoint);
#define for_each_endpoint_of_node(parent, child) \
	for (child = of_graph_get_next_endpoint(parent, NULL); child != NULL; child = of_graph_get_next_endpoint(parent, child))
#endif
