/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_FS_H
#define _LKPI_LINUX_FS_H

#include <linux/types.h>
#include <linux/atomic.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/kdev_t.h>
#include <linux/stat.h>
#include <linux/err.h>
#include <linux/cleanup.h>
#include <linux/uidgid.h>
#include <linux/capability.h>
#include <linux/fcntl.h>
#include <linux/ioctl.h>
#include <linux/rbtree.h>
#include <linux/slab.h>
#include <linux/dcache.h>

struct file;
struct inode;
struct module;
struct vm_area_struct;
struct poll_table_struct;
struct seq_file;
struct dentry;
struct path {
	struct vfsmount *mnt;
	struct dentry *dentry;
};
struct cred;
struct lkpi_file;
struct address_space {
	struct inode *host;
	struct rb_root_cached i_mmap;
	unsigned long nrpages;
	gfp_t gfp_mask;
	void *private_data;
	struct pf_heap *lkpi_heap;
};
struct super_block {
	void *s_fs_info;
};
struct inode {
	umode_t i_mode;
	dev_t i_rdev;
	unsigned long i_ino;
	loff_t i_size;
	void *i_private;
	struct address_space i_data;
	struct address_space *i_mapping;
	struct super_block *i_sb;
	const struct file_operations *i_fop;
	atomic_t i_count;
	void *lkpi_shmem;
};
typedef unsigned int fop_flags_t;
struct file_operations {
	struct module *owner;
	fop_flags_t fop_flags;
	loff_t (*llseek)(struct file *, loff_t, int);
	ssize_t (*read)(struct file *, char __user *, size_t, loff_t *);
	ssize_t (*write)(struct file *, const char __user *, size_t, loff_t *);
	__poll_t (*poll)(struct file *, struct poll_table_struct *);
	long (*unlocked_ioctl)(struct file *, unsigned int, unsigned long);
	long (*compat_ioctl)(struct file *, unsigned int, unsigned long);
	int (*mmap)(struct file *, struct vm_area_struct *);
	unsigned long mmap_supported_flags;
	int (*open)(struct inode *, struct file *);
	int (*flush)(struct file *, void *id);
	int (*release)(struct inode *, struct file *);
	int (*fsync)(struct file *, loff_t, loff_t, int datasync);
	int (*fasync)(int, struct file *, int);
	unsigned long (*get_unmapped_area)(struct file *, unsigned long, unsigned long, unsigned long, unsigned long);
	void (*show_fdinfo)(struct seq_file *m, struct file *f);
	long (*fallocate)(struct file *file, int mode, loff_t offset, loff_t len);
};
#define FOP_UNSIGNED_OFFSET ((fop_flags_t)(1 << 5))
typedef struct {
	atomic_long_t refcnt;
} file_ref_t;
static inline bool file_ref_get(file_ref_t *ref) { return atomic_long_inc_not_zero(&ref->refcnt); }
static inline long file_ref_read(file_ref_t *ref) { return atomic_long_read(&ref->refcnt); }
struct file {
	file_ref_t f_ref;
	spinlock_t f_lock;
	fmode_t f_mode;
	const struct file_operations *f_op;
	struct address_space *f_mapping;
	void *private_data;
	struct inode *f_inode;
	unsigned int f_flags;
	const struct cred *f_cred;
	struct path f_path;
	loff_t f_pos;
	struct mutex f_pos_lock;
	struct lkpi_file *lkpi;
};
#define FMODE_READ		((__force fmode_t)(1 << 0))
#define FMODE_WRITE		((__force fmode_t)(1 << 1))
#define FMODE_LSEEK		((__force fmode_t)(1 << 2))
#define FMODE_PREAD		((__force fmode_t)(1 << 3))
#define FMODE_PWRITE		((__force fmode_t)(1 << 4))
#define FMODE_EXEC		((__force fmode_t)(1 << 5))
#define FMODE_UNSIGNED_OFFSET	((__force fmode_t)(1 << 13))
#define FMODE_NOWAIT		((__force fmode_t)(1 << 27))
static inline struct inode *file_inode(const struct file *f) { return f->f_inode; }
static inline unsigned iminor(const struct inode *inode) { return MINOR(inode->i_rdev); }
static inline unsigned imajor(const struct inode *inode) { return MAJOR(inode->i_rdev); }
static inline struct file *get_file(struct file *f) { atomic_long_inc(&f->f_ref.refcnt); return f; }
#define get_file_rcu(f) (atomic_long_inc_not_zero(&(*(f))->f_ref.refcnt) ? *(f) : NULL)
static inline struct file *get_file_active(struct file **f) { return atomic_long_inc_not_zero(&(*f)->f_ref.refcnt) ? *f : NULL; }
void fput(struct file *f);
#define __fput_sync fput
static inline long file_count(struct file *f) { return atomic_long_read(&f->f_ref.refcnt); }
loff_t noop_llseek(struct file *file, loff_t offset, int whence);
loff_t default_llseek(struct file *file, loff_t offset, int whence);
loff_t generic_file_llseek(struct file *file, loff_t offset, int whence);
loff_t fixed_size_llseek(struct file *file, loff_t offset, int whence, loff_t size);
static inline int nonseekable_open(struct inode *inode, struct file *filp) { return 0; }
static inline int stream_open(struct inode *inode, struct file *filp) { return 0; }
static inline int simple_open(struct inode *inode, struct file *file)
{ if (inode->i_private) file->private_data = inode->i_private; return 0; }
#define fops_get(fops) (fops)
#define fops_put(fops) do { } while (0)
#define replace_fops(f, fops) do { (f)->f_op = (fops); } while (0)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define MAX_LFS_FILESIZE ((loff_t)LLONG_MAX)
#define i_size_read(i) ((i)->i_size)
#define inode_set_bytes(i, b) do { } while (0)
#define i_size_write(i, s) do { (i)->i_size = (s); } while (0)
#define fasync_helper(fd, filp, on, fapp) 0
#define kill_fasync(fp, sig, band) do { } while (0)
struct fasync_struct;
static inline void inode_init_once(struct inode *inode) { }
struct inode *alloc_anon_inode(struct super_block *s);
void iput(struct inode *inode);
#define ihold(i) atomic_inc(&(i)->i_count)
static inline void mapping_set_unevictable(struct address_space *mapping) { }
static inline unsigned long invalidate_mapping_pages(struct address_space *mapping, unsigned long start, unsigned long end) { return 0; }
static inline void mapping_clear_unevictable(struct address_space *mapping) { }
static inline gfp_t mapping_gfp_mask(struct address_space *mapping) { return mapping->gfp_mask; }
static inline void mapping_set_gfp_mask(struct address_space *m, gfp_t mask) { m->gfp_mask = mask; }
static inline gfp_t mapping_gfp_constraint(struct address_space *mapping, gfp_t gfp_mask) { return mapping_gfp_mask(mapping) & gfp_mask; }
#define file_accessed(f) do { } while (0)
#define FILE_LOCKED 1
struct file *file_clone_open(struct file *file);
struct file *alloc_file_pseudo(struct inode *, struct vfsmount *, const char *, int flags, const struct file_operations *);
int register_chrdev_region(dev_t from, unsigned count, const char *name);
void unregister_chrdev_region(dev_t from, unsigned count);
int register_chrdev(unsigned int major, const char *name, const struct file_operations *fops);
void unregister_chrdev(unsigned int major, const char *name);
#define file_mnt_idmap(f) NULL
#define filemap_flush(m) 0
#define vfs_fsync(f, d) 0
#define put_write_access(i) do { } while (0)
#define FS_REQUIRES_DEV 1
#define super_set_uuid(s, u, l) do { } while (0)
#define compat_ptr_ioctl NULL
#define overflowuid 65534
#define overflowgid 65534
DEFINE_FREE(fput, struct file *, if (!IS_ERR_OR_NULL(_T)) fput(_T))
#endif
