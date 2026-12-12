/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PID_H
#define _LKPI_LINUX_PID_H
#include <linux/types.h>

struct pid;
static inline struct pid *lkpi_find_pid(pid_t nr) { return (struct pid *)(uintptr_t)(nr + 1); }
static inline pid_t pid_nr(struct pid *pid) { return pid ? (pid_t)((uintptr_t)pid - 1) : 0; }
static inline pid_t pid_vnr(struct pid *pid) { return pid_nr(pid); }
#define get_pid(p) (p)
#define put_pid(p) do { (void)(p); } while (0)
#define pid_task(pid, type) ((struct task_struct *)NULL)
#define get_pid_task(pid, type) ((struct task_struct *)NULL)
#define find_vpid(nr) lkpi_find_pid(nr)
#define find_get_pid(nr) lkpi_find_pid(nr)
enum pid_type { PIDTYPE_PID, PIDTYPE_TGID, PIDTYPE_PGID, PIDTYPE_SID, PIDTYPE_MAX };
#endif
