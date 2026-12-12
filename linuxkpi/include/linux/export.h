/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_EXPORT_H
#define _LKPI_LINUX_EXPORT_H

#define EXPORT_SYMBOL(sym)
#define EXPORT_SYMBOL_GPL(sym)
#define EXPORT_SYMBOL_NS(sym, ns)
#define EXPORT_SYMBOL_NS_GPL(sym, ns)
#define EXPORT_SYMBOL_FOR_TESTS_ONLY(sym)
#define EXPORT_SYMBOL_IF_KUNIT(sym)
#define EXPORT_SYMBOL_FOR_MODULES(sym, mods)
#define THIS_MODULE ((struct module *)0)
#endif
