/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_DRM_PROCESS_H
#define LKPI_DRM_PROCESS_H
struct drm_device;
struct drm_file;
int gpud_no_descriptors_ioctl(struct drm_device *, void *, struct drm_file *);
#endif
