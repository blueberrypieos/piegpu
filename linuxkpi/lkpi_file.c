/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/file.h>
#include <linux/poll.h>
#include <linux/anon_inodes.h>
#include <linux/pseudo_fs.h>
#include <linux/mount.h>
#include <linux/mm.h>
#include <linux/pagevec.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <drm/drm_device.h>
#include <drm/drm_file.h>
#include <drm/drm_drv.h>
#include <drm/drm_ioctl.h>
#include <lkpi/darwin.h>
#include <lkpi/file.h>
#include <lkpi/lkpi.h>

struct lkpi_poll_entry {
	struct list_head node;
	wait_queue_head_t *wq;
	struct wait_queue_entry wait;
	struct file *file;
};

struct lkpi_file {
	spinlock_t lock;
	struct list_head polls;
	struct lkpi_poller *pollers;
	bool counted;
};

static atomic_t lkpi_nfiles = ATOMIC_INIT(0);

static struct file *
lkpi_file_alloc(const struct file_operations *fops, unsigned int flags)
{
	struct file *f = kzalloc(sizeof(*f) + sizeof(struct lkpi_file), GFP_KERNEL);
	if (f == NULL)
		return NULL;
	struct lkpi_file *lf = (struct lkpi_file *)(f + 1);
	spin_lock_init(&lf->lock);
	INIT_LIST_HEAD(&lf->polls);
	f->lkpi = lf;
	atomic_long_set(&f->f_ref.refcnt, 1);
	spin_lock_init(&f->f_lock);
	mutex_init(&f->f_pos_lock);
	f->f_op = fops;
	f->f_flags = flags;
	switch (flags & O_ACCMODE) {
	case O_RDONLY: f->f_mode = FMODE_READ; break;
	case O_WRONLY: f->f_mode = FMODE_WRITE; break;
	default: f->f_mode = FMODE_READ | FMODE_WRITE; break;
	}
	f->f_mode |= FMODE_LSEEK | FMODE_PREAD | FMODE_PWRITE;
	lf->counted = true;
	atomic_inc(&lkpi_nfiles);
	return f;
}

static void
lkpi_poll_unregister_all(struct file *f)
{
	struct lkpi_file *lf = f->lkpi;
	struct lkpi_poll_entry *pe, *n;
	LIST_HEAD(polls);
	spin_lock(&lf->lock);
	WARN_ON(lf->pollers != NULL);
	list_splice_init(&lf->polls, &polls);
	spin_unlock(&lf->lock);
	list_for_each_entry_safe(pe, n, &polls, node) {
		remove_wait_queue(pe->wq, &pe->wait);
		list_del(&pe->node);
		kfree(pe);
	}
}

void
fput(struct file *f)
{
	if (!atomic_long_dec_and_test(&f->f_ref.refcnt))
		return;
	lkpi_poll_unregister_all(f);
	if (f->f_op && f->f_op->release)
		f->f_op->release(f->f_inode, f);
	struct dentry *d = f->f_path.dentry;
	if (d) {
		if (d->d_op && d->d_op->d_release)
			d->d_op->d_release(d);
		kfree(d);
	}
	if (f->f_inode)
		iput(f->f_inode);
	bool counted = f->lkpi->counted;
	kfree(f);
	if (counted)
		atomic_dec(&lkpi_nfiles);
}

int
lkpi_files_open(void)
{
	return atomic_read(&lkpi_nfiles);
}

struct inode *
alloc_anon_inode(struct super_block *s)
{
	static atomic_long_t ino;
	struct inode *inode = kzalloc(sizeof(*inode), GFP_KERNEL);
	if (inode == NULL)
		return ERR_PTR(-ENOMEM);
	inode->i_sb = s;
	inode->i_ino = atomic_long_inc_return(&ino);
	inode->i_mapping = &inode->i_data;
	inode->i_data.host = inode;
	inode->i_data.gfp_mask = GFP_KERNEL;
	inode->i_mode = S_IRUSR | S_IWUSR;
	atomic_set(&inode->i_count, 1);
	return inode;
}

static void lkpi_shmem_free(struct inode *inode);

void
iput(struct inode *inode)
{
	if (inode && atomic_dec_and_test(&inode->i_count)) {
		lkpi_shmem_free(inode);
		kfree(inode);
	}
}

struct file *
alloc_file_pseudo(struct inode *inode, struct vfsmount *mnt, const char *name, int flags,
    const struct file_operations *fops)
{
	struct dentry *d = kzalloc(sizeof(*d), GFP_KERNEL);
	if (d == NULL)
		return ERR_PTR(-ENOMEM);
	struct file *f = lkpi_file_alloc(fops, flags);
	if (f == NULL) {
		kfree(d);
		return ERR_PTR(-ENOMEM);
	}
	d->d_name.name = (const unsigned char *)name;
	d->d_name.len = strlen(name);
	d->d_inode = inode;
	d->d_op = mnt && mnt->lkpi_ctx ? mnt->lkpi_ctx->dops : NULL;
	f->f_path.mnt = mnt;
	f->f_path.dentry = d;
	f->f_inode = inode;
	f->f_mapping = inode->i_mapping;
	return f;
}

static struct inode *lkpi_shared_anon_inode;

struct file *
anon_inode_getfile(const char *name, const struct file_operations *fops, void *priv, int flags)
{
	if (lkpi_shared_anon_inode == NULL) {
		struct inode *inode = alloc_anon_inode(NULL);
		if (IS_ERR(inode))
			return ERR_CAST(inode);
		if (cmpxchg(&lkpi_shared_anon_inode, NULL, inode) != NULL)
			iput(inode);
	}
	struct file *f = lkpi_file_alloc(fops, flags);
	if (f == NULL)
		return ERR_PTR(-ENOMEM);
	atomic_inc(&lkpi_shared_anon_inode->i_count);
	f->f_inode = lkpi_shared_anon_inode;
	f->f_mapping = lkpi_shared_anon_inode->i_mapping;
	f->private_data = priv;
	return f;
}

int
anon_inode_getfd(const char *name, const struct file_operations *fops, void *priv, int flags)
{
	int fd = get_unused_fd_flags(flags);
	if (fd < 0)
		return fd;
	struct file *f = anon_inode_getfile(name, fops, priv, flags);
	if (IS_ERR(f)) {
		put_unused_fd(fd);
		return PTR_ERR(f);
	}
	fd_install(fd, f);
	return fd;
}

struct file *
file_clone_open(struct file *file)
{
	struct file *f = lkpi_file_alloc(file->f_op, file->f_flags);
	if (f == NULL)
		return ERR_PTR(-ENOMEM);
	f->f_inode = file->f_inode;
	atomic_inc(&f->f_inode->i_count);
	f->f_mapping = file->f_mapping;
	if (f->f_op->open) {
		int error = f->f_op->open(f->f_inode, f);
		if (error) {
			f->f_op = NULL;
			fput(f);
			return ERR_PTR(error);
		}
	}
	return f;
}

static atomic64_t lkpi_fds_refused_count;

void
lkpi_fd_refused(void)
{
	atomic64_inc(&lkpi_fds_refused_count);
}

unsigned long long
lkpi_fds_refused(void)
{
	return (unsigned long long)atomic64_read(&lkpi_fds_refused_count);
}

int
get_unused_fd_flags(unsigned flags)
{
	lkpi_fd_refused();
	return -EOPNOTSUPP;
}

void
put_unused_fd(unsigned int fd)
{
}

void
fd_install(unsigned int fd, struct file *file)
{
	pr_err_once("fd_install: descriptor %u was never reserved: the file is dropped\n", fd);
	fput(file);
}

struct file *
fget(unsigned int fd)
{
	lkpi_fd_refused();
	return NULL;
}

struct fd
fdget(unsigned int fd)
{
	return (struct fd){ fget(fd) };
}

int
close_fd(unsigned int fd)
{
	return -EOPNOTSUPP;
}

void
lkpi_file_get(void *file)
{
	get_file(file);
}

void
lkpi_file_put(void *file)
{
	fput(file);
}

unsigned int
lkpi_file_flags(void *file)
{
	return ((struct file *)file)->f_flags;
}

void
lkpi_file_set_nonblock(void *file, int on)
{
	struct file *f = file;
	spin_lock(&f->f_lock);
	if (on)
		f->f_flags |= O_NONBLOCK;
	else
		f->f_flags &= ~O_NONBLOCK;
	spin_unlock(&f->f_lock);
}

long
lkpi_file_ioctl(void *file, unsigned int cmd, void *data)
{
	struct file *f = file;
	if (f->f_op == NULL || f->f_op->unlocked_ioctl == NULL)
		return -ENOTTY;

	struct task_struct *t = current;
	const void *uarg = t->lkpi_uarg;
	unsigned long uarg_len = t->lkpi_uarg_len;
	t->lkpi_uarg = data;
	t->lkpi_uarg_len = data ? _IOC_SIZE(cmd) : 0;
	long ret = f->f_op->unlocked_ioctl(f, cmd, (unsigned long)data);
	t->lkpi_uarg = uarg;
	t->lkpi_uarg_len = uarg_len;
	return ret;
}

long
lkpi_file_read(void *file, void *ubuf, unsigned long len)
{
	struct file *f = file;
	if (f->f_op == NULL || f->f_op->read == NULL)
		return -EINVAL;
	return f->f_op->read(f, ubuf, len, &f->f_pos);
}

static int
lkpi_poll_wake(struct wait_queue_entry *wait, unsigned mode, int sync, void *key)
{
	struct lkpi_poll_entry *pe = container_of(wait, struct lkpi_poll_entry, wait);
	struct lkpi_file *lf = pe->file->lkpi;
	unsigned int events = key ? (unsigned int)(uintptr_t)key : ~0u;
	spin_lock(&lf->lock);
	for (struct lkpi_poller *p = lf->pollers; p != NULL; p = p->next)
		lkpi_darwin_poll_wakeup(p->kind, p->poller, events);
	spin_unlock(&lf->lock);
	return 0;
}

static void
lkpi_poll_queue(struct file *f, wait_queue_head_t *wq, poll_table *pt)
{
	struct lkpi_file *lf = f->lkpi;
	struct lkpi_poll_entry *pe;
	spin_lock(&lf->lock);
	list_for_each_entry(pe, &lf->polls, node)
		if (pe->wq == wq) {
			spin_unlock(&lf->lock);
			return;
		}
	spin_unlock(&lf->lock);
	pe = kzalloc(sizeof(*pe), GFP_KERNEL);
	if (pe == NULL)
		return;
	pe->wq = wq;
	pe->file = f;
	init_waitqueue_func_entry(&pe->wait, lkpi_poll_wake);
	spin_lock(&lf->lock);
	list_add(&pe->node, &lf->polls);
	spin_unlock(&lf->lock);
	add_wait_queue(wq, &pe->wait);
}

void
lkpi_file_add_poller(void *file, struct lkpi_poller *p)
{
	struct lkpi_file *lf = ((struct file *)file)->lkpi;
	spin_lock(&lf->lock);
	p->next = lf->pollers;
	p->prevp = &lf->pollers;
	if (lf->pollers != NULL)
		lf->pollers->prevp = &p->next;
	lf->pollers = p;
	spin_unlock(&lf->lock);
}

void
lkpi_file_remove_poller(void *file, struct lkpi_poller *p)
{
	struct lkpi_file *lf = ((struct file *)file)->lkpi;
	spin_lock(&lf->lock);
	if (p->prevp != NULL) {
		*p->prevp = p->next;
		if (p->next != NULL)
			p->next->prevp = p->prevp;
		p->next = NULL;
		p->prevp = NULL;
	}
	spin_unlock(&lf->lock);
}

unsigned int
lkpi_file_poll(void *file, unsigned int events)
{
	struct file *f = file;
	if (f->f_op == NULL || f->f_op->poll == NULL)
		return events & (EPOLLIN | EPOLLOUT | EPOLLRDNORM | EPOLLWRNORM);
	poll_table pt = { ._qproc = lkpi_poll_queue, ._key = events };
	return f->f_op->poll(f, &pt);
}

void
vma_set_file(struct vm_area_struct *vma, struct file *file)
{
	get_file(file);
	if (vma->vm_file)
		fput(vma->vm_file);
	vma->vm_file = file;
}

loff_t
noop_llseek(struct file *file, loff_t offset, int whence)
{
	return file->f_pos;
}

loff_t
fixed_size_llseek(struct file *file, loff_t offset, int whence, loff_t size)
{
	loff_t pos;
	switch (whence) {
	case SEEK_SET: pos = offset; break;
	case SEEK_CUR: pos = file->f_pos + offset; break;
	case SEEK_END: pos = size + offset; break;
	default: return -EINVAL;
	}
	if (pos < 0 || pos > size)
		return -EINVAL;
	file->f_pos = pos;
	return pos;
}

loff_t
default_llseek(struct file *file, loff_t offset, int whence)
{
	return fixed_size_llseek(file, offset, whence, MAX_LFS_FILESIZE);
}

loff_t
generic_file_llseek(struct file *file, loff_t offset, int whence)
{
	return fixed_size_llseek(file, offset, whence, file->f_inode ? file->f_inode->i_size : 0);
}

int
register_chrdev(unsigned int major, const char *name, const struct file_operations *fops)
{
    return 0;
}
void unregister_chrdev(unsigned int major, const char *name) { }
int register_chrdev_region(dev_t from, unsigned count, const char *name) { return 0; }
void unregister_chrdev_region(dev_t from, unsigned count) { }

int
gpud_drm_file_open(void *minor_arg, void **filep)
{
    struct drm_minor *minor = minor_arg;
    struct inode *inode = alloc_anon_inode(NULL);
    if (IS_ERR(inode))
        return PTR_ERR(inode);
    inode->i_rdev = MKDEV(DRM_MAJOR, minor->index);
    struct file *f = lkpi_file_alloc(minor->dev->driver->fops, O_RDWR | O_NONBLOCK);
    if (!f) {
        iput(inode);
        return -ENOMEM;
    }
    f->f_inode = inode;
    f->f_mapping = inode->i_mapping;
    int error = drm_open(inode, f);
    if (error) {
        f->f_op = NULL;
        fput(f);
        return error;
    }
    *filep = f;
    return 0;
}

struct vfsmount *
kern_mount(struct file_system_type *type)
{
	struct vfsmount *mnt = kzalloc(sizeof(*mnt) + sizeof(struct super_block) +
	    sizeof(struct pseudo_fs_context), GFP_KERNEL);
	if (mnt == NULL)
		return ERR_PTR(-ENOMEM);
	mnt->mnt_sb = (struct super_block *)(mnt + 1);
	mnt->lkpi_ctx = (struct pseudo_fs_context *)(mnt->mnt_sb + 1);
	struct fs_context fc = { .fs_private = mnt->lkpi_ctx };
	if (type->init_fs_context) {
		int error = type->init_fs_context(&fc);
		if (error) {
			kfree(mnt);
			return ERR_PTR(error);
		}
	}
	return mnt;
}

void
kern_unmount(struct vfsmount *mnt)
{
	if (!IS_ERR_OR_NULL(mnt))
		kfree(mnt);
}

int
simple_pin_fs(struct file_system_type *type, struct vfsmount **mount, int *count)
{
	if (*mount == NULL) {
		struct vfsmount *mnt = kern_mount(type);
		if (IS_ERR(mnt))
			return PTR_ERR(mnt);
		*mount = mnt;
	}
	++*count;
	return 0;
}

void
simple_release_fs(struct vfsmount **mount, int *count)
{
	if (--*count == 0) {
		kern_unmount(*mount);
		*mount = NULL;
	}
}

struct lkpi_shmem {
	struct lkpi_page_range range;
	void *map;
	struct page pages[];
};

static DEFINE_MUTEX(lkpi_shmem_lock);

static struct lkpi_shmem *
lkpi_shmem_get(struct inode *inode)
{
	mutex_lock(&lkpi_shmem_lock);
	struct lkpi_shmem *sh = inode->lkpi_shmem;
	if (sh == NULL) {
		unsigned long npages = LKPI_USER_PAGE_ALIGN(inode->i_size) >> PAGE_SHIFT;
		sh = kvzalloc(struct_size(sh, pages, npages), GFP_KERNEL);
		void *va = NULL, *map = NULL;
		void *md = sh && npages ? lkpi_darwin_shmem_alloc(npages << PAGE_SHIFT, &va, &map) : NULL;
		if (md == NULL) {
			kvfree(sh);
			mutex_unlock(&lkpi_shmem_lock);
			return NULL;
		}
		sh->range.va = va;
		sh->range.npages = npages;
		sh->range.pages = sh->pages;
		sh->range.md = md;
		sh->range.uncached = true;
		sh->range.pageable = true;
		sh->map = map;
		for (unsigned long i = 0; i < npages; i++) {
			struct page *pg = &sh->pages[i];
			pg->lkpi_va = (char *)va + (i << PAGE_SHIFT);
			pg->lkpi_pa = lkpi_darwin_md_phys(md, (u64)i << PAGE_SHIFT);
			pg->mapping = inode->i_mapping;
			pg->index = i;
			atomic_set(&pg->_refcount, 1);
		}
		lkpi_page_range_add(&sh->range);
		inode->lkpi_shmem = sh;
	}
	mutex_unlock(&lkpi_shmem_lock);
	return sh;
}

static void
lkpi_shmem_free(struct inode *inode)
{
	struct lkpi_shmem *sh = inode->lkpi_shmem;
	if (sh == NULL)
		return;
	inode->lkpi_shmem = NULL;
	lkpi_page_range_del(&sh->range);
	lkpi_darwin_shmem_free(sh->range.md, sh->map);
	kvfree(sh);
}

struct file *
shmem_file_setup(const char *name, loff_t size, unsigned long flags)
{
	struct inode *inode = alloc_anon_inode(NULL);
	if (IS_ERR(inode))
		return ERR_CAST(inode);
	inode->i_size = size;
	struct file *f = lkpi_file_alloc(NULL, O_RDWR);
	if (f == NULL) {
		iput(inode);
		return ERR_PTR(-ENOMEM);
	}
	f->lkpi->counted = false;
	atomic_dec(&lkpi_nfiles);
	f->f_inode = inode;
	f->f_mapping = inode->i_mapping;
	return f;
}

struct file *
shmem_file_setup_with_mnt(struct vfsmount *mnt, const char *name, loff_t size, unsigned long flags)
{
	return shmem_file_setup(name, size, flags);
}

struct folio *
shmem_read_folio_gfp(struct address_space *mapping, pgoff_t index, gfp_t gfp)
{
	struct inode *inode = mapping->host;
	if (inode == NULL || index >= PAGE_ALIGN(inode->i_size) >> PAGE_SHIFT)
		return ERR_PTR(-EINVAL);
	struct lkpi_shmem *sh = lkpi_shmem_get(inode);
	if (sh == NULL)
		return ERR_PTR(-ENOMEM);
	return page_folio(&sh->pages[index]);
}

void
check_move_unevictable_folios(struct folio_batch *fbatch)
{
}

void
__folio_batch_release(struct folio_batch *fbatch)
{
	fbatch->nr = 0;
}

void
unmap_mapping_range(struct address_space *mapping, loff_t const holebegin, loff_t const holelen, int even_cows)
{

}

void
gpud_files_fini(void)
{
    if (lkpi_shared_anon_inode) {
        iput(lkpi_shared_anon_inode);
        lkpi_shared_anon_inode = NULL;
    }
}
