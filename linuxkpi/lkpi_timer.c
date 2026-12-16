/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/timer.h>
#include <linux/rbtree.h>
#include <linux/hrtimer.h>
#include <linux/kthread.h>
#include <linux/workqueue.h>
#include <linux/spinlock.h>
#include <linux/sched.h>
#include <linux/string.h>
#include <lkpi/darwin.h>

#include <lkpi/lkpi.h>

static DEFINE_SPINLOCK(lkpi_timer_lock);
static LIST_HEAD(lkpi_timers);
static struct rb_root timer_addresses = RB_ROOT;
static struct timer_list *lkpi_timer_running;
static struct task_struct *lkpi_timer_task;
static int lkpi_timer_event;
static int lkpi_timer_done_event;
static bool lkpi_timer_stopping;

static void hrtimer_fn(struct timer_list *t);

void
timer_init_key(struct timer_list *timer, void (*func)(struct timer_list *), unsigned int flags,
    const char *name, struct lock_class_key *key)
{
	timer->entry.next = NULL;
	timer->entry.prev = NULL;
	timer->function = func;
	timer->flags = flags;
}

static bool
timer_address_less(struct rb_node *a, const struct rb_node *b)
{
	return (uintptr_t)a < (uintptr_t)b;
}

static bool
timer_detach(struct timer_list *timer)
{
	if (timer->entry.next == NULL)
		return false;
	rb_erase(&timer->address_node, &timer_addresses);
	list_del(&timer->entry);
	timer->entry.next = NULL;
	return true;
}

static bool
lkpi_timer_arm_ns(struct timer_list *timer, u64 deadline)
{
	struct timer_list *t;
	spin_lock(&lkpi_timer_lock);
	bool was = timer_detach(timer);
	timer->deadline_ns = deadline;
	bool first = true;
	list_for_each_entry(t, &lkpi_timers, entry) {
		if (t->deadline_ns > deadline)
			break;
		first = false;
	}
	list_add_tail(&timer->entry, &t->entry);
	rb_add(&timer->address_node, &timer_addresses, timer_address_less);
	spin_unlock(&lkpi_timer_lock);
	if (first)
		lkpi_darwin_wakeup(&lkpi_timer_event, 0);
	return was;
}

int
mod_timer(struct timer_list *timer, unsigned long expires)
{
	timer->expires = expires;

	if ((long)(expires - jiffies) >= (long)(MAX_JIFFY_OFFSET / 2))
		return lkpi_timer_arm_ns(timer, U64_MAX / 2);
	return lkpi_timer_arm_ns(timer, (u64)expires * NSEC_PER_JIFFY);
}

int
timer_reduce(struct timer_list *timer, unsigned long expires)
{
	if (timer_pending(timer) && time_before_eq(timer->expires, expires))
		return 1;
	return mod_timer(timer, expires);
}

void
add_timer(struct timer_list *timer)
{
	mod_timer(timer, timer->expires);
}

int
timer_pending(const struct timer_list *timer)
{
	return READ_ONCE(timer->entry.next) != NULL;
}

int
timer_delete(struct timer_list *timer)
{
	spin_lock(&lkpi_timer_lock);
	bool was = timer_detach(timer);
	spin_unlock(&lkpi_timer_lock);
	return was;
}

int
timer_delete_sync(struct timer_list *timer)
{
	for (;;) {
		spin_lock(&lkpi_timer_lock);
		bool was = timer_detach(timer);
		bool running = lkpi_timer_running == timer && current != lkpi_timer_task;
		if (running)
			lkpi_darwin_prepare_wait(&lkpi_timer_done_event, LKPI_WAIT_UNINT, 0);
		spin_unlock(&lkpi_timer_lock);
		if (!running)
			return was;
		lkpi_darwin_block();
	}
}

int
timer_shutdown_sync(struct timer_list *timer)
{
	return timer_delete_sync(timer);
}

int
timer_shutdown(struct timer_list *timer)
{
	return timer_delete(timer);
}

static int
lkpi_timer_thread(void *arg)
{
	spin_lock(&lkpi_timer_lock);
	while (!lkpi_timer_stopping) {
		u64 now = lkpi_darwin_uptime_ns();
		struct timer_list *t = list_first_entry_or_null(&lkpi_timers, struct timer_list, entry);
		if (t == NULL || t->deadline_ns > now) {
			lkpi_darwin_prepare_wait(&lkpi_timer_event, LKPI_WAIT_UNINT, t ? t->deadline_ns : 0);
			spin_unlock(&lkpi_timer_lock);
			lkpi_darwin_block();
			spin_lock(&lkpi_timer_lock);
			continue;
		}
		timer_detach(t);
		lkpi_timer_running = t;
		spin_unlock(&lkpi_timer_lock);
		t->function(t);
		spin_lock(&lkpi_timer_lock);
		lkpi_timer_running = NULL;
		lkpi_darwin_wakeup(&lkpi_timer_done_event, 0);
	}
	spin_unlock(&lkpi_timer_lock);
	return 0;
}

int
lkpi_timer_init(void)
{
	lkpi_timer_stopping = false;
	lkpi_timer_task = lkpi_kthread_run_realtime(lkpi_timer_thread, NULL, "lkpi-timer");
	return IS_ERR(lkpi_timer_task) ? PTR_ERR(lkpi_timer_task) : 0;
}

static void
timer_describe(struct timer_list *t, char *buf, size_t size)
{
	void (*fn)(struct timer_list *) = READ_ONCE(t->function);
	void *inner = NULL;
	const char *what = NULL;
	if (fn == lkpi_delayed_work_timer_fn) {
		struct delayed_work *dwork = from_timer(dwork, t, timer);
		inner = dwork->work.func;
		what = "a delayed work's, whose function is";
	} else if (fn == kthread_delayed_work_timer_fn) {
		struct kthread_delayed_work *dwork = from_timer(dwork, t, timer);
		inner = dwork->work.func;
		what = "a kthread delayed work's, whose function is";
	} else if (fn == hrtimer_fn) {
		struct hrtimer *h = container_of(t, struct hrtimer, t);
		inner = h->function;
		what = "an hrtimer's, whose function is";
	}
	int n = snprintf(buf, size, "function %p", (void *)fn);
	if (inner && n > 0 && (size_t)n < size)
		snprintf(buf + n, size - n, " %s %p", what, inner);
}

void
lkpi_timer_free_check(const void *addr, size_t size)
{
	uintptr_t start = (uintptr_t)addr, end = start + size;
	for (;;) {
		struct timer_list *found = NULL;
		char what[160];
		spin_lock(&lkpi_timer_lock);
		struct rb_node *node = timer_addresses.rb_node;
		while (node) {
			struct timer_list *t = rb_entry(node, struct timer_list, address_node);
			if ((uintptr_t)t < start)
				node = node->rb_right;
			else if ((uintptr_t)t >= end)
				node = node->rb_left;
			else {
				found = t;
				timer_describe(found, what, sizeof(what));
				timer_detach(found);
				break;
			}
		}
		spin_unlock(&lkpi_timer_lock);
		if (found == NULL)
			return;
		WARN(1, "memory freed with a timer pending in it (%s): taken off first", what);
	}
}

int
lkpi_timer_pending_count(bool report)
{
	char what[4][128];
	s64 due[4];
	struct timer_list *t;
	int n = 0;
	u64 now = lkpi_darwin_uptime_ns();
	spin_lock(&lkpi_timer_lock);
	list_for_each_entry(t, &lkpi_timers, entry) {
		if (report && n < 4) {
			timer_describe(t, what[n], sizeof(what[n]));
			due[n] = (s64)(t->deadline_ns - now);
		}
		n++;
	}
	spin_unlock(&lkpi_timer_lock);
	for (int i = 0; report && i < n && i < 4; i++)
		pr_err("a timer still pending, due in %lld ms: %s\n", (long long)(due[i] / NSEC_PER_MSEC), what[i]);
	return n;
}

void
lkpi_timer_fini(void)
{
	if (lkpi_timer_pending_count(false) != 0) {
		pr_warn("timers still pending at unload: they never run\n");
		lkpi_timer_pending_count(true);
	}
	spin_lock(&lkpi_timer_lock);
	lkpi_timer_stopping = true;
	spin_unlock(&lkpi_timer_lock);
	lkpi_darwin_wakeup(&lkpi_timer_event, 0);
	kthread_stop(lkpi_timer_task);
	lkpi_timer_task = NULL;
}

static void
hrtimer_fn(struct timer_list *t)
{
	struct hrtimer *timer = container_of(t, struct hrtimer, t);
	WRITE_ONCE(timer->state, 2);
	enum hrtimer_restart r = timer->function(timer);
	if (r == HRTIMER_RESTART) {
		WRITE_ONCE(timer->state, 1);
		s64 delta = timer->node.expires - ktime_get();
		lkpi_timer_arm_ns(&timer->t, lkpi_darwin_uptime_ns() + (delta > 0 ? delta : 0));
	} else if (READ_ONCE(timer->state) == 2) {
		WRITE_ONCE(timer->state, 0);
	}
}

void
hrtimer_setup(struct hrtimer *timer, enum hrtimer_restart (*function)(struct hrtimer *),
    clockid_t clock_id, enum hrtimer_mode mode)
{
	memset(timer, 0, sizeof(*timer));
	timer_setup(&timer->t, hrtimer_fn, 0);
	timer->function = function;
}

void
hrtimer_init(struct hrtimer *timer, clockid_t which_clock, enum hrtimer_mode mode)
{
	hrtimer_setup(timer, NULL, which_clock, mode);
}

void
hrtimer_start_range_ns(struct hrtimer *timer, ktime_t tim, u64 range_ns, const enum hrtimer_mode mode)
{
	ktime_t now = ktime_get();
	if (mode & HRTIMER_MODE_REL)
		tim += now;
	timer->node.expires = tim;
	WRITE_ONCE(timer->state, 1);
	s64 delta = tim - now;
	lkpi_timer_arm_ns(&timer->t, lkpi_darwin_uptime_ns() + (delta > 0 ? delta : 0));
}

int
hrtimer_try_to_cancel(struct hrtimer *timer)
{
	if (lkpi_timer_running == &timer->t)
		return -1;
	int was = timer_delete(&timer->t);
	WRITE_ONCE(timer->state, 0);
	return was;
}

int
hrtimer_cancel(struct hrtimer *timer)
{
	int was = timer_delete_sync(&timer->t);
	WRITE_ONCE(timer->state, 0);
	return was;
}

bool
hrtimer_active(const struct hrtimer *timer)
{
	return READ_ONCE(timer->state) != 0;
}

u64
hrtimer_forward(struct hrtimer *timer, ktime_t now, ktime_t interval)
{
	u64 orun = 1;
	s64 delta = now - timer->node.expires;
	if (delta < 0)
		return 0;
	if (interval < 1)
		interval = 1;
	if (delta >= interval) {
		orun = delta / interval;
		timer->node.expires += orun * interval;
		if (timer->node.expires > now)
			return orun;
		orun++;
	}
	timer->node.expires += interval;
	return orun;
}
