/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_BUG_H
#define _LKPI_LINUX_BUG_H
#include <linux/compiler.h>
#include <linux/build_bug.h>
#include <linux/printk.h>
#include <linux/once_lite.h>

void lkpi_warn(const char *file, int line, const char *fmt, ...) __printf(3, 4);
__noreturn void lkpi_bug(const char *file, int line);
#define BUG() lkpi_bug(__FILE__, __LINE__)
#define BUG_ON(c) do { if (unlikely(c)) BUG(); } while (0)
#define WARN(c, fmt...) ({ int __ret_warn_on = !!(c); \
	if (unlikely(__ret_warn_on)) lkpi_warn(__FILE__, __LINE__, fmt); unlikely(__ret_warn_on); })
#define WARN_ON(c) ({ int __ret_warn_on = !!(c); \
	if (unlikely(__ret_warn_on)) lkpi_warn(__FILE__, __LINE__, "WARN_ON(%s)", #c); unlikely(__ret_warn_on); })
#define WARN_ONCE(c, fmt...) ({ int __ret_warn_on = !!(c); \
	if (unlikely(__ret_warn_on)) { static bool __warned; if (!__warned) { __warned = true; \
		lkpi_warn(__FILE__, __LINE__, fmt); } } unlikely(__ret_warn_on); })
#define WARN_ON_ONCE(c) WARN_ONCE(c, "WARN_ON_ONCE(%s)", #c)
#define WARN_RATELIMIT(c, fmt...) WARN_ONCE(c, fmt)
#define WARN_TAINT(c, taint, fmt...) WARN(c, fmt)
#define WARN_TAINT_ONCE(c, taint, fmt...) WARN_ONCE(c, fmt)
#define WARN_ON_SMP(c) WARN_ON(c)
#define BUILD_BUG_ON_INVALID(e) ((void)(sizeof((__force long)(e))))
#endif
