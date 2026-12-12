/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_UAPI_LINUX_I2C_H
#define _LKPI_UAPI_LINUX_I2C_H
#include <linux/types.h>
struct i2c_msg {
	__u16 addr;
	__u16 flags;
#define I2C_M_RD		0x0001
#define I2C_M_TEN		0x0010
#define I2C_M_DMA_SAFE		0x0200
#define I2C_M_RECV_LEN		0x0400
#define I2C_M_NO_RD_ACK		0x0800
#define I2C_M_IGNORE_NAK	0x1000
#define I2C_M_REV_DIR_ADDR	0x2000
#define I2C_M_NOSTART		0x4000
#define I2C_M_STOP		0x8000
	__u16 len;
	__u8 *buf;
};
#define I2C_FUNC_I2C			0x00000001
#define I2C_FUNC_10BIT_ADDR		0x00000002
#define I2C_FUNC_PROTOCOL_MANGLING	0x00000004
#define I2C_FUNC_NOSTART		0x00000010
#define I2C_FUNC_SMBUS_EMUL		0x0eff0008
#endif
