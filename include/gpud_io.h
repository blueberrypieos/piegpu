/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_GPUD_IO_H
#define PIEGPU_GPUD_IO_H
#include "gpud_abi_compat.h"
int lkpi_errno_to_bsd(int linux_errno);
int lkpi_errno_from_bsd(int bsd_errno);
void lkpi_darwin_io_scope(int delta);
int lkpi_darwin_io_depth(void);
static inline void lkpi_darwin_io_begin(void)
{
    lkpi_darwin_io_scope(1);
    gpud_platform_io_begin();
}
static inline int lkpi_darwin_io_end(void)
{
    if (lkpi_darwin_io_depth()) lkpi_darwin_io_scope(-1);
    return lkpi_errno_from_bsd(gpud_platform_io_end());
}
static inline int lkpi_darwin_io_status(void) { return lkpi_errno_from_bsd(gpud_platform_io_status()); }
static inline int lkpi_darwin_io_active(void) { return lkpi_darwin_io_depth(); }
static inline int lkpi_darwin_io_fail(int error)
{
    return gpud_platform_io_fail(error ? -lkpi_errno_to_bsd(error) : 0);
}
#endif
