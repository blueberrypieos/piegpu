/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_DCACHE_H
#define _LKPI_LINUX_DCACHE_H
#include <linux/types.h>
#include <linux/stdarg.h>
struct qstr {
	u32 len;
	const unsigned char *name;
};
#define QSTR_INIT(n, l) { .len = l, .name = n }
struct dentry;
struct dentry_operations {
	char *(*d_dname)(struct dentry *, char *, int);
	void (*d_release)(struct dentry *);
};

struct dentry {
	struct qstr d_name;
	void *d_fsdata;
	struct inode *d_inode;
	const struct dentry_operations *d_op;
};
__printf(3, 4) char *dynamic_dname(char *buffer, int buflen, const char *fmt, ...);
#endif
