/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_VIDEO_CMDLINE_H
#define _LKPI_VIDEO_CMDLINE_H
#include <linux/types.h>

const char *video_get_options(const char *name);
static inline bool __video_get_options(const char *name, const char **option, bool is_of)
{
	*option = video_get_options(name);
	return true;
}
#endif
