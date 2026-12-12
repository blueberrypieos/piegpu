/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_LOCKDEP_TYPES_H
#define _LKPI_LINUX_LOCKDEP_TYPES_H
struct lock_class_key { int dummy; };
struct lockdep_map { int dummy; };
struct pin_cookie { int dummy; };
#define SINGLE_DEPTH_NESTING 1
#define MAX_LOCKDEP_SUBCLASSES 8UL
#define __lockdep_no_validate__ dummy
#define lockdep_register_key(k) do { } while (0)
#define lockdep_unregister_key(k) do { } while (0)
#endif
