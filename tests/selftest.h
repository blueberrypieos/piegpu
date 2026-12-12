/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef GPUD_SELFTEST_H
#define GPUD_SELFTEST_H
#include <linux/kernel.h>
#include <linux/printk.h>
#include <linux/stdarg.h>
#include <lkpi/darwin.h>
static inline struct gpud_platform_counters selftest_counters(void)
{
    struct gpud_platform_counters counters;
    gpud_platform_counters(&counters);
    counters.counts.allocations += lkpi_darwin_allocations();
    return counters;
}
struct selftest {
    const char *suite;
    unsigned int passed, failed;
};
static __printf(4, 5) bool test_check(struct selftest *test, const char *name, bool ok,
    const char *format, ...)
{
    if (ok) {
        test->passed++;
        pr_info("%s: PASS %s\n", test->suite, name);
    } else {
        test->failed++;
        va_list args;
        va_start(args, format);
        struct va_format values = { .fmt = format, .va = &args };
        pr_err("%s: FAIL %s: %pV\n", test->suite, name, &values);
        va_end(args);
    }
    return ok;
}
#endif
