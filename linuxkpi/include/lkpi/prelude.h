/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_PRELUDE_H
#define _LKPI_PRELUDE_H

#include <lkpi/config.h>
#include <linux/kconfig.h>
#include <linux/compiler_types.h>

#define gpud_gpu_budget	gpud_gpu_account
#define sprintf		lkpi_sprintf
#define vsprintf	lkpi_vsprintf
#define snprintf	lkpi_snprintf
#define sscanf	lkpi_sscanf
#define vsnprintf	lkpi_vsnprintf
#define scnprintf	lkpi_scnprintf
#define vscnprintf	lkpi_vscnprintf
#define msleep		lkpi_msleep
#define panic		lkpi_panic
#define delay		lkpi_delay
#define wakeup		lkpi_wakeup
#define strtoul		lkpi_strtoul
#define strtol		lkpi_strtol
#define qsort		lkpi_qsort
#define bsearch		lkpi_bsearch
#define random		lkpi_random
#define memdup		lkpi_memdup
#define cpu_number	lkpi_cpu_number
#define kprintf		lkpi_kprintf
#define kfree		lkpi_kfree
#define strnstr		lkpi_strnstr

#define strcpy gpud_linux_strcpy
#define strcat gpud_linux_strcat
#define strstr gpud_linux_strstr
#define strchrnul gpud_linux_strchrnul
#define strnchr gpud_linux_strnchr
#define strspn gpud_linux_strspn
#define strcspn gpud_linux_strcspn
#define strpbrk gpud_linux_strpbrk

#endif
