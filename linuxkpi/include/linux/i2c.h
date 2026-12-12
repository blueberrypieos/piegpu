/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_I2C_H
#define _LKPI_LINUX_I2C_H

#include <linux/types.h>
#include <linux/device.h>
#include <linux/mod_devicetable.h>
#include <linux/rtmutex.h>
#include <linux/of.h>
#include <linux/bits.h>
#include <uapi/linux/i2c.h>
struct i2c_adapter;
struct i2c_algorithm {
	int (*master_xfer)(struct i2c_adapter *adap, struct i2c_msg *msgs, int num);
	int (*xfer)(struct i2c_adapter *adap, struct i2c_msg *msgs, int num);
	int (*master_xfer_atomic)(struct i2c_adapter *adap, struct i2c_msg *msgs, int num);
	int (*xfer_atomic)(struct i2c_adapter *adap, struct i2c_msg *msgs, int num);
	u32 (*functionality)(struct i2c_adapter *adap);
};
struct i2c_adapter {
	struct module *owner;
	unsigned int class;
	const struct i2c_algorithm *algo;
	void *algo_data;
	struct rt_mutex bus_lock;
	int timeout;
	int retries;
	struct device dev;
	int nr;
	char name[48];
	struct list_head lkpi_entry;
	bool lkpi_suspended;
};
#define to_i2c_adapter(d) container_of(d, struct i2c_adapter, dev)
struct i2c_client {
	unsigned short flags;
	unsigned short addr;
	char name[20];
	struct i2c_adapter *adapter;
	struct device dev;
};
int i2c_transfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num);
int __i2c_transfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num);
static inline void *i2c_get_adapdata(const struct i2c_adapter *adap) { return dev_get_drvdata(&adap->dev); }
static inline void i2c_set_adapdata(struct i2c_adapter *adap, void *data) { dev_set_drvdata(&adap->dev, data); }
int i2c_add_adapter(struct i2c_adapter *adap);
void i2c_del_adapter(struct i2c_adapter *adap);
struct i2c_adapter *i2c_get_adapter(int nr);
void i2c_put_adapter(struct i2c_adapter *adap);
struct i2c_adapter *of_find_i2c_adapter_by_node(struct device_node *node);
struct i2c_adapter *of_get_i2c_adapter_by_node(struct device_node *node);
#define I2C_CLASS_DDC (1 << 3)
static inline u8 i2c_8bit_addr_from_msg(const struct i2c_msg *msg)
{ return (msg->addr << 1) | (msg->flags & I2C_M_RD); }
static inline u8 i2c_10bit_addr_hi_from_msg(const struct i2c_msg *msg)
{ return 0xf0 | ((msg->addr & GENMASK(9, 8)) >> 7) | (msg->flags & I2C_M_RD); }
static inline u8 i2c_10bit_addr_lo_from_msg(const struct i2c_msg *msg)
{ return msg->addr & GENMASK(7, 0); }
static inline void i2c_mark_adapter_suspended(struct i2c_adapter *adap) { adap->lkpi_suspended = true; }
static inline void i2c_mark_adapter_resumed(struct i2c_adapter *adap) { adap->lkpi_suspended = false; }
#define I2C_LOCK_ROOT_ADAPTER 0x01
#define I2C_LOCK_SEGMENT 0x02
static inline void i2c_lock_bus(struct i2c_adapter *adapter, unsigned int flags) { }
static inline void i2c_unlock_bus(struct i2c_adapter *adapter, unsigned int flags) { }
static inline u32 i2c_get_functionality(struct i2c_adapter *adap) { return adap->algo->functionality ? adap->algo->functionality(adap) : 0; }
static inline int i2c_check_functionality(struct i2c_adapter *adap, u32 func) { return (func & i2c_get_functionality(adap)) == func; }
#endif
