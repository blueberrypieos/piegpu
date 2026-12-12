/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SCHED_H
#define _LKPI_LINUX_SCHED_H

#include <linux/types.h>
#include <linux/slab.h>
#include <linux/compiler.h>
#include <linux/atomic.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/pid.h>
#include <linux/rcupdate.h>
#include <linux/sched_stubs.h>
#include <linux/rbtree_types.h>
#include <lkpi/darwin.h>
#include <lkpi/file.h>
#include <asm/processor.h>

#define TASK_RUNNING		0x0000
#define TASK_INTERRUPTIBLE	0x0001
#define TASK_UNINTERRUPTIBLE	0x0002
#define __TASK_STOPPED		0x0004
#define __TASK_TRACED		0x0008
#define TASK_PARKED		0x0040
#define TASK_DEAD		0x0080
#define TASK_WAKEKILL		0x0100
#define TASK_WAKING		0x0200
#define TASK_NOLOAD		0x0400
#define TASK_NEW		0x0800
#define TASK_FREEZABLE		0x2000
#define TASK_KILLABLE		(TASK_WAKEKILL | TASK_UNINTERRUPTIBLE)
#define TASK_IDLE		(TASK_UNINTERRUPTIBLE | TASK_NOLOAD)
#define TASK_NORMAL		(TASK_INTERRUPTIBLE | TASK_UNINTERRUPTIBLE)
#define TASK_COMM_LEN		16
#define PF_KTHREAD		0x00200000
#define PF_MEMALLOC		0x00000800
#define PF_EXITING		0x00000004
#define MAX_SCHEDULE_TIMEOUT	LONG_MAX
#ifndef SIGKILL
#define SIGKILL			9
#endif
#define MAX_RT_PRIO		100
#define MAX_PRIO		140

struct mm_struct;
struct kthread;
struct task_struct {
	volatile unsigned int __state;
	unsigned int flags;
	void *thread;
	pid_t pid, tgid;
	char comm[TASK_COMM_LEN];
	struct mm_struct *mm;
	struct kthread *kthread;
	struct task_struct *group_leader;
	int prio;
	int exit_code;
	unsigned int rcu_nesting;
	void *lkpi_next;
	void *lkpi_worker;

	const void *lkpi_uarg;
	unsigned long lkpi_uarg_len;

	int lkpi_intr;

	unsigned int lkpi_depth;

	struct lkpi_restart lkpi_restart;

	u64 lkpi_tid;
};
#define LKPI_INTR_SIGNAL	1
#define LKPI_INTR_KILL		2

#include <asm/current.h>

#define __set_current_state(s) WRITE_ONCE(current->__state, (s))
#define set_current_state(s) do { WRITE_ONCE(current->__state, (s)); smp_mb(); } while (0)
#define set_special_state(s) set_current_state(s)
#define get_current_state() READ_ONCE(current->__state)
#define task_is_running(t) (READ_ONCE((t)->__state) == TASK_RUNNING)

void schedule(void);
long schedule_timeout(long timeout);
long schedule_timeout_interruptible(long timeout);
long schedule_timeout_killable(long timeout);
long schedule_timeout_uninterruptible(long timeout);
long io_schedule_timeout(long timeout);
#define io_schedule() schedule()
#define yield() lkpi_yield()
void lkpi_yield(void);
int wake_up_process(struct task_struct *tsk);
int wake_up_state(struct task_struct *tsk, unsigned int state);
int signal_pending(struct task_struct *p);
int fatal_signal_pending(struct task_struct *p);
static inline int signal_pending_state(unsigned int state, struct task_struct *p)
{
	if (!(state & (TASK_INTERRUPTIBLE | TASK_WAKEKILL)) || !signal_pending(p))
		return 0;
	return (state & TASK_INTERRUPTIBLE) || fatal_signal_pending(p);
}

static inline int lkpi_wait_mode(unsigned int state)
{
	return (state & TASK_INTERRUPTIBLE) ? LKPI_WAIT_SIGNAL :
	    (state & TASK_WAKEKILL) ? LKPI_WAIT_KILLABLE : LKPI_WAIT_UNINT;
}
void lkpi_task_interrupted(int mode);
#define get_task_struct(t) (t)
#define put_task_struct(t) do { (void)(t); } while (0)
static inline pid_t task_pid_nr(struct task_struct *t) { return t->pid; }
static inline pid_t task_tgid_nr(struct task_struct *t) { return t->tgid; }
static inline pid_t task_pid_vnr(struct task_struct *t) { return t->pid; }
static inline pid_t task_tgid_vnr(struct task_struct *t) { return t->tgid; }
#define task_pid(t) lkpi_find_pid((t)->pid)
#define task_tgid(t) lkpi_find_pid((t)->tgid)
#define get_task_comm(buf, tsk) strscpy(buf, (tsk)->comm, sizeof(buf))
#define __get_task_comm(buf, len, tsk) strscpy(buf, (tsk)->comm, len)
#define set_user_nice(t, n) do { } while (0)
#define sched_set_fifo(t) do { } while (0)
#define sched_set_fifo_low(t) do { } while (0)
#define sched_set_normal(t, n) do { } while (0)
#define task_nice(t) 0
#define cpu_relax_lowlatency() cpu_relax()
#define need_resched() 0
#define tsk_is_oom_victim(t) 0
#define sched_annotate_sleep() do { } while (0)
#define in_compat_syscall() 0
static inline int smp_processor_id_fn(void) { return 0; }
#endif
