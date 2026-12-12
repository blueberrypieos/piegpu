/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SEQ_FILE_H
#define _LKPI_LINUX_SEQ_FILE_H
#include <linux/types.h>
#include <linux/string.h>
#include <linux/printk.h>
struct seq_file {
	char *buf;
	size_t size, count;
	void *private;
};
__printf(2, 3) void seq_printf(struct seq_file *m, const char *fmt, ...);
__printf(2, 0) void seq_vprintf(struct seq_file *m, const char *fmt, va_list args);
void seq_puts(struct seq_file *m, const char *s);
void seq_putc(struct seq_file *m, char c);
int seq_write(struct seq_file *m, const void *data, size_t len);
#define DEFINE_SHOW_ATTRIBUTE(__name) static const struct file_operations __name ## _fops __maybe_unused = { .owner = NULL }
struct file_operations;
#include <linux/fs.h>
#endif
