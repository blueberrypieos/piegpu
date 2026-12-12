/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_CONSOLE_BUDGET_H
#define GPUD_CONSOLE_BUDGET_H
#include <pie/gpud_driver.h>
#define GPUD_CONSOLE_RETAINED_WAIT_NS 2000000000ULL
#define GPUD_CONSOLE_RETAINED_POLL_MS 50U
#define GPUD_CONSOLE_SETUP_PENDING GPUD_DRIVER_CONSOLE_PENDING
enum {
    GPUD_CONSOLE_FITS,
    GPUD_CONSOLE_WAIT,
    GPUD_CONSOLE_CANVAS_ONLY,
    GPUD_CONSOLE_SHORT,
    GPUD_CONSOLE_SMALLER,
};
static inline int gpud_console_budget(unsigned long long required, unsigned long long canvas,
    unsigned long long available, unsigned long long capacity, unsigned long long retained, int may_wait)
{
    if (required <= available) return GPUD_CONSOLE_FITS;
    if (required > capacity) return GPUD_CONSOLE_SMALLER;
    if (retained && may_wait) return GPUD_CONSOLE_WAIT;
    if (canvas <= available) return GPUD_CONSOLE_CANVAS_ONLY;
    return GPUD_CONSOLE_SHORT;
}
static inline int gpud_console_memory_short(int error)
{
    return error == -28 || error == -12;
}
#endif
