/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_FB_H
#define _LKPI_LINUX_FB_H
#include <linux/types.h>
#include <uapi/linux/fb.h>

struct fb_info;
#define KHZ2PICOS(a) (1000000000UL / (a))
#define PICOS2KHZ(a) (1000000000UL / (a))
#endif
