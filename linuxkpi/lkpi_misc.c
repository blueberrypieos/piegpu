/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/uaccess.h>
#include <linux/bitops.h>
#include <linux/i2c.h>
#include <linux/slab.h>
#include <drm/drm_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_connector.h>
#include <drm/drm_modes.h>
#include <drm/drm_file.h>
#include <drm/drm_utils.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>

struct drm_minor;
struct device *drm_sysfs_minor_alloc(struct drm_minor *minor);

static unsigned long
user_range(const void __user *p, unsigned long n)
{
	uintptr_t a = (uintptr_t)p;
	if ((a >> 63) == 0)
		return n;
	struct task_struct *t = current;
	uintptr_t b = (uintptr_t)t->lkpi_uarg;
	if (b == 0 || a < b || a - b >= t->lkpi_uarg_len)
		return 0;
	return min_t(unsigned long, n, t->lkpi_uarg_len - (a - b));
}

unsigned long
copy_from_user(void *to, const void __user *from, unsigned long n)
{
	if (n == 0)
		return 0;
	if (user_range(from, n) != n)
		return n;
	return lkpi_darwin_copyin((const void __force *)from, to, n) ? n : 0;
}

unsigned long
copy_to_user(void __user *to, const void *from, unsigned long n)
{
	if (n == 0)
		return 0;
	if (user_range(to, n) != n)
		return n;
	return lkpi_darwin_copyout(from, (void __force *)to, n) ? n : 0;
}

unsigned long
clear_user(void __user *to, unsigned long n)
{
	static const char zeroes[256];
	unsigned long done = 0;
	while (done < n) {
		unsigned long c = min_t(unsigned long, n - done, sizeof(zeroes));
		if (copy_to_user((char __user *)to + done, zeroes, c))
			return n - done;
		done += c;
	}
	return 0;
}

int
lkpi_get_user(void *k, const void __user *u, size_t size)
{
	return copy_from_user(k, u, size) ? -EFAULT : 0;
}

int
lkpi_put_user(const void *k, void __user *u, size_t size)
{
	return copy_to_user(u, k, size) ? -EFAULT : 0;
}

long
strncpy_from_user(char *dst, const char __user *src, long count)
{
	lkpi_size_t done = 0;
	if (count <= 0)
		return 0;

	unsigned long limit = user_range(src, (unsigned long)count);
	if (limit == 0)
		return -EFAULT;
	int error = lkpi_darwin_copyinstr((const void __force *)src, dst, limit, &done);
	if (error == 0)
		return done - 1;
	if (error == 63  )
		return limit == (unsigned long)count ? count : -EFAULT;
	return -EFAULT;
}

long
strnlen_user(const char __user *str, long n)
{
	char buf[256];
	long len = 0;
	while (len < n) {
		long c = min_t(long, n - len, sizeof(buf));
		if (copy_from_user(buf, str + len, 1))
			return 0;
		for (long i = 0; i < c; i++) {
			if (copy_from_user(buf, str + len + i, 1))
				return 0;
			if (buf[0] == '\0')
				return len + i + 1;
		}
		len += c;
	}
	return n + 1;
}

unsigned long
_find_next_bit(const unsigned long *addr, unsigned long size, unsigned long offset, bool invert)
{
	while (offset < size) {
		unsigned long w = addr[offset / BITS_PER_LONG];
		if (invert)
			w = ~w;
		w &= ~0UL << (offset % BITS_PER_LONG);
		if (w) {
			unsigned long r = (offset & ~(BITS_PER_LONG - 1)) + __ffs(w);
			return r < size ? r : size;
		}
		offset = (offset | (BITS_PER_LONG - 1)) + 1;
	}
	return size;
}

unsigned long
find_last_bit(const unsigned long *addr, unsigned long size)
{
	while (size) {
		size--;
		if (test_bit(size, addr))
			return size;
	}
	return 0;
}

int
__i2c_transfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num)
{
	const struct i2c_algorithm *algo = adap->algo;
	int (*xfer)(struct i2c_adapter *, struct i2c_msg *, int) = algo ? (algo->xfer ? algo->xfer : algo->master_xfer) : NULL;
	if (xfer == NULL)
		return -EOPNOTSUPP;
	int ret = -EAGAIN;
	for (int tries = 0; tries <= adap->retries; tries++) {
		ret = xfer(adap, msgs, num);
		if (ret != -EAGAIN)
			break;
	}
	return ret;
}

int
i2c_transfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num)
{
	rt_mutex_lock(&adap->bus_lock);
	int ret = __i2c_transfer(adap, msgs, num);
	rt_mutex_unlock(&adap->bus_lock);
	return ret;
}

static const unsigned char errno_map[] = {
	[EPERM] = 1, [ENOENT] = 2, [ESRCH] = 3, [EINTR] = 4, [EIO] = 5, [ENXIO] = 6,
	[E2BIG] = 7, [ENOEXEC] = 8, [EBADF] = 9, [ECHILD] = 10, [EAGAIN] = 35,
	[ENOMEM] = 12, [EACCES] = 13, [EFAULT] = 14, [ENOTBLK] = 15, [EBUSY] = 16,
	[EEXIST] = 17, [EXDEV] = 18, [ENODEV] = 19, [ENOTDIR] = 20, [EISDIR] = 21,
	[EINVAL] = 22, [ENFILE] = 23, [EMFILE] = 24, [ENOTTY] = 25, [ETXTBSY] = 26,
	[EFBIG] = 27, [ENOSPC] = 28, [ESPIPE] = 29, [EROFS] = 30, [EMLINK] = 31,
	[EPIPE] = 32, [EDOM] = 33, [ERANGE] = 34, [EDEADLK] = 11, [ENAMETOOLONG] = 63,
	[ENOLCK] = 77, [ENOSYS] = 78, [ENOTEMPTY] = 66, [ELOOP] = 62, [ENOMSG] = 91,
	[EIDRM] = 90, [ENODATA] = 96, [ETIME] = 101, [EPROTO] = 100, [EBADMSG] = 94,
	[EOVERFLOW] = 84, [EILSEQ] = 92, [EOPNOTSUPP] = 45, [ENOBUFS] = 55,
	[ETIMEDOUT] = 60, [EALREADY] = 37, [EINPROGRESS] = 36, [ECANCELED] = 89,
	[ESTALE] = 70,
};

int
lkpi_errno_to_bsd(int e)
{
	if (e < 0)
		e = -e;
	if (e == ERESTARTSYS || e == ERESTARTNOINTR || e == ERESTARTNOHAND)
		return 4;
	if (e == ENOTSUPP || e == ENOIOCTLCMD)
		return e == ENOIOCTLCMD ? 25 : 45;
	if (e == EPROBE_DEFER)
		return 6;
	if (e < (int)sizeof(errno_map) && errno_map[e])
		return errno_map[e];
	return e < 107 ? e : 5;
}

int
lkpi_errno_from_bsd(int e)
{
	int value = e < 0 ? -e : e;
	if (value == 0)
		return 0;
	int linux_errno = value == 102 ? EOPNOTSUPP : EIO;
	for (int i = 1; i < (int)sizeof(errno_map); i++)
		if (errno_map[i] == value) {
			linux_errno = i;
			break;
		}
	return e < 0 ? -linux_errno : linux_errno;
}

#define DRM_MAJOR 226

static void
drm_sysfs_release(struct device *dev)
{
	kfree(dev);
}

struct device *
drm_sysfs_minor_alloc(struct drm_minor *minor)
{
	struct device *kdev = kzalloc(sizeof(*kdev), GFP_KERNEL);
	if (kdev == NULL)
		return ERR_PTR(-ENOMEM);
	device_initialize(kdev);
	if (minor->type == DRM_MINOR_ACCEL) {
		kfree(kdev);
		return ERR_PTR(-ENODEV);
	}
	kdev->devt = MKDEV(DRM_MAJOR, minor->index);
	kdev->parent = minor->dev->dev;
	kdev->release = drm_sysfs_release;
	dev_set_drvdata(kdev, minor);
	if (minor->type == DRM_MINOR_RENDER)
		dev_set_name(kdev, "dri/renderD%d", minor->index);
	else
		dev_set_name(kdev, "dri/card%d", minor->index);
	return kdev;
}

unsigned int lkpi_devnode_card(struct device *dev);
unsigned int
lkpi_devnode_card(struct device *dev)
{
	if (MAJOR(dev->devt) != DRM_MAJOR || dev_get_drvdata(dev) == NULL)
		return MINOR(dev->devt) % 64;
	struct drm_minor *minor = dev_get_drvdata(dev);
	if (minor->type == DRM_MINOR_RENDER && minor->dev && minor->dev->primary)
		return minor->dev->primary->index;
	return minor->index % 64;
}

int drm_sysfs_init(void) { return 0; }
void drm_sysfs_destroy(void) { }
int drm_sysfs_connector_add(struct drm_connector *connector) { return 0; }
int drm_sysfs_connector_add_late(struct drm_connector *connector) { return 0; }
void drm_sysfs_connector_remove_early(struct drm_connector *connector) { }
void drm_sysfs_connector_remove(struct drm_connector *connector) { }
void drm_sysfs_lease_event(struct drm_device *dev) { }
void drm_sysfs_hotplug_event(struct drm_device *dev) { }
void drm_sysfs_connector_hotplug_event(struct drm_connector *connector) { }
void drm_sysfs_connector_property_event(struct drm_connector *connector, struct drm_property *property) { }

int
drm_get_panel_orientation_quirk(int width, int height)
{
	return DRM_MODE_PANEL_ORIENTATION_UNKNOWN;
}

#include <linux/mutex.h>
#include <video/cmdline.h>

#define VIDEO_OPTIONS	8

static DEFINE_MUTEX(video_lock);
static char video_options[VIDEO_OPTIONS][96];
static int video_noptions = -1;

static void
video_read_options(void)
{
	const char *p = lkpi_darwin_boot_args();
	video_noptions = 0;
	while (*p != '\0' && video_noptions < VIDEO_OPTIONS) {
		while (*p == ' ' || *p == '\t')
			p++;
		const char *end = p;
		while (*end != '\0' && *end != ' ' && *end != '\t')
			end++;
		size_t len = (size_t)(end - p);
		if (len > 6 && strncmp(p, "video=", 6) == 0) {
			len = min_t(size_t, len - 6, sizeof(video_options[0]) - 1);
			memcpy(video_options[video_noptions], p + 6, len);
			video_options[video_noptions][len] = '\0';
			video_noptions++;
		}
		p = end;
	}
}

const char *
video_get_options(const char *name)
{
	const char *options = NULL, *global = NULL;
	size_t name_len = name ? strlen(name) : 0;
	mutex_lock(&video_lock);
	if (video_noptions < 0)
		video_read_options();
	for (int i = 0; i < video_noptions && options == NULL; i++) {
		const char *o = video_options[i];
		const char *colon = strchr(o, ':');
		if (colon == NULL) {
			if (global == NULL)
				global = o;
		} else if (name_len && (size_t)(colon - o) == name_len && !strncmp(o, name, name_len)) {
			options = colon + 1;
		}
	}
	mutex_unlock(&video_lock);
	return options ? options : global;
}
const struct drm_display_mode *gpud_connector_fallback_mode(struct drm_connector *connector, int width, int height)
{
    const struct drm_display_mode *mode, *first = NULL;
    list_for_each_entry(mode, &connector->modes, head) {
        if (mode->status != MODE_OK) continue;
        if ((width && mode->hdisplay > width) || (height && mode->vdisplay > height)) continue;
        if (!first) { first=mode; continue; }
        bool preferred=!!(mode->type&DRM_MODE_TYPE_PREFERRED),old_preferred=!!(first->type&DRM_MODE_TYPE_PREFERRED);
        u64 area=(u64)mode->hdisplay*mode->vdisplay,old_area=(u64)first->hdisplay*first->vdisplay;
        unsigned int refresh=drm_mode_vrefresh(mode),old_refresh=drm_mode_vrefresh(first);
        bool smooth=refresh>=50,old_smooth=old_refresh>=50;
        if (preferred!=old_preferred ? preferred : smooth!=old_smooth ? smooth : area!=old_area ? area>old_area :
            refresh!=old_refresh ? refresh>old_refresh :
            mode->gpud_probe_order && (!first->gpud_probe_order || mode->gpud_probe_order<first->gpud_probe_order)) first=mode;
    }
    return first;
}
