/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_SOC_QCOM_CMD_DB_H
#define _LKPI_SOC_QCOM_CMD_DB_H
#include <linux/types.h>
/* Usage: look up a power resource by name in the firmware's command database,
 * which the kernel publishes. The address is 0 when the name is unknown. The
 * data is valid until the driver stops, and an error pointer when absent. */
u32 cmd_db_read_addr(const char *name);
const void *cmd_db_read_aux_data(const char *name, size_t *length);
#endif
