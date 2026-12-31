/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_SOC_QCOM_TCS_H
#define _LKPI_SOC_QCOM_TCS_H
#include <linux/types.h>
#define BCM_TCS_CMD_VOTE_MASK 0x3fffU
#define BCM_TCS_CMD_COMMIT_MASK (1U << 30)
#define BCM_TCS_CMD(commit, valid, x, y) \
	((u32)!!(commit) << 30 | (u32)!!(valid) << 29 | \
	((u32)(x) & BCM_TCS_CMD_VOTE_MASK) << 14 | ((u32)(y) & BCM_TCS_CMD_VOTE_MASK))
#endif
