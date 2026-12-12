/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_MOUNT_H
#define _LKPI_LINUX_MOUNT_H
struct super_block;
struct pseudo_fs_context;
struct vfsmount {
	struct super_block *mnt_sb;
	struct pseudo_fs_context *lkpi_ctx;
};
void kern_unmount(struct vfsmount *mnt);
#endif
