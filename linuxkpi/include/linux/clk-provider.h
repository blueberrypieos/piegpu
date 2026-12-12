/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_CLK_PROVIDER_H
#define _LKPI_LINUX_CLK_PROVIDER_H

#include <linux/clk.h>
#include <linux/of.h>
#include <linux/spinlock.h>
#include <linux/bits.h>

#define CLK_SET_RATE_GATE	BIT(0)
#define CLK_SET_PARENT_GATE	BIT(1)
#define CLK_SET_RATE_PARENT	BIT(2)
#define CLK_IGNORE_UNUSED	BIT(3)
#define CLK_GET_RATE_NOCACHE	BIT(6)
#define CLK_SET_RATE_NO_REPARENT BIT(7)
#define CLK_IS_CRITICAL		BIT(11)

struct clk_core;
struct clk_hw;
struct clk_rate_request {
	struct clk_core *core;
	unsigned long rate;
	unsigned long min_rate;
	unsigned long max_rate;
	unsigned long best_parent_rate;
	struct clk_hw *best_parent_hw;
};
struct clk_ops {
	int (*prepare)(struct clk_hw *hw);
	void (*unprepare)(struct clk_hw *hw);
	int (*is_prepared)(struct clk_hw *hw);
	int (*enable)(struct clk_hw *hw);
	void (*disable)(struct clk_hw *hw);
	int (*is_enabled)(struct clk_hw *hw);
	unsigned long (*recalc_rate)(struct clk_hw *hw, unsigned long parent_rate);
	long (*round_rate)(struct clk_hw *hw, unsigned long rate, unsigned long *parent_rate);
	int (*determine_rate)(struct clk_hw *hw, struct clk_rate_request *req);
	int (*set_rate)(struct clk_hw *hw, unsigned long rate, unsigned long parent_rate);
};
struct clk_parent_data {
	const struct clk_hw *hw;
	const char *fw_name;
	const char *name;
	int index;
};
struct clk_init_data {
	const char *name;
	const struct clk_ops *ops;
	const char * const *parent_names;
	const struct clk_parent_data *parent_data;
	const struct clk_hw **parent_hws;
	u8 num_parents;
	unsigned long flags;
};
struct clk_hw {
	struct clk_core *core;
	struct clk *clk;
	const struct clk_init_data *init;
};
struct clk_hw_onecell_data {
	unsigned int num;
	struct clk_hw *hws[];
};

int clk_hw_register(struct device *dev, struct clk_hw *hw);
int devm_clk_hw_register(struct device *dev, struct clk_hw *hw);
int of_clk_hw_register(struct device_node *node, struct clk_hw *hw);
void clk_hw_unregister(struct clk_hw *hw);
const char *clk_hw_get_name(const struct clk_hw *hw);
unsigned long clk_hw_get_rate(const struct clk_hw *hw);
struct clk_hw *clk_hw_get_parent(const struct clk_hw *hw);
struct clk_hw *__clk_get_hw(struct clk *clk);

int of_clk_add_hw_provider(struct device_node *np,
    struct clk_hw *(*get)(struct of_phandle_args *clkspec, void *data), void *data);
int devm_of_clk_add_hw_provider(struct device *dev,
    struct clk_hw *(*get)(struct of_phandle_args *clkspec, void *data), void *data);
void of_clk_del_provider(struct device_node *np);
struct clk_hw *of_clk_hw_onecell_get(struct of_phandle_args *clkspec, void *data);
struct clk_hw *of_clk_hw_simple_get(struct of_phandle_args *clkspec, void *data);

#define CLK_GATE_SET_TO_DISABLE	BIT(0)
#define CLK_GATE_HIWORD_MASK	BIT(1)
#define CLK_GATE_BIG_ENDIAN	BIT(2)
struct clk_gate {
	struct clk_hw hw;
	void __iomem *reg;
	u8 bit_idx;
	u8 flags;
	spinlock_t *lock;
};
#define to_clk_gate(_hw) container_of(_hw, struct clk_gate, hw)
extern const struct clk_ops clk_gate_ops;
struct clk_hw *__clk_hw_register_gate(struct device *dev, struct device_node *np, const char *name,
    const char *parent_name, const struct clk_hw *parent_hw, const struct clk_parent_data *parent_data,
    unsigned long flags, void __iomem *reg, u8 bit_idx, u8 clk_gate_flags, spinlock_t *lock);
#define clk_hw_register_gate(dev, name, parent_name, flags, reg, bit_idx, clk_gate_flags, lock) \
	__clk_hw_register_gate((dev), NULL, (name), (parent_name), NULL, NULL, (flags), (reg), \
	    (bit_idx), (clk_gate_flags), (lock))
#define clk_hw_register_gate_parent_data(dev, name, parent_data, flags, reg, bit_idx, clk_gate_flags, lock) \
	__clk_hw_register_gate((dev), NULL, (name), NULL, NULL, (parent_data), (flags), (reg), \
	    (bit_idx), (clk_gate_flags), (lock))
void clk_hw_unregister_gate(struct clk_hw *hw);
#endif
