/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_DEBUGFS_H
#define _LKPI_LINUX_DEBUGFS_H

#include <linux/fs.h>
#include <linux/seq_file.h>
#include <linux/err.h>
struct dentry;
struct debugfs_reg32 {
	char *name;
	unsigned long offset;
};
struct debugfs_regset32 {
	const struct debugfs_reg32 *regs;
	int nregs;
	void __iomem *base;
	struct device *dev;
};
static inline struct dentry *debugfs_create_dir(const char *name, struct dentry *parent) { return ERR_PTR(-ENODEV); }
static inline struct dentry *debugfs_create_file(const char *name, umode_t mode, struct dentry *parent, void *data, const void *fops) { return ERR_PTR(-ENODEV); }
static inline void debugfs_remove(struct dentry *dentry) { }
static inline void debugfs_remove_recursive(struct dentry *dentry) { }
static inline struct dentry *debugfs_lookup(const char *name, struct dentry *parent) { return NULL; }
static inline void debugfs_create_bool(const char *name, umode_t mode, struct dentry *parent, bool *value) { }
static inline void debugfs_create_u32(const char *name, umode_t mode, struct dentry *parent, u32 *value) { }
static inline void debugfs_create_ulong(const char *name, umode_t mode, struct dentry *parent, unsigned long *value) { }
#define debugfs_create_file_aux_num(...) ERR_PTR(-ENODEV)
#define debugfs_get_aux_num(f) 0
static inline bool debugfs_initialized(void) { return false; }
#endif
