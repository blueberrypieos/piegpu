/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_FILE_H
#define _LKPI_LINUX_FILE_H
#include <linux/fs.h>
#include <linux/cleanup.h>
#include <linux/err.h>

void lkpi_fd_refused(void);
int get_unused_fd_flags(unsigned flags);
void put_unused_fd(unsigned int fd);
void fd_install(unsigned int fd, struct file *file);
struct file *fget(unsigned int fd);
struct fd {
	struct file *file;
};
struct fd fdget(unsigned int fd);
static inline void fdput(struct fd fd) { if (fd.file) fput(fd.file); }
#define fd_file(f) ((f).file)
#define fd_empty(f) unlikely(!(f).file)
DEFINE_CLASS(fd, struct fd, fdput(_T), fdget(fd), int fd)
DEFINE_FREE(put_unused_fd, int, if (_T >= 0) put_unused_fd(_T))
int close_fd(unsigned int fd);
#endif
