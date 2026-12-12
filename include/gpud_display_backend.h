/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef PIEGPU_GPUD_DISPLAY_BACKEND_H
#define PIEGPU_GPUD_DISPLAY_BACKEND_H
#include <pie/gpud_driver.h>
extern const struct gpud_display_ops gpud_vc4_display_ops;
int gpud_vc4_display_available(void);
void gpud_display_hotplug(void);
int gpud_console_pause(void);
int gpud_console_reclaim(void);
void gpud_console_display_owned(void);
#endif
