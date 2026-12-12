/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_VGA_SWITCHEROO_H
#define _LKPI_LINUX_VGA_SWITCHEROO_H
#include <linux/fb.h>
struct pci_dev;
static inline void vga_switcheroo_process_delayed_switch(void) { }
static inline int vga_switcheroo_lock_ddc(struct pci_dev *pdev) { return -1; }
static inline int vga_switcheroo_unlock_ddc(struct pci_dev *pdev) { return -1; }
#endif
