/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_ADRENO_SMMU_PRIV_H
#define _LKPI_LINUX_ADRENO_SMMU_PRIV_H
#include <linux/types.h>
#include <linux/bits.h>
#include <linux/io-pgtable.h>
#define ARM_SMMU_FSR_TF BIT(1)
#define ARM_SMMU_FSR_AFF BIT(2)
#define ARM_SMMU_FSR_PF BIT(3)
#define ARM_SMMU_FSR_EF BIT(4)
#define ARM_SMMU_FSR_SS BIT(30)
struct adreno_smmu_fault_info {
	u64 far;
	u64 ttbr0;
	u32 contextidr;
	u32 fsr;
	u32 fsynr0;
	u32 fsynr1;
	u32 cbfrsynra;
};
/* Usage: the GPU's memory unit has one context bank. The upper half of the
 * address space holds the driver's own table. set_ttbr0_cfg opens the lower
 * half for the tables that the GPU switches between, and NULL closes it.
 * Optional members are NULL. Pass cookie to every function. */
struct adreno_smmu_priv {
	const void *cookie;
	const struct io_pgtable_cfg *(*get_ttbr1_cfg)(const void *cookie);
	int (*set_ttbr0_cfg)(const void *cookie, const struct io_pgtable_cfg *cfg);
	void (*get_fault_info)(const void *cookie, struct adreno_smmu_fault_info *info);
	void (*set_stall)(const void *cookie, bool enabled);
	void (*set_prr_bit)(const void *cookie, bool set);
	void (*set_prr_addr)(const void *cookie, phys_addr_t page);
};
#endif
