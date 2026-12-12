/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PSEUDO_FS_H
#define _LKPI_LINUX_PSEUDO_FS_H
#include <linux/fs.h>
#include <linux/mount.h>

struct fs_context {
	void *fs_private;
};
struct pseudo_fs_context {
	const struct super_operations *ops;
	const struct xattr_handler * const *xattr;
	const struct dentry_operations *dops;
	unsigned long magic;
};
struct super_operations {
	int dummy;
};
struct file_system_type {
	const char *name;
	struct module *owner;
	int (*init_fs_context)(struct fs_context *);
	void (*kill_sb)(struct super_block *);
	int fs_flags;
};
static inline struct pseudo_fs_context *init_pseudo(struct fs_context *fc, unsigned long magic)
{ struct pseudo_fs_context *ctx = fc->fs_private; ctx->magic = magic; return ctx; }
static inline void kill_anon_super(struct super_block *sb) { }
int simple_pin_fs(struct file_system_type *type, struct vfsmount **mount, int *count);
struct vfsmount *kern_mount(struct file_system_type *type);
void simple_release_fs(struct vfsmount **mount, int *count);
#endif
