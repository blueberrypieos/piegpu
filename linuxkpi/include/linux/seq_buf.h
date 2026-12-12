/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SEQ_BUF_H
#define _LKPI_LINUX_SEQ_BUF_H
#include <linux/types.h>
#include <linux/string.h>
#include <linux/printk.h>
struct seq_buf {
	char *buffer;
	size_t size;
	size_t len;
};
#define DECLARE_SEQ_BUF(NAME, SIZE) struct seq_buf NAME = { .buffer = (char[SIZE]) { 0 }, .size = SIZE, }
static inline void seq_buf_init(struct seq_buf *s, char *buf, unsigned int size) { s->buffer = buf; s->size = size; s->len = 0; if (size) buf[0] = 0; }
static inline bool seq_buf_has_overflowed(struct seq_buf *s) { return s->len > s->size; }
static inline const char *seq_buf_str(struct seq_buf *s) { if (s->size == 0) return ""; if (s->len < s->size) s->buffer[s->len] = 0; else s->buffer[s->size - 1] = 0; return s->buffer; }
static inline unsigned int seq_buf_used(struct seq_buf *s) { return s->len < s->size ? s->len : s->size; }
static inline void seq_buf_clear(struct seq_buf *s) { s->len = 0; if (s->size) s->buffer[0] = 0; }
__printf(2, 3) int seq_buf_printf(struct seq_buf *s, const char *fmt, ...);
int seq_buf_puts(struct seq_buf *s, const char *str);
int seq_buf_putc(struct seq_buf *s, unsigned char c);
#endif
