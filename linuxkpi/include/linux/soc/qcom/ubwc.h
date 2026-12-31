/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SOC_QCOM_UBWC_H
#define _LKPI_LINUX_SOC_QCOM_UBWC_H
#include <linux/types.h>
#include <linux/bits.h>
#include <linux/err.h>
#define UBWC_1_0 0x10000000
#define UBWC_2_0 0x20000000
#define UBWC_3_0 0x30000000
#define UBWC_4_0 0x40000000
#define UBWC_SWIZZLE_ENABLE_LVL1 BIT(0)
#define UBWC_SWIZZLE_ENABLE_LVL2 BIT(1)
#define UBWC_SWIZZLE_ENABLE_LVL3 BIT(2)
struct qcom_ubwc_cfg_data {
	u32 ubwc_enc_version;
	u32 ubwc_dec_version;
	u32 ubwc_swizzle;
	int highest_bank_bit;
	bool ubwc_bank_spread;
	bool macrotile_mode;
};
const struct qcom_ubwc_cfg_data *qcom_ubwc_config_get_data(void);
static inline bool qcom_ubwc_get_ubwc_mode(const struct qcom_ubwc_cfg_data *cfg)
{ return cfg->ubwc_enc_version == UBWC_1_0; }
#endif
