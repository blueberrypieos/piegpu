/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/workqueue.h>
#include <linux/irq_work.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/sched.h>
#include <linux/wait.h>
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/rcupdate.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>

void lkpi_task_register(struct task_struct *t);
void lkpi_task_unregister(struct task_struct *t);

struct kthread {
	int (*threadfn)(void *);
	void *data;
	bool should_stop, should_park, parked;
	int result;
	struct completion exited;
	struct completion parked_done;
	struct task_struct *task;
};

static void
kthread_main(void *arg)
{
	struct task_struct *t = arg;
	struct kthread *k = t->kthread;
	t->thread = lkpi_darwin_current_thread();
	lkpi_task_register(t);

	schedule();
	if (!READ_ONCE(k->should_stop))
		k->result = k->threadfn(k->data);
	lkpi_task_unregister(t);
	complete(&k->exited);
}

static struct task_struct *
kthread_create_flags(int (*threadfn)(void *data), void *data, unsigned int flags, const char namefmt[], va_list ap)
{
	struct task_struct *t = kzalloc(sizeof(*t) + sizeof(struct kthread), GFP_KERNEL);
	if (t == NULL)
		return ERR_PTR(-ENOMEM);
	struct kthread *k = (struct kthread *)(t + 1);
	vsnprintf(t->comm, sizeof(t->comm), namefmt, ap);
	k->threadfn = threadfn;
	k->data = data;
	k->task = t;
	init_completion(&k->exited);
	init_completion(&k->parked_done);
	t->kthread = k;
	t->flags = PF_KTHREAD;
	t->__state = TASK_UNINTERRUPTIBLE;
	t->group_leader = t;
	int error = lkpi_darwin_thread_start(kthread_main, t, flags);
	if (error) {
		kfree(t);
		return ERR_PTR(error);
	}
	return t;
}

struct task_struct *
kthread_create_on_node(int (*threadfn)(void *data), void *data, int node, const char namefmt[], ...)
{
	va_list ap;
	va_start(ap, namefmt);
	struct task_struct *t = kthread_create_flags(threadfn, data, 0, namefmt, ap);
	va_end(ap);
	return t;
}

struct task_struct *
lkpi_kthread_run_realtime(int (*threadfn)(void *data), void *data, const char namefmt[], ...)
{
	va_list ap;
	va_start(ap, namefmt);
	struct task_struct *t = kthread_create_flags(threadfn, data, GPUD_THREAD_REALTIME, namefmt, ap);
	va_end(ap);
	if (!IS_ERR(t))
		wake_up_process(t);
	return t;
}

bool
kthread_should_stop(void)
{
	struct kthread *k = current->kthread;
	return k && READ_ONCE(k->should_stop);
}

bool
kthread_should_park(void)
{
	struct kthread *k = current->kthread;
	return k && READ_ONCE(k->should_park);
}

void
kthread_parkme(void)
{
	struct kthread *k = current->kthread;
	while (k && READ_ONCE(k->should_park)) {
		if (!k->parked) {
			k->parked = true;
			complete(&k->parked_done);
		}
		set_current_state(TASK_PARKED);
		if (READ_ONCE(k->should_park))
			schedule();
		__set_current_state(TASK_RUNNING);
	}
	if (k)
		k->parked = false;
}

int
kthread_park(struct task_struct *t)
{
	struct kthread *k = t->kthread;
	WRITE_ONCE(k->should_park, true);
	if (t != current) {
		wake_up_process(t);
		wait_for_completion(&k->parked_done);
	}
	return 0;
}

void
kthread_unpark(struct task_struct *t)
{
	struct kthread *k = t->kthread;
	reinit_completion(&k->parked_done);
	WRITE_ONCE(k->should_park, false);
	wake_up_state(t, TASK_PARKED);
}

int
kthread_stop(struct task_struct *t)
{
	struct kthread *k = t->kthread;
	WRITE_ONCE(k->should_stop, true);
	WRITE_ONCE(k->should_park, false);
	wake_up_state(t, TASK_NORMAL | TASK_PARKED);
	wait_for_completion(&k->exited);
	int result = k->result;
	kfree(t);
	return result;
}

int
kthread_stop_put(struct task_struct *k)
{
	return kthread_stop(k);
}

void
kthread_bind(struct task_struct *k, unsigned int cpu)
{
}

void *
kthread_data(struct task_struct *t)
{
	return t->kthread ? t->kthread->data : NULL;
}

void
__kthread_init_worker(struct kthread_worker *worker, const char *name, struct lock_class_key *key)
{
	memset(worker, 0, sizeof(*worker));
	spin_lock_init(&worker->lock);
	INIT_LIST_HEAD(&worker->work_list);
	INIT_LIST_HEAD(&worker->delayed_work_list);
}

int
kthread_worker_fn(void *worker_ptr)
{
	struct kthread_worker *worker = worker_ptr;
	worker->task = current;
	for (;;) {
		set_current_state(TASK_INTERRUPTIBLE);
		if (kthread_should_stop()) {
			__set_current_state(TASK_RUNNING);
			spin_lock(&worker->lock);
			worker->task = NULL;
			spin_unlock(&worker->lock);
			return 0;
		}
		struct kthread_work *work = NULL;
		spin_lock(&worker->lock);
		if (!list_empty(&worker->work_list)) {
			work = list_first_entry(&worker->work_list, struct kthread_work, node);
			list_del_init(&work->node);
		}
		worker->current_work = work;
		spin_unlock(&worker->lock);
		if (work) {
			__set_current_state(TASK_RUNNING);
			work->func(work);
		} else {
			schedule();
		}
	}
}

struct kthread_worker *
kthread_create_worker_on_node(unsigned int flags, int node, const char namefmt[], ...)
{
	char name[TASK_COMM_LEN];
	va_list ap;
	struct kthread_worker *worker = kzalloc(sizeof(*worker), GFP_KERNEL);
	if (worker == NULL)
		return ERR_PTR(-ENOMEM);
	kthread_init_worker(worker);
	worker->flags = flags;
	va_start(ap, namefmt);
	vsnprintf(name, sizeof(name), namefmt, ap);
	va_end(ap);
	struct task_struct *task = kthread_create(kthread_worker_fn, worker, "%s", name);
	if (IS_ERR(task)) {
		kfree(worker);
		return ERR_CAST(task);
	}
	worker->task = task;
	wake_up_process(task);
	return worker;
}

static void
kthread_insert_work(struct kthread_worker *worker, struct kthread_work *work, struct list_head *pos)
{
	list_add_tail(&work->node, pos);
	work->worker = worker;
	if (worker->task)
		wake_up_process(worker->task);
}

bool
kthread_queue_work(struct kthread_worker *worker, struct kthread_work *work)
{
	bool ret = false;
	spin_lock(&worker->lock);
	if (list_empty(&work->node) && !work->canceling) {
		kthread_insert_work(worker, work, &worker->work_list);
		ret = true;
	}
	spin_unlock(&worker->lock);
	return ret;
}

void
kthread_delayed_work_timer_fn(struct timer_list *t)
{
	struct kthread_delayed_work *dwork = from_timer(dwork, t, timer);
	struct kthread_work *work = &dwork->work;
	struct kthread_worker *worker = work->worker;
	if (worker == NULL)
		return;
	spin_lock(&worker->lock);
	list_del_init(&work->node);
	if (!work->canceling)
		kthread_insert_work(worker, work, &worker->work_list);
	spin_unlock(&worker->lock);
}

bool
kthread_queue_delayed_work(struct kthread_worker *worker, struct kthread_delayed_work *dwork, unsigned long delay)
{
	struct kthread_work *work = &dwork->work;
	bool ret = false;
	spin_lock(&worker->lock);
	if (list_empty(&work->node) && !work->canceling) {
		if (!delay) {
			kthread_insert_work(worker, work, &worker->work_list);
		} else {
			list_add(&work->node, &worker->delayed_work_list);
			work->worker = worker;
			mod_timer(&dwork->timer, jiffies + delay);
		}
		ret = true;
	}
	spin_unlock(&worker->lock);
	return ret;
}

bool
kthread_mod_delayed_work(struct kthread_worker *worker, struct kthread_delayed_work *dwork, unsigned long delay)
{
	struct kthread_work *work = &dwork->work;
	timer_delete_sync(&dwork->timer);
	spin_lock(&worker->lock);
	bool pending = !list_empty(&work->node);
	list_del_init(&work->node);
	spin_unlock(&worker->lock);
	kthread_queue_delayed_work(worker, dwork, delay);
	return pending;
}

struct kthread_flush_work {
	struct kthread_work work;
	struct completion done;
};

static void
kthread_flush_work_fn(struct kthread_work *work)
{
	struct kthread_flush_work *fwork = container_of(work, struct kthread_flush_work, work);
	complete(&fwork->done);
}

void
kthread_flush_work(struct kthread_work *work)
{
	struct kthread_flush_work fwork;
	struct kthread_worker *worker = work->worker;
	bool noop = false;
	if (worker == NULL)
		return;
	kthread_init_work(&fwork.work, kthread_flush_work_fn);
	init_completion(&fwork.done);
	spin_lock(&worker->lock);
	if (!list_empty(&work->node))
		kthread_insert_work(worker, &fwork.work, work->node.next);
	else if (worker->current_work == work)
		kthread_insert_work(worker, &fwork.work, worker->work_list.next);
	else
		noop = true;
	spin_unlock(&worker->lock);
	if (!noop)
		wait_for_completion(&fwork.done);
}

void
kthread_flush_worker(struct kthread_worker *worker)
{
	struct kthread_flush_work fwork;
	kthread_init_work(&fwork.work, kthread_flush_work_fn);
	init_completion(&fwork.done);
	kthread_queue_work(worker, &fwork.work);
	wait_for_completion(&fwork.done);
}

static bool
kthread_cancel(struct kthread_work *work, struct timer_list *timer)
{
	struct kthread_worker *worker = work->worker;
	bool ret = false;
	if (worker == NULL)
		return false;
	spin_lock(&worker->lock);
	work->canceling++;
	spin_unlock(&worker->lock);
	if (timer)
		timer_delete_sync(timer);
	spin_lock(&worker->lock);
	if (!list_empty(&work->node)) {
		list_del_init(&work->node);
		ret = true;
	}
	spin_unlock(&worker->lock);
	kthread_flush_work(work);
	spin_lock(&worker->lock);
	work->canceling--;
	spin_unlock(&worker->lock);
	return ret;
}

bool
kthread_cancel_work_sync(struct kthread_work *work)
{
	return kthread_cancel(work, NULL);
}

bool
kthread_cancel_delayed_work_sync(struct kthread_delayed_work *dwork)
{
	return kthread_cancel(&dwork->work, &dwork->timer);
}

void
kthread_destroy_worker(struct kthread_worker *worker)
{
	struct task_struct *task = worker->task;
	if (task == NULL)
		return;
	kthread_flush_worker(worker);
	kthread_stop(task);
	WARN_ON(!list_empty(&worker->delayed_work_list));
	WARN_ON(!list_empty(&worker->work_list));
	kfree(worker);
}

#define LKPI_WQ_WORKERS 4

struct lkpi_wq_worker {
	struct workqueue_struct *wq;
	struct task_struct *task;
	struct work_struct *current_work;
};

struct workqueue_struct {
	char name[32];
	unsigned int flags;
	spinlock_t lock;
	struct list_head pending;
	wait_queue_head_t more;
	wait_queue_head_t idle;
	int nworkers;
	bool stopping;
	unsigned long seq;
	struct list_head all;
	struct lkpi_wq_worker workers[LKPI_WQ_WORKERS];
};

struct workqueue_struct *system_wq, *system_highpri_wq, *system_long_wq, *system_unbound_wq,
    *system_freezable_wq, *system_power_efficient_wq;

static LIST_HEAD(lkpi_wqs);
static DEFINE_SPINLOCK(lkpi_wqs_lock);

#define LKPI_WORK_DISABLE_ONE	(1L << 16)

static bool
work_disabled(struct work_struct *work)
{
	return atomic_long_read(&work->data) >= LKPI_WORK_DISABLE_ONE;
}

static bool
wq_running(struct workqueue_struct *wq, struct work_struct *work)
{
	for (int i = 0; i < wq->nworkers; i++)
		if (wq->workers[i].current_work == work)
			return true;
	return false;
}

static bool
wq_busy(struct workqueue_struct *wq)
{
	if (!list_empty(&wq->pending))
		return true;
	for (int i = 0; i < wq->nworkers; i++)
		if (wq->workers[i].current_work)
			return true;
	return false;
}

static bool
wq_queued(struct workqueue_struct *wq, struct work_struct *work)
{
	return work->wq == wq && work->entry.next != NULL && !list_empty(&work->entry);
}

static struct work_struct *
wq_next(struct workqueue_struct *wq)
{
	struct work_struct *work;
	list_for_each_entry(work, &wq->pending, entry)
		if (!wq_running(wq, work))
			return work;
	return NULL;
}

static int
wq_worker_fn(void *arg)
{
	struct lkpi_wq_worker *w = arg;
	struct workqueue_struct *wq = w->wq;
	current->lkpi_worker = w;
	spin_lock(&wq->lock);
	for (;;) {
		struct work_struct *work = wq_next(wq);
		if (work == NULL) {

			if (wq->stopping)
				break;
			unsigned long seq = wq->seq;
			spin_unlock(&wq->lock);
			wait_event(wq->more, READ_ONCE(wq->seq) != seq || READ_ONCE(wq->stopping));
			spin_lock(&wq->lock);
			continue;
		}
		list_del_init(&work->entry);
		clear_bit(WORK_STRUCT_PENDING_BIT, work_data_bits(work));
		w->current_work = work;
		spin_unlock(&wq->lock);
		work->func(work);
		spin_lock(&wq->lock);
		w->current_work = NULL;
		wake_up_all(&wq->idle);
	}
	spin_unlock(&wq->lock);
	return 0;
}

struct workqueue_struct *
alloc_workqueue(const char *fmt, unsigned int flags, int max_active, ...)
{
	struct workqueue_struct *wq = kzalloc(sizeof(*wq), GFP_KERNEL);
	if (wq == NULL)
		return NULL;
	va_list ap;
	va_start(ap, max_active);
	vsnprintf(wq->name, sizeof(wq->name), fmt, ap);
	va_end(ap);
	wq->flags = flags;
	spin_lock_init(&wq->lock);
	INIT_LIST_HEAD(&wq->pending);
	init_waitqueue_head(&wq->more);
	init_waitqueue_head(&wq->idle);
	int n = (flags & __WQ_ORDERED) || max_active == 1 ? 1 : LKPI_WQ_WORKERS;
	for (int i = 0; i < n; i++) {
		struct lkpi_wq_worker *w = &wq->workers[i];
		w->wq = wq;
		w->task = kthread_create(wq_worker_fn, w, "%.12s/%d", wq->name, i);
		if (IS_ERR(w->task)) {
			w->task = NULL;
			break;
		}
		wq->nworkers++;
		wake_up_process(w->task);
	}
	if (wq->nworkers == 0) {
		kfree(wq);
		return NULL;
	}
	spin_lock(&lkpi_wqs_lock);
	list_add_tail(&wq->all, &lkpi_wqs);
	spin_unlock(&lkpi_wqs_lock);
	return wq;
}

void
destroy_workqueue(struct workqueue_struct *wq)
{
	if (wq == NULL)
		return;
	drain_workqueue(wq);
	spin_lock(&lkpi_wqs_lock);
	list_del(&wq->all);
	spin_unlock(&lkpi_wqs_lock);
	spin_lock(&wq->lock);
	wq->stopping = true;
	spin_unlock(&wq->lock);
	wake_up_all(&wq->more);
	for (int i = 0; i < wq->nworkers; i++)
		kthread_stop(wq->workers[i].task);
	kfree(wq);
}

static void
wq_insert(struct workqueue_struct *wq, struct work_struct *work)
{
	spin_lock(&wq->lock);
	work->wq = wq;
	list_add_tail(&work->entry, &wq->pending);
	wq->seq++;
	spin_unlock(&wq->lock);
	wake_up(&wq->more);
}

static bool
work_take_pending(struct work_struct *work)
{
	if (test_and_set_bit(WORK_STRUCT_PENDING_BIT, work_data_bits(work)))
		return false;
	if (work_disabled(work)) {
		clear_bit(WORK_STRUCT_PENDING_BIT, work_data_bits(work));
		return false;
	}
	return true;
}

bool
queue_work_on(int cpu, struct workqueue_struct *wq, struct work_struct *work)
{
	if (!work_take_pending(work))
		return false;
	wq_insert(wq, work);
	return true;
}

void
lkpi_delayed_work_timer_fn(struct timer_list *t)
{
	struct delayed_work *dwork = from_timer(dwork, t, timer);
	wq_insert(dwork->wq, &dwork->work);
}

static void
delayed_work_queue(struct workqueue_struct *wq, struct delayed_work *dwork, unsigned long delay)
{
	dwork->wq = wq;
	if (delay == 0) {
		wq_insert(wq, &dwork->work);
	} else {
		dwork->timer.function = lkpi_delayed_work_timer_fn;
		mod_timer(&dwork->timer, jiffies + delay);
	}
}

bool
queue_delayed_work_on(int cpu, struct workqueue_struct *wq, struct delayed_work *dwork, unsigned long delay)
{
	if (!work_take_pending(&dwork->work))
		return false;
	delayed_work_queue(wq, dwork, delay);
	return true;
}

static bool
work_grab(struct work_struct *work, struct timer_list *timer)
{
	for (;;) {
		if (!test_and_set_bit(WORK_STRUCT_PENDING_BIT, work_data_bits(work)))
			return false;
		if (timer && timer_delete(timer))
			return true;
		struct workqueue_struct *wq = READ_ONCE(work->wq);
		if (wq) {
			bool queued;
			spin_lock(&wq->lock);
			queued = wq_queued(wq, work);
			if (queued)
				list_del_init(&work->entry);
			spin_unlock(&wq->lock);
			if (queued)
				return true;
		}
		msleep(1);
	}
}

static void
work_wait(struct work_struct *work)
{
	struct workqueue_struct *wq = READ_ONCE(work->wq);
	if (wq == NULL || current_work() == work)
		return;
	spin_lock(&wq->lock);
	while (wq_running(wq, work)) {
		spin_unlock(&wq->lock);
		wait_event_timeout(wq->idle, !wq_running(wq, work), HZ / 10);
		spin_lock(&wq->lock);
	}
	spin_unlock(&wq->lock);
}

unsigned int
work_busy(struct work_struct *work)
{
	struct workqueue_struct *wq = READ_ONCE(work->wq);
	unsigned int busy = work_pending(work) ? WORK_BUSY_PENDING : 0;

	if (wq != NULL) {
		spin_lock(&wq->lock);
		if (wq_running(wq, work))
			busy |= WORK_BUSY_RUNNING;
		spin_unlock(&wq->lock);
	}
	return busy;
}

static bool
work_cancel(struct work_struct *work, struct timer_list *timer, bool sync, bool disable)
{
	bool was = work_grab(work, timer);
	if (sync || disable)
		atomic_long_add(LKPI_WORK_DISABLE_ONE, &work->data);
	clear_bit(WORK_STRUCT_PENDING_BIT, work_data_bits(work));
	if (sync)
		work_wait(work);
	if (sync && !disable)
		atomic_long_sub(LKPI_WORK_DISABLE_ONE, &work->data);
	return was;
}

bool
mod_delayed_work_on(int cpu, struct workqueue_struct *wq, struct delayed_work *dwork, unsigned long delay)
{
	bool was = work_grab(&dwork->work, &dwork->timer);
	if (work_disabled(&dwork->work))
		clear_bit(WORK_STRUCT_PENDING_BIT, work_data_bits(&dwork->work));
	else
		delayed_work_queue(wq, dwork, delay);
	return was;
}

static void
rcu_work_rcufn(struct rcu_head *rcu)
{
	struct rcu_work *rwork = container_of(rcu, struct rcu_work, rcu);
	wq_insert(rwork->wq, &rwork->work);
}

bool
queue_rcu_work(struct workqueue_struct *wq, struct rcu_work *rwork)
{
	if (!work_take_pending(&rwork->work))
		return false;
	rwork->wq = wq;
	call_rcu(&rwork->rcu, rcu_work_rcufn);
	return true;
}

bool
flush_work(struct work_struct *work)
{
	struct workqueue_struct *wq = READ_ONCE(work->wq);
	if (wq == NULL || current_work() == work)
		return false;
	bool waited = false;
	spin_lock(&wq->lock);
	while (wq_queued(wq, work) || wq_running(wq, work)) {
		spin_unlock(&wq->lock);
		wait_event_timeout(wq->idle, !wq_queued(wq, work) && !wq_running(wq, work), HZ / 10);
		waited = true;
		spin_lock(&wq->lock);
	}
	spin_unlock(&wq->lock);
	return waited;
}

bool
flush_delayed_work(struct delayed_work *dwork)
{
	if (timer_delete_sync(&dwork->timer))
		wq_insert(dwork->wq, &dwork->work);
	return flush_work(&dwork->work);
}

bool
flush_rcu_work(struct rcu_work *rwork)
{
	if (work_pending(&rwork->work)) {
		rcu_barrier();
		flush_work(&rwork->work);
		return true;
	}
	return flush_work(&rwork->work);
}

void
flush_workqueue(struct workqueue_struct *wq)
{
	spin_lock(&wq->lock);
	while (wq_busy(wq)) {
		spin_unlock(&wq->lock);
		wait_event_timeout(wq->idle, !wq_busy(wq), HZ / 10);
		spin_lock(&wq->lock);
	}
	spin_unlock(&wq->lock);
}

void
drain_workqueue(struct workqueue_struct *wq)
{
	flush_workqueue(wq);
}

bool
cancel_work(struct work_struct *work)
{
	return work_cancel(work, NULL, false, false);
}

bool
cancel_work_sync(struct work_struct *work)
{
	return work_cancel(work, NULL, true, false);
}

bool
cancel_delayed_work(struct delayed_work *dwork)
{
	return work_cancel(&dwork->work, &dwork->timer, false, false);
}

bool
cancel_delayed_work_sync(struct delayed_work *dwork)
{
	return work_cancel(&dwork->work, &dwork->timer, true, false);
}

bool
disable_work_sync(struct work_struct *work)
{
	return work_cancel(work, NULL, true, true);
}

bool
disable_delayed_work_sync(struct delayed_work *dwork)
{
	return work_cancel(&dwork->work, &dwork->timer, true, true);
}

bool
enable_work(struct work_struct *work)
{
	if (WARN_ON(!work_disabled(work)))
		return true;
	return atomic_long_sub_return(LKPI_WORK_DISABLE_ONE, &work->data) < LKPI_WORK_DISABLE_ONE;
}

bool
enable_delayed_work(struct delayed_work *dwork)
{
	return enable_work(&dwork->work);
}

bool
lkpi_workqueues_quiet(bool report)
{
	struct workqueue_struct *wq;
	bool quiet = true;
	spin_lock(&lkpi_wqs_lock);
	list_for_each_entry(wq, &lkpi_wqs, all) {
		bool sys = wq == system_wq || wq == system_highpri_wq || wq == system_long_wq ||
		    wq == system_unbound_wq;
		spin_lock(&wq->lock);
		bool busy = wq_busy(wq);
		spin_unlock(&wq->lock);
		if (sys && !busy)
			continue;
		quiet = false;
		if (report)
			pr_err("workqueue %s still there%s\n", wq->name,
			    busy ? ", with works queued or running" : "");
	}
	spin_unlock(&lkpi_wqs_lock);
	return quiet;
}

struct work_struct *
current_work(void)
{
	struct lkpi_wq_worker *w = current->lkpi_worker;
	return w ? w->current_work : NULL;
}

bool
current_is_workqueue_rescuer(void)
{
	return false;
}

int
lkpi_workqueue_init(void)
{
	system_wq = alloc_workqueue("events", 0, 0);
	system_highpri_wq = alloc_workqueue("events_highpri", WQ_HIGHPRI, 0);
	system_long_wq = alloc_workqueue("events_long", 0, 0);
	system_unbound_wq = alloc_workqueue("events_unbound", WQ_UNBOUND, 0);
	system_freezable_wq = system_wq;
	system_power_efficient_wq = system_wq;
	if (!system_wq || !system_highpri_wq || !system_long_wq || !system_unbound_wq) {
		lkpi_workqueue_fini();
		return -ENOMEM;
	}
	return 0;
}

void
lkpi_workqueue_fini(void)
{
	destroy_workqueue(system_wq);
	destroy_workqueue(system_highpri_wq);
	destroy_workqueue(system_long_wq);
	destroy_workqueue(system_unbound_wq);
	system_wq = system_highpri_wq = system_long_wq = system_unbound_wq = NULL;
	system_freezable_wq = system_power_efficient_wq = NULL;
}

void
lkpi_irq_work_fn(struct work_struct *w)
{
	struct irq_work *work = container_of(w, struct irq_work, work);
	work->func(work);
}

bool
irq_work_queue(struct irq_work *work)
{
	return queue_work(system_highpri_wq, &work->work);
}

void
irq_work_sync(struct irq_work *work)
{
	flush_work(&work->work);
}

static void
tasklet_fn(struct work_struct *w)
{
	struct tasklet_struct *t = container_of(w, struct tasklet_struct, work);
	if (t->use_callback)
		t->callback(t);
	else
		t->func(t->data);
}

void
tasklet_setup(struct tasklet_struct *t, void (*callback)(struct tasklet_struct *))
{
	INIT_WORK(&t->work, tasklet_fn);
	t->callback = callback;
	t->use_callback = true;
}

void
tasklet_init(struct tasklet_struct *t, void (*func)(unsigned long), unsigned long data)
{
	INIT_WORK(&t->work, tasklet_fn);
	t->func = func;
	t->data = data;
	t->use_callback = false;
}

void
tasklet_schedule(struct tasklet_struct *t)
{
	queue_work(system_highpri_wq, &t->work);
}

void
tasklet_kill(struct tasklet_struct *t)
{
	cancel_work_sync(&t->work);
}
