/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_ADRENO_MAPS_H
#define LKPI_ADRENO_MAPS_H
#include <linux/types.h>
struct lkpi_adreno_maps;
struct page;
struct lkpi_adreno_maps *lkpi_adreno_maps_create(void);
int lkpi_adreno_maps_add(struct lkpi_adreno_maps *, u64 address, u64 length, struct page *);
void lkpi_adreno_maps_drop(struct lkpi_adreno_maps *, u64 address, u64 length);
void lkpi_adreno_maps_end(struct lkpi_adreno_maps *);
#endif
