/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_KDEV_T_H
#define _LKPI_LINUX_KDEV_T_H
#define MINORBITS	20
#define MINORMASK	((1U << MINORBITS) - 1)
#define MAJOR(dev)	((unsigned int) ((dev) >> MINORBITS))
#define MINOR(dev)	((unsigned int) ((dev) & MINORMASK))
#define MKDEV(ma, mi)	(((ma) << MINORBITS) | (mi))
#define old_encode_dev(dev) ((MAJOR(dev) << 8) | MINOR(dev))
#define new_encode_dev(dev) (dev)
#define huge_encode_dev(dev) ((u64)(dev))
#endif
