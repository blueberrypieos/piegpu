/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#ifndef _PIEDRM_ASM_PAGE_H
#define _PIEDRM_ASM_PAGE_H

#ifndef PIEDRM_PAGE_SHIFT
#error PIEDRM_PAGE_SHIFT: the page shift of the kernel piedrm is built for
#endif
#if PIEDRM_PAGE_SHIFT != 12 && PIEDRM_PAGE_SHIFT != 14 && PIEDRM_PAGE_SHIFT != 16
#error PIEDRM_PAGE_SHIFT: 12, 14 or 16 (4K, 16K or 64K pages)
#endif

#define PAGE_SHIFT	PIEDRM_PAGE_SHIFT
#define PAGE_SIZE	(1UL << PAGE_SHIFT)
#define PAGE_MASK	(~(PAGE_SIZE - 1))

#define LKPI_USER_PAGE_SIZE	(PAGE_SIZE > 16384UL ? PAGE_SIZE : 16384UL)
#define LKPI_USER_PAGES		(LKPI_USER_PAGE_SIZE >> PAGE_SHIFT)
#define LKPI_USER_PAGE_ALIGN(addr)	(((addr) + LKPI_USER_PAGE_SIZE - 1) & ~(LKPI_USER_PAGE_SIZE - 1))

#ifndef __ASSEMBLY__
#include <linux/types.h>
#define PAGE_ALIGN(addr)	(((addr) + PAGE_SIZE - 1) & PAGE_MASK)
#define PAGE_ALIGN_DOWN(addr)	((addr) & PAGE_MASK)
#define PAGE_ALIGNED(addr)	((((unsigned long)(addr)) & (PAGE_SIZE - 1)) == 0)
#define offset_in_page(p)	((unsigned long)(p) & ~PAGE_MASK)
#define PFN_UP(x)		(((x) + PAGE_SIZE - 1) >> PAGE_SHIFT)
#define PFN_DOWN(x)		((x) >> PAGE_SHIFT)
#define PFN_PHYS(x)		((phys_addr_t)(x) << PAGE_SHIFT)
#define PHYS_PFN(x)		((unsigned long)((x) >> PAGE_SHIFT))
struct page;
phys_addr_t lkpi_virt_to_phys(const volatile void *x);
#define virt_to_phys(x) lkpi_virt_to_phys(x)
#define __pa(x) lkpi_virt_to_phys((void *)(x))
void *lkpi_phys_to_virt(phys_addr_t pa);
#define phys_to_virt(pa) lkpi_phys_to_virt(pa)
#define __va(pa) lkpi_phys_to_virt(pa)
#define clear_page(p) memset((p), 0, PAGE_SIZE)
#define copy_page(to, from) memcpy((to), (from), PAGE_SIZE)
#endif
#endif
