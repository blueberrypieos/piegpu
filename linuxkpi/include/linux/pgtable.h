/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PGTABLE_H
#define _LKPI_LINUX_PGTABLE_H
#include <linux/types.h>
#define __pgprot(x) ((pgprot_t) { (x) })
#define pgprot_val(x) ((x).pgprot)
#define LKPI_PROT_CACHE_MASK	0xf00ULL
#define LKPI_PROT_DEFAULT	0x000ULL
#define LKPI_PROT_WC		0x100ULL
#define LKPI_PROT_NOCACHE	0x200ULL
#define LKPI_PROT_DEVICE	0x300ULL
#define PAGE_KERNEL		__pgprot(LKPI_PROT_DEFAULT)
#define PAGE_KERNEL_IO		__pgprot(LKPI_PROT_DEVICE)
#define PAGE_SHARED		__pgprot(LKPI_PROT_DEFAULT)
#define PAGE_READONLY		__pgprot(LKPI_PROT_DEFAULT)
#define pgprot_writecombine(p)	__pgprot((pgprot_val(p) & ~LKPI_PROT_CACHE_MASK) | LKPI_PROT_WC)
#define pgprot_noncached(p)	__pgprot((pgprot_val(p) & ~LKPI_PROT_CACHE_MASK) | LKPI_PROT_NOCACHE)
#define pgprot_device(p)	__pgprot((pgprot_val(p) & ~LKPI_PROT_CACHE_MASK) | LKPI_PROT_DEVICE)
#define pgprot_decrypted(p)	(p)
#define pgprot_dmacoherent(p)	pgprot_writecombine(p)
#endif
