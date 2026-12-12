/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_ASM_DIV64_H
#define _LKPI_ASM_DIV64_H
#include <linux/types.h>
#define do_div(n, base) ({ \
	u32 __base = (base); u32 __rem; \
	__rem = ((u64)(n)) % __base; \
	(n) = ((u64)(n)) / __base; \
	__rem; })
#endif
