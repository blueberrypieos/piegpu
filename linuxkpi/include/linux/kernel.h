/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_KERNEL_H
#define _LKPI_LINUX_KERNEL_H
#include <linux/stdarg.h>
#include <linux/align.h>
#include <linux/array_size.h>
#include <linux/limits.h>
#include <linux/linkage.h>
#include <linux/stddef.h>
#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/container_of.h>
#include <linux/bitops.h>
#include <linux/kstrtox.h>
#include <linux/log2.h>
#include <linux/math.h>
#include <linux/minmax.h>
#include <linux/typecheck.h>
#include <linux/panic.h>
#include <linux/printk.h>
#include <linux/build_bug.h>
#include <linux/sprintf.h>
#include <linux/static_call_types.h>
#include <linux/instruction_pointer.h>
#include <linux/util_macros.h>
#include <linux/wordpart.h>
#include <linux/bug.h>
#include <linux/sched_stubs.h>
#include <asm/byteorder.h>
#include <uapi/linux/kernel.h>

#define STACK_MAGIC	0xdeadbeef
#define REPEAT_BYTE(x)	((~0ul / 0xff) * (x))
#define READ		0
#define WRITE		1
#define PTR_IF(cond, ptr) ((cond) ? (ptr) : NULL)
#define u64_to_user_ptr(x) ((void __user *)(uintptr_t)(x))
#define TAINT_WARN 9
#define LOCKDEP_STILL_OK 0
#define hex_asc_lo(x)	"0123456789abcdef"[((x) & 0x0f)]
#define hex_asc_hi(x)	"0123456789abcdef"[((x) & 0xf0) >> 4]
int hex_to_bin(unsigned char ch);
char *bin2hex(char *dst, const void *src, size_t count);
int hex2bin(u8 *dst, const char *src, size_t count);
extern const char hex_asc[];
extern const char hex_asc_upper[];
static inline char *hex_byte_pack(char *buf, u8 byte) { *buf++ = hex_asc_hi(byte); *buf++ = hex_asc_lo(byte); return buf; }
#define trace_printk(fmt, ...) do { } while (0)
#define SYSTEM_RUNNING 2
#define system_state SYSTEM_RUNNING
static inline bool oops_in_progress_fn(void) { return false; }
#define oops_in_progress 0
#define _RET_IP_ ((unsigned long)__builtin_return_address(0))
#define _THIS_IP_ ({ __label__ __here; __here: (unsigned long)&&__here; })
#endif
