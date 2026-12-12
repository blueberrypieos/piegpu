/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PAGEVEC_H
#define _LKPI_LINUX_PAGEVEC_H
#include <linux/types.h>
#define PAGEVEC_SIZE 31
struct folio;
struct folio_batch {
	unsigned char nr;
	struct folio *folios[PAGEVEC_SIZE];
};
static inline void folio_batch_init(struct folio_batch *fbatch) { fbatch->nr = 0; }
static inline unsigned int folio_batch_count(struct folio_batch *fbatch) { return fbatch->nr; }
static inline unsigned folio_batch_add(struct folio_batch *fbatch, struct folio *folio)
{ fbatch->folios[fbatch->nr++] = folio; return PAGEVEC_SIZE - fbatch->nr; }
void check_move_unevictable_folios(struct folio_batch *fbatch);
void __folio_batch_release(struct folio_batch *fbatch);
static inline void folio_batch_release(struct folio_batch *fbatch) { if (folio_batch_count(fbatch)) __folio_batch_release(fbatch); }
#endif
