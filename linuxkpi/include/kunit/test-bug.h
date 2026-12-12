/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_KUNIT_TEST_BUG_H
#define _LKPI_KUNIT_TEST_BUG_H

struct kunit;
static inline struct kunit *kunit_get_current_test(void) { return (struct kunit *)0; }
#define kunit_fail_current_test(fmt, ...) do { } while (0)
#endif
