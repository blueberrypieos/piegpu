/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_STACKTRACE_H
#define _LKPI_LINUX_STACKTRACE_H
static inline unsigned int stack_trace_save(unsigned long *store, unsigned int size, unsigned int skipnr) { return 0; }
static inline int stack_trace_snprint(char *buf, size_t size, const unsigned long *entries, unsigned int nr_entries, int spaces) { return 0; }
#endif
