/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_PIE_PRIME_H
#define LKPI_PIE_PRIME_H
#include <linux/types.h>
struct drm_device;
struct drm_file;
struct drm_gem_object;
struct dma_buf;
struct dma_buf_attachment;
struct sg_table;
struct device;
typedef struct drm_gem_object *(*pie_prime_import_fn)(struct drm_device *,struct dma_buf *,u32);
typedef struct drm_gem_object *(*pie_prime_sg_fn)(struct drm_device *,struct dma_buf_attachment *,struct sg_table *,u32);
int drm_gem_prime_dmabuf_to_handle_with_import(struct drm_device *,struct drm_file *,struct dma_buf *,u32,pie_prime_import_fn,u32 *);
struct drm_gem_object *drm_gem_prime_import_dev_with_import(struct drm_device *,struct dma_buf *,struct device *,u32,pie_prime_sg_fn);
#endif
