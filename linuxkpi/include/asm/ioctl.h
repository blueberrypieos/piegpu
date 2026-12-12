/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_ASM_IOCTL_H
#define _LKPI_ASM_IOCTL_H

#include <asm-generic/ioctl.h>
#undef _IOC_TYPECHECK
#define _IOC_TYPECHECK(t) (sizeof(t))
#endif
