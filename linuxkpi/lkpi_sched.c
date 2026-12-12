/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/wait.h>
#include <linux/completion.h>
#include <linux/semaphore.h>
#include <linux/jiffies.h>
#include <linux/ktime.h>
#include <linux/delay.h>
#include <linux/capability.h>
#include <linux/slab.h>
#include <linux/hash.h>
#include <linux/smp.h>
#include <linux/poll.h>
#include <lkpi/darwin.h>

#define LKPI_TASK_HASH 64
static struct task_struct *lkpi_tasks[LKPI_TASK_HASH];
static _Thread_local struct task_struct *process_task;
static DEFINE_SPINLOCK(lkpi_tasks_lock);

static unsigned int
task_bucket(void *thread)
{
	return hash_ptr(thread, 6);
}

void
lkpi_task_register(struct task_struct *t)
{
	unsigned int b = task_bucket(t->thread);
	spin_lock(&lkpi_tasks_lock);
	struct task_struct **pp = &lkpi_tasks[b];
	while (*pp && (*pp)->thread != t->thread)
		pp = (struct task_struct **)&(*pp)->lkpi_next;
	if (*pp)
		panic("pie-gpud: two Linux tasks registered for one pthread");
	process_task = t;
	t->lkpi_next = lkpi_tasks[b];
	lkpi_tasks[b] = t;
	spin_unlock(&lkpi_tasks_lock);
}

void
lkpi_task_unregister(struct task_struct *t)
{
	unsigned int b = task_bucket(t->thread);
	if (process_task == t)
		process_task = NULL;
	spin_lock(&lkpi_tasks_lock);
	for (struct task_struct **pp = &lkpi_tasks[b]; *pp; pp = (struct task_struct **)&(*pp)->lkpi_next)
		if (*pp == t) {
			*pp = t->lkpi_next;
			break;
		}
	spin_unlock(&lkpi_tasks_lock);
}

struct task_struct *
lkpi_current(void)
{
    struct task_struct *t = process_task;
    if (t == NULL) {
        t = lkpi_darwin_malloc(sizeof(*t), 1);
        if (t == NULL)
            panic("pie-gpud: no memory for a task_struct");
        t->thread = lkpi_darwin_current_thread();
        t->__state = TASK_RUNNING;
        t->group_leader = t;
        lkpi_task_register(t);
    }
	if (!t->kthread) {

		pid_t pid = lkpi_darwin_pid();
		u64 tid = lkpi_darwin_thread_id();
		if (pid != t->pid || tid != t->lkpi_tid) {

			t->lkpi_intr = 0;
			t->lkpi_depth = 0;
			t->lkpi_restart.file = NULL;
			t->lkpi_restart.keep = 0;
			t->lkpi_tid = tid;
		}
		t->pid = t->tgid = pid;
		lkpi_darwin_procname(t->comm, sizeof(t->comm));

		if (lkpi_darwin_exiting())
			t->flags |= PF_EXITING;
		else
			t->flags &= ~PF_EXITING;
	}
	return t;
}

void
lkpi_task_enter(void)
{
	struct task_struct *t = current;
	if (t->lkpi_depth++ == 0)
		t->lkpi_intr = 0;
}

void
lkpi_task_leave(void)
{
	struct task_struct *t = current;
	if (t->lkpi_depth == 0) {
		pr_err("lkpi_task_leave without lkpi_task_enter\n");
		return;
	}
	if (--t->lkpi_depth == 0) {
		t->lkpi_intr = 0;
		if (!t->lkpi_restart.keep)
			t->lkpi_restart.file = NULL;
		t->lkpi_restart.keep = 0;
	}
}

struct lkpi_restart *
lkpi_task_restart(void)
{
	return &current->lkpi_restart;
}

void
lkpi_task_interrupted(int mode)
{
	struct task_struct *t = current;
	if (mode == LKPI_WAIT_KILLABLE || lkpi_darwin_exiting())
		t->lkpi_intr = LKPI_INTR_KILL;
	else if (t->lkpi_intr == 0)
		t->lkpi_intr = LKPI_INTR_SIGNAL;
}

void
gpud_task_thread_exit(void)
{
    struct task_struct *t = process_task;
    if (!t)
        return;
    lkpi_task_unregister(t);
    if (!t->kthread)
        lkpi_darwin_free(t, sizeof(*t));
}

void
lkpi_tasks_fini(void)
{
    process_task = NULL;
	spin_lock(&lkpi_tasks_lock);
	for (int b = 0; b < LKPI_TASK_HASH; b++) {
		struct task_struct *t = lkpi_tasks[b];
		while (t) {
			struct task_struct *n = t->lkpi_next;
			if (!t->kthread)
				lkpi_darwin_free(t, sizeof(*t));
			t = n;
		}
		lkpi_tasks[b] = NULL;
	}
	spin_unlock(&lkpi_tasks_lock);
}

int
wake_up_state(struct task_struct *p, unsigned int state)
{
	unsigned int s = READ_ONCE(p->__state);
	do {
		if (!(s & state))
			return 0;
	} while (!__atomic_compare_exchange_n(&p->__state, &s, TASK_RUNNING, false,
	    __ATOMIC_SEQ_CST, __ATOMIC_RELAXED));
	lkpi_darwin_wakeup(p, 0);
	return 1;
}

int
wake_up_process(struct task_struct *p)
{
	return wake_up_state(p, TASK_NORMAL);
}

int
signal_pending(struct task_struct *p)
{
	if (p != current)
		return 0;
	return p->lkpi_intr != 0 || lkpi_darwin_signal_pending();
}

int
fatal_signal_pending(struct task_struct *p)
{
	if (p != current)
		return 0;
	return p->lkpi_intr == LKPI_INTR_KILL || lkpi_darwin_fatal_signal_pending();
}

static u64
lkpi_deadline(long timeout)
{
	if (timeout == MAX_SCHEDULE_TIMEOUT || timeout < 0)
		return 0;
	return lkpi_darwin_uptime_ns() + (u64)timeout * NSEC_PER_JIFFY;
}

long
schedule_timeout(long timeout)
{
	struct task_struct *t = current;
	unsigned int state = READ_ONCE(t->__state);
	u64 deadline = lkpi_deadline(timeout);

	if (timeout == 0) {
		__set_current_state(TASK_RUNNING);
		return 0;
	}
	int mode = lkpi_wait_mode(state);
	lkpi_darwin_prepare_wait(t, mode, deadline);
	if (READ_ONCE(t->__state) == TASK_RUNNING)
		lkpi_darwin_wakeup(t, 0);
	if (lkpi_darwin_block() == 2)
		lkpi_task_interrupted(mode);
	__set_current_state(TASK_RUNNING);
	if (deadline == 0)
		return MAX_SCHEDULE_TIMEOUT;
	u64 now = lkpi_darwin_uptime_ns();
	if (now >= deadline)
		return 0;
	long left = (deadline - now + NSEC_PER_JIFFY - 1) / NSEC_PER_JIFFY;
	return left > 0 ? left : 1;
}

void
schedule(void)
{
	schedule_timeout(MAX_SCHEDULE_TIMEOUT);
}

long
schedule_timeout_interruptible(long timeout)
{
	__set_current_state(TASK_INTERRUPTIBLE);
	return schedule_timeout(timeout);
}

long
schedule_timeout_killable(long timeout)
{
	__set_current_state(TASK_KILLABLE);
	return schedule_timeout(timeout);
}

long
schedule_timeout_uninterruptible(long timeout)
{
	__set_current_state(TASK_UNINTERRUPTIBLE);
	return schedule_timeout(timeout);
}

long
io_schedule_timeout(long timeout)
{
	return schedule_timeout(timeout);
}

void
lkpi_yield(void)
{
	lkpi_darwin_yield();
}

int
lkpi_cond_resched(void)
{
	return 0;
}

int
lkpi_cpu_id(void)
{
	return lkpi_darwin_cpu();
}

bool
capable(int cap)
{
	return lkpi_darwin_suser();
}

void
__init_waitqueue_head(struct wait_queue_head *wq_head, const char *name, struct lock_class_key *key)
{
	spin_lock_init(&wq_head->lock);
	INIT_LIST_HEAD(&wq_head->head);
}

void
add_wait_queue(struct wait_queue_head *wq_head, struct wait_queue_entry *wq_entry)
{
	unsigned long flags;
	wq_entry->flags &= ~WQ_FLAG_EXCLUSIVE;
	spin_lock_irqsave(&wq_head->lock, flags);
	list_add(&wq_entry->entry, &wq_head->head);
	spin_unlock_irqrestore(&wq_head->lock, flags);
}

void
add_wait_queue_exclusive(struct wait_queue_head *wq_head, struct wait_queue_entry *wq_entry)
{
	unsigned long flags;
	wq_entry->flags |= WQ_FLAG_EXCLUSIVE;
	spin_lock_irqsave(&wq_head->lock, flags);
	list_add_tail(&wq_entry->entry, &wq_head->head);
	spin_unlock_irqrestore(&wq_head->lock, flags);
}

void
remove_wait_queue(struct wait_queue_head *wq_head, struct wait_queue_entry *wq_entry)
{
	unsigned long flags;
	spin_lock_irqsave(&wq_head->lock, flags);
	list_del(&wq_entry->entry);
	spin_unlock_irqrestore(&wq_head->lock, flags);
}

static int
__wake_up_common(struct wait_queue_head *wq_head, unsigned int mode, int nr_exclusive, int wake_flags, void *key)
{
	struct wait_queue_entry *curr, *next;
	list_for_each_entry_safe(curr, next, &wq_head->head, entry) {
		unsigned flags = curr->flags;
		int ret = curr->func(curr, mode, wake_flags, key);
		if (ret < 0)
			break;
		if (ret && (flags & WQ_FLAG_EXCLUSIVE) && !--nr_exclusive)
			break;
	}
	return nr_exclusive;
}

int
__wake_up(struct wait_queue_head *wq_head, unsigned int mode, int nr_exclusive, void *key)
{
	unsigned long flags;
	spin_lock_irqsave(&wq_head->lock, flags);
	int remaining = __wake_up_common(wq_head, mode, nr_exclusive, 0, key);
	spin_unlock_irqrestore(&wq_head->lock, flags);
	return nr_exclusive - remaining;
}

void
__wake_up_on_current_cpu(struct wait_queue_head *wq_head, unsigned int mode, void *key)
{
	__wake_up(wq_head, mode, 1, key);
}

void
__wake_up_locked(struct wait_queue_head *wq_head, unsigned int mode, int nr)
{
	__wake_up_common(wq_head, mode, nr, 0, NULL);
}

void
__wake_up_locked_key(struct wait_queue_head *wq_head, unsigned int mode, void *key)
{
	__wake_up_common(wq_head, mode, 1, 0, key);
}

void
__wake_up_sync_key(struct wait_queue_head *wq_head, unsigned int mode, void *key)
{
	__wake_up(wq_head, mode, 1, key);
}

void
__wake_up_locked_sync_key(struct wait_queue_head *wq_head, unsigned int mode, void *key)
{
	__wake_up_common(wq_head, mode, 1, 0, key);
}

void
__wake_up_sync(struct wait_queue_head *wq_head, unsigned int mode)
{
	__wake_up(wq_head, mode, 1, NULL);
}

void
__wake_up_pollfree(struct wait_queue_head *wq_head)
{
	__wake_up(wq_head, TASK_NORMAL, 0, (void *)(uintptr_t)(POLLHUP | POLLFREE));
}

void
init_wait_entry(struct wait_queue_entry *wq_entry, int flags)
{
	wq_entry->flags = flags;
	wq_entry->private = current;
	wq_entry->func = autoremove_wake_function;
	INIT_LIST_HEAD(&wq_entry->entry);
}

void
prepare_to_wait(struct wait_queue_head *wq_head, struct wait_queue_entry *wq_entry, int state)
{
	unsigned long flags;
	wq_entry->flags &= ~WQ_FLAG_EXCLUSIVE;
	spin_lock_irqsave(&wq_head->lock, flags);
	if (list_empty(&wq_entry->entry))
		list_add(&wq_entry->entry, &wq_head->head);
	set_current_state(state);
	spin_unlock_irqrestore(&wq_head->lock, flags);
}

bool
prepare_to_wait_exclusive(struct wait_queue_head *wq_head, struct wait_queue_entry *wq_entry, int state)
{
	unsigned long flags;
	bool was_empty = false;
	wq_entry->flags |= WQ_FLAG_EXCLUSIVE;
	spin_lock_irqsave(&wq_head->lock, flags);
	if (list_empty(&wq_entry->entry)) {
		was_empty = list_empty(&wq_head->head);
		list_add_tail(&wq_entry->entry, &wq_head->head);
	}
	set_current_state(state);
	spin_unlock_irqrestore(&wq_head->lock, flags);
	return was_empty;
}

long
prepare_to_wait_event(struct wait_queue_head *wq_head, struct wait_queue_entry *wq_entry, int state)
{
	unsigned long flags;
	long ret = 0;
	spin_lock_irqsave(&wq_head->lock, flags);
	if (signal_pending_state(state, current)) {
		list_del_init(&wq_entry->entry);
		ret = -ERESTARTSYS;
	} else {
		if (list_empty(&wq_entry->entry)) {
			if (wq_entry->flags & WQ_FLAG_EXCLUSIVE)
				list_add_tail(&wq_entry->entry, &wq_head->head);
			else
				list_add(&wq_entry->entry, &wq_head->head);
		}
		set_current_state(state);
	}
	spin_unlock_irqrestore(&wq_head->lock, flags);
	return ret;
}

void
finish_wait(struct wait_queue_head *wq_head, struct wait_queue_entry *wq_entry)
{
	unsigned long flags;
	__set_current_state(TASK_RUNNING);
	if (!list_empty_careful(&wq_entry->entry)) {
		spin_lock_irqsave(&wq_head->lock, flags);
		list_del_init(&wq_entry->entry);
		spin_unlock_irqrestore(&wq_head->lock, flags);
	}
}

int
default_wake_function(struct wait_queue_entry *curr, unsigned mode, int wake_flags, void *key)
{
	return wake_up_state(curr->private, mode);
}

int
autoremove_wake_function(struct wait_queue_entry *wq_entry, unsigned mode, int sync, void *key)
{
	int ret = default_wake_function(wq_entry, mode, sync, key);
	if (ret)
		list_del_init_careful(&wq_entry->entry);
	return ret;
}

long
wait_woken(struct wait_queue_entry *wq_entry, unsigned mode, long timeout)
{
	set_current_state(mode);
	if (!(wq_entry->flags & WQ_FLAG_WOKEN) && !signal_pending_state(mode, current))
		timeout = schedule_timeout(timeout);
	__set_current_state(TASK_RUNNING);
	smp_store_mb(wq_entry->flags, wq_entry->flags & ~WQ_FLAG_WOKEN);
	return timeout;
}

int
woken_wake_function(struct wait_queue_entry *wq_entry, unsigned mode, int sync, void *key)
{
	smp_mb();
	wq_entry->flags |= WQ_FLAG_WOKEN;
	return default_wake_function(wq_entry, mode, sync, key);
}

void
complete(struct completion *x)
{
	unsigned long flags;
	spin_lock_irqsave(&x->wait.lock, flags);
	if (x->done != UINT_MAX)
		x->done++;
	__wake_up_locked(&x->wait, TASK_NORMAL, 1);
	spin_unlock_irqrestore(&x->wait.lock, flags);
}

void
complete_all(struct completion *x)
{
	unsigned long flags;
	spin_lock_irqsave(&x->wait.lock, flags);
	x->done = UINT_MAX;
	__wake_up_locked(&x->wait, TASK_NORMAL, 0);
	spin_unlock_irqrestore(&x->wait.lock, flags);
}

static long
wait_for_common(struct completion *x, long timeout, int state)
{
	spin_lock(&x->wait.lock);
	if (!x->done) {
		DECLARE_WAITQUEUE(wait, current);
		wait.flags |= WQ_FLAG_EXCLUSIVE;
		list_add_tail(&wait.entry, &x->wait.head);
		do {
			if (signal_pending_state(state, current)) {
				timeout = -ERESTARTSYS;
				break;
			}
			__set_current_state(state);
			spin_unlock(&x->wait.lock);
			timeout = schedule_timeout(timeout);
			spin_lock(&x->wait.lock);
		} while (!x->done && timeout);
		list_del(&wait.entry);
		if (!x->done) {
			spin_unlock(&x->wait.lock);
			return timeout;
		}
	}
	if (x->done != UINT_MAX)
		x->done--;
	spin_unlock(&x->wait.lock);
	return timeout ?: 1;
}

void
wait_for_completion(struct completion *x)
{
	wait_for_common(x, MAX_SCHEDULE_TIMEOUT, TASK_UNINTERRUPTIBLE);
}

unsigned long
wait_for_completion_timeout(struct completion *x, unsigned long timeout)
{
	return wait_for_common(x, timeout, TASK_UNINTERRUPTIBLE);
}

int
wait_for_completion_interruptible(struct completion *x)
{
	long t = wait_for_common(x, MAX_SCHEDULE_TIMEOUT, TASK_INTERRUPTIBLE);
	return t == -ERESTARTSYS ? t : 0;
}

long
wait_for_completion_interruptible_timeout(struct completion *x, unsigned long timeout)
{
	return wait_for_common(x, timeout, TASK_INTERRUPTIBLE);
}

int
wait_for_completion_killable(struct completion *x)
{
	long t = wait_for_common(x, MAX_SCHEDULE_TIMEOUT, TASK_KILLABLE);
	return t == -ERESTARTSYS ? t : 0;
}

long
wait_for_completion_killable_timeout(struct completion *x, unsigned long timeout)
{
	return wait_for_common(x, timeout, TASK_KILLABLE);
}

bool
try_wait_for_completion(struct completion *x)
{
	bool ret = true;
	if (!READ_ONCE(x->done))
		return false;
	spin_lock(&x->wait.lock);
	if (!x->done)
		ret = false;
	else if (x->done != UINT_MAX)
		x->done--;
	spin_unlock(&x->wait.lock);
	return ret;
}

bool
completion_done(struct completion *x)
{
	return READ_ONCE(x->done) != 0;
}

void
sema_init(struct semaphore *sem, int val)
{
	spin_lock_init(&sem->lock);
	sem->count = val;
	init_waitqueue_head(&sem->wait);
}

static int
down_common(struct semaphore *sem, int state, long timeout)
{
	for (;;) {
		spin_lock(&sem->lock);
		if (sem->count > 0) {
			sem->count--;
			spin_unlock(&sem->lock);
			return 0;
		}
		spin_unlock(&sem->lock);
		long r = state == TASK_UNINTERRUPTIBLE ?
		    wait_event_timeout(sem->wait, READ_ONCE(sem->count) > 0, timeout) :
		    wait_event_interruptible_timeout(sem->wait, READ_ONCE(sem->count) > 0, timeout);
		if (r < 0)
			return -EINTR;
		if (r == 0 && timeout != MAX_SCHEDULE_TIMEOUT)
			return -ETIME;
	}
}

void down(struct semaphore *sem) { down_common(sem, TASK_UNINTERRUPTIBLE, MAX_SCHEDULE_TIMEOUT); }
int down_interruptible(struct semaphore *sem) { return down_common(sem, TASK_INTERRUPTIBLE, MAX_SCHEDULE_TIMEOUT); }
int down_timeout(struct semaphore *sem, long jiffies) { return down_common(sem, TASK_UNINTERRUPTIBLE, jiffies); }

int
down_trylock(struct semaphore *sem)
{
	int r = 1;
	spin_lock(&sem->lock);
	if (sem->count > 0) {
		sem->count--;
		r = 0;
	}
	spin_unlock(&sem->lock);
	return r;
}

void
up(struct semaphore *sem)
{
	spin_lock(&sem->lock);
	sem->count++;
	spin_unlock(&sem->lock);
	wake_up(&sem->wait);
}

unsigned long
lkpi_jiffies(void)
{
	return lkpi_darwin_uptime_ns() / NSEC_PER_JIFFY;
}

ktime_t
ktime_get(void)
{
	return lkpi_darwin_monotonic_ns();
}

ktime_t
ktime_get_raw(void)
{
	return lkpi_darwin_uptime_ns();
}

ktime_t
ktime_get_real(void)
{
	return lkpi_darwin_realtime_ns();
}

void
lkpi_udelay(unsigned long usecs)
{
	lkpi_darwin_delay_us(usecs);
}

static void
lkpi_sleep_ns(u64 ns, bool interruptible)
{
	static int lkpi_sleep_event;
	int mode = interruptible ? LKPI_WAIT_SIGNAL : LKPI_WAIT_UNINT;
	lkpi_darwin_prepare_wait(&lkpi_sleep_event, mode, lkpi_darwin_uptime_ns() + ns);
	if (lkpi_darwin_block() == 2)
		lkpi_task_interrupted(mode);
}

void
lkpi_msleep(unsigned int msecs)
{
	u64 end = lkpi_darwin_uptime_ns() + (u64)msecs * NSEC_PER_MSEC;
	u64 now;
	while ((now = lkpi_darwin_uptime_ns()) < end)
		lkpi_sleep_ns(end - now, false);
}

unsigned long
msleep_interruptible(unsigned int msecs)
{
	u64 end = lkpi_darwin_uptime_ns() + (u64)msecs * NSEC_PER_MSEC;
	lkpi_sleep_ns((u64)msecs * NSEC_PER_MSEC, true);
	u64 now = lkpi_darwin_uptime_ns();
	return now >= end ? 0 : (end - now) / NSEC_PER_MSEC;
}

void
usleep_range_state(unsigned long min, unsigned long max, unsigned int state)
{
	if (min < 10) {
		lkpi_darwin_delay_us(min);
		return;
	}
	lkpi_sleep_ns((u64)min * NSEC_PER_USEC, false);
}
