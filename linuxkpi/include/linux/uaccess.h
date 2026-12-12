/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_UACCESS_H
#define _LKPI_LINUX_UACCESS_H
#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/sched.h>

unsigned long copy_from_user(void *to, const void __user *from, unsigned long n);
unsigned long copy_to_user(void __user *to, const void *from, unsigned long n);
#define __copy_from_user copy_from_user
#define __copy_to_user copy_to_user
#define raw_copy_from_user copy_from_user
#define raw_copy_to_user copy_to_user
unsigned long clear_user(void __user *to, unsigned long n);
long strncpy_from_user(char *dst, const char __user *src, long count);
long strnlen_user(const char __user *str, long n);
int lkpi_get_user(void *k, const void __user *u, size_t size);
int lkpi_put_user(const void *k, void __user *u, size_t size);
#define get_user(x, ptr) ({ __typeof__(*(ptr)) __gu_v; int __gu_e = lkpi_get_user(&__gu_v, (ptr), sizeof(*(ptr))); \
	(x) = __gu_e ? (__typeof__(*(ptr)))0 : __gu_v; __gu_e; })
#define put_user(x, ptr) ({ __typeof__(*(ptr)) __pu_v = (x); lkpi_put_user(&__pu_v, (ptr), sizeof(*(ptr))); })
#define __get_user get_user
#define __put_user put_user
#define access_ok(addr, size) true
#define user_access_begin(p, s) true
#define user_access_end() do { } while (0)
#define user_read_access_begin(p, s) true
#define user_read_access_end() do { } while (0)
#define user_write_access_begin(p, s) true
#define user_write_access_end() do { } while (0)
#define unsafe_get_user(x, p, e) do { if (get_user(x, p)) goto e; } while (0)
#define unsafe_put_user(x, p, e) do { if (put_user(x, p)) goto e; } while (0)
#define pagefault_disable() do { } while (0)
#define pagefault_enable() do { } while (0)
#define faulthandler_disabled() 0
static inline unsigned long copy_from_user_inatomic(void *to, const void __user *from, unsigned long n) { return copy_from_user(to, from, n); }
#define __copy_from_user_inatomic copy_from_user_inatomic
#define __copy_to_user_inatomic copy_to_user
static inline int check_zeroed_user(const void __user *from, size_t size) { return 1; }
static inline int copy_struct_from_user(void *dst, size_t ksize, const void __user *src, size_t usize)
{ size_t size = ksize < usize ? ksize : usize; if (usize < ksize) memset((char *)dst + size, 0, ksize - size);
  return copy_from_user(dst, src, size) ? -EFAULT : 0; }
#endif
