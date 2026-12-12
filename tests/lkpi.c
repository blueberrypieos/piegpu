/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/kthread.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/rwsem.h>
#include <linux/wait.h>
#include <linux/completion.h>
#include <linux/workqueue.h>
#include <linux/timer.h>
#include <linux/hrtimer.h>
#include <linux/rcupdate.h>
#include <linux/xarray.h>
#include <linux/idr.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>
#include <drm/drm_connector.h>
#include <drm/drm_device.h>
#include <drm/drm_modes.h>
#include "gpud.h"
#include "selftest.h"

static struct selftest test = { .suite = "selftest-lkpi" };
#define check(name, ok, ...) test_check(&test, name, ok, __VA_ARGS__)
static bool wait_count(atomic_t *value, int target)
{
    u64 end = lkpi_darwin_uptime_ns() + 5000000000ULL;
    while (atomic_read(value) < target && lkpi_darwin_uptime_ns() < end)
        usleep_range(100, 200);
    return atomic_read(value) >= target;
}
struct lock_test {
    struct mutex mutex;
    spinlock_t spin;
    struct rw_semaphore rwsem;
    struct completion start, done;
    atomic_t ready, rw_errors, identity_errors;
    int mutex_count, spin_count, rw_count, complement;
    struct task_struct *identity[4];
};
struct lock_arg { struct lock_test *test; int index; };
static int lock_worker(void *arg)
{
    struct lock_arg *a = arg;
    struct lock_test *t = a->test;
    t->identity[a->index] = current;
    atomic_inc(&t->ready);
    wait_for_completion(&t->start);
    for (int i = 0; i < 2000; i++) {
        mutex_lock(&t->mutex);
        t->mutex_count++;
        if ((i & 63) == 0) lkpi_darwin_yield();
        mutex_unlock(&t->mutex);
        spin_lock(&t->spin);
        t->spin_count++;
        if ((i & 63) == 0) lkpi_darwin_yield();
        spin_unlock(&t->spin);
        down_write(&t->rwsem);
        t->rw_count++;
        if ((i & 63) == 0) lkpi_darwin_yield();
        t->complement = ~t->rw_count;
        up_write(&t->rwsem);
        down_read(&t->rwsem);
        if (t->complement != ~t->rw_count)
            atomic_inc(&t->rw_errors);
        up_read(&t->rwsem);
        if (current != t->identity[a->index])
            atomic_inc(&t->identity_errors);
    }
    complete(&t->done);
    return 17;
}
static void test_locks(void)
{
    struct lock_test t = { .complement = ~0 };
    struct lock_arg args[4];
    struct task_struct *tasks[4] = {0};
    int results[4] = {0}, created = 0, completed = 0;
    mutex_init(&t.mutex); spin_lock_init(&t.spin); init_rwsem(&t.rwsem);
    init_completion(&t.start); init_completion(&t.done);
    for (; created < 4; created++) {
        args[created] = (struct lock_arg){ &t, created };
        tasks[created] = kthread_run(lock_worker, &args[created], "test-lock-%d", created);
        if (IS_ERR(tasks[created])) break;
    }
    bool ready = wait_count(&t.ready, created);
    complete_all(&t.start);
    for (int i = 0; i < created; i++)
        completed += wait_for_completion_timeout(&t.done, 10 * HZ) != 0;
    bool status = created == 4;
    for (int i = 0; i < created; i++) {
        results[i] = kthread_stop(tasks[i]);
        status &= results[i] == 17;
    }
    bool ok = created == 4 && ready && completed == created;
    check("mutex contention", ok && t.mutex_count == 8000,
        "threads=%d ready=%u completed=%d expected=4,1,4 ready_count=%d expected=4 count=%d expected=8000",
        created, ready, completed, atomic_read(&t.ready), t.mutex_count);
    check("spinlock contention", ok && t.spin_count == 8000,
        "threads=%d ready=%u completed=%d expected=4,1,4 ready_count=%d expected=4 count=%d expected=8000",
        created, ready, completed, atomic_read(&t.ready), t.spin_count);
    check("rwsem readers and writers", ok && t.rw_count == 8000 && !atomic_read(&t.rw_errors),
        "threads=%d ready=%u completed=%d expected=4,1,4 ready_count=%d expected=4 count=%d expected=8000 errors=%d expected=0",
        created, ready, completed, atomic_read(&t.ready), t.rw_count, atomic_read(&t.rw_errors));
    bool unique = true;
    for (int i = 0; i < created; i++)
        for (int j = 0; j < i; j++)
            unique &= t.identity[i] != t.identity[j];
    check("per-thread current and kthread return", ok && unique && status && !atomic_read(&t.identity_errors),
        "threads=%d ready=%u completed=%d expected=4,1,4 tasks=%p,%p,%p,%p expected distinct errors=%d expected=0 returns=%d,%d,%d,%d expected=17,17,17,17",
        created, ready, completed, t.identity[0], t.identity[1], t.identity[2], t.identity[3], atomic_read(&t.identity_errors),
        results[0], results[1], results[2], results[3]);
}
struct wait_test {
    wait_queue_head_t queue;
    struct completion entered, done;
    bool condition;
    long remaining;
};
static int wait_worker(void *arg)
{
    struct wait_test *t = arg;
    complete(&t->entered);
    t->remaining = wait_event_timeout(t->queue, READ_ONCE(t->condition), 2 * HZ);
    complete(&t->done);
    return 0;
}
struct address_wait {
    int event;
    atomic_t ready, awake, timedout;
    struct completion done;
};
static int address_worker(void *arg)
{
    struct address_wait *t = arg;
    lkpi_darwin_prepare_wait(&t->event, LKPI_WAIT_UNINT, lkpi_darwin_uptime_ns() + 3000000000ULL);
    atomic_inc(&t->ready);
    if (lkpi_darwin_block()) atomic_inc(&t->timedout);
    atomic_inc(&t->awake);
    complete(&t->done);
    return 0;
}
static void test_waits(void)
{
    int event;
    u64 start = lkpi_darwin_uptime_ns();
    lkpi_darwin_prepare_wait(&event, LKPI_WAIT_UNINT, start + 200000000ULL);
    lkpi_darwin_wakeup(&event, 1);
    int result = lkpi_darwin_block();
    u64 elapsed = lkpi_darwin_uptime_ns() - start;
    check("wakeup between prepare and block", result == 0 && elapsed < 150000000ULL,
        "result=%d expected=0 elapsed_ns=%llu maximum=150000000", result, elapsed);
    start = lkpi_darwin_uptime_ns();
    lkpi_darwin_prepare_wait(&event, LKPI_WAIT_SIGNAL, start + 30000000ULL);
    result = lkpi_darwin_block();
    elapsed = lkpi_darwin_uptime_ns() - start;
    check("absolute wait deadline", result == 1 && elapsed >= 30000000ULL && elapsed < 1000000000ULL,
        "result=%d expected=1 elapsed_ns=%llu range=30000000..999999999", result, elapsed);
    lkpi_darwin_prepare_wait(&event, LKPI_WAIT_UNINT, lkpi_darwin_uptime_ns() - 1);
    result = lkpi_darwin_block();
    check("already expired prepare deadline", result == 1, "result=%d expected=1", result);
    lkpi_darwin_prepare_wait(&event, LKPI_WAIT_UNINT, lkpi_darwin_uptime_ns() + 10000000ULL);
    lkpi_darwin_delay_us(20000);
    lkpi_darwin_wakeup(&event, 1);
    result = lkpi_darwin_block();
    check("deadline before block wins over a later wake", result == 1, "result=%d expected=1", result);
    struct address_wait a = {0};
    init_completion(&a.done);
    struct task_struct *first = kthread_run(address_worker, &a, "test-wake-one-a");
    struct task_struct *second = kthread_run(address_worker, &a, "test-wake-one-b");
    int created = !IS_ERR(first) + !IS_ERR(second);
    bool prepared = wait_count(&a.ready, created);
    int one_awake = 0, completed = 0;
    if (created && prepared) {
        lkpi_darwin_wakeup(&a.event, 1);
        wait_count(&a.awake, 1);
        msleep(10);
        one_awake = atomic_read(&a.awake);
    }
    lkpi_darwin_wakeup(&a.event, 0);
    if (!IS_ERR(first)) { completed += wait_for_completion_timeout(&a.done, 5 * HZ) != 0; kthread_stop(first); }
    if (!IS_ERR(second)) { completed += wait_for_completion_timeout(&a.done, 5 * HZ) != 0; kthread_stop(second); }
    check("wake-one and wake-all", created == 2 && prepared && one_awake == 1 && completed == 2 &&
        atomic_read(&a.awake) == 2 && !atomic_read(&a.timedout),
        "threads=%d prepared=%u ready=%d expected=2,1,2 first_awake=%d expected=1 final_awake=%d completed=%d expected=2,2 timeouts=%d expected=0",
        created, prepared, atomic_read(&a.ready), one_awake, atomic_read(&a.awake), completed, atomic_read(&a.timedout));

    struct wait_test t = {0};
    init_waitqueue_head(&t.queue); init_completion(&t.entered); init_completion(&t.done);
    struct task_struct *task = kthread_run(wait_worker, &t, "test-wait");
    unsigned long entered = 0, done = 0;
    int stopped = -EINVAL;
    if (!IS_ERR(task)) {
        entered = wait_for_completion_timeout(&t.entered, HZ);
        WRITE_ONCE(t.condition, true);
        wake_up_all(&t.queue);
        done = wait_for_completion_timeout(&t.done, 3 * HZ);
        stopped = kthread_stop(task);
    }
    check("wait_event_timeout early condition and wake", entered && done && stopped == 0 && t.remaining > 0,
        "task=%p expected valid entered_remaining=%lu done_remaining=%lu wait_remaining=%ld expected positive stop=%d expected=0",
        task, entered, done, t.remaining, stopped);
    WRITE_ONCE(t.condition, false);
    unsigned long timeout = msecs_to_jiffies(30);
    start = lkpi_darwin_uptime_ns();
    long left = wait_event_timeout(t.queue, READ_ONCE(t.condition), timeout);
    elapsed = lkpi_darwin_uptime_ns() - start;
    u64 minimum = jiffies_to_nsecs(timeout);
    check("wait_event_timeout expiration", left == 0 && elapsed >= minimum && elapsed < 1000000000ULL,
        "remaining=%ld expected=0 elapsed_ns=%llu minimum=%llu maximum=999999999 timeout_jiffies=%lu HZ=%u CONFIG_HZ=%u",
        left, elapsed, minimum, timeout, HZ, CONFIG_HZ);
    struct completion completion;
    init_completion(&completion);
    unsigned long remaining = wait_for_completion_timeout(&completion, msecs_to_jiffies(20));
    check("completion timeout", remaining == 0, "remaining=%lu expected=0", remaining);
    complete(&completion);
    bool counted = try_wait_for_completion(&completion), consumed = try_wait_for_completion(&completion);
    complete_all(&completion);
    bool all_first = try_wait_for_completion(&completion), all_second = try_wait_for_completion(&completion);
    check("completion counted and complete_all", counted && !consumed && all_first && all_second,
        "counted=%u consumed=%u all_first=%u all_second=%u expected=1,0,1,1", counted, consumed, all_first, all_second);
}
static void test_wait_buckets(void)
{
    struct address_wait a = {0}, b = {0};
    init_completion(&a.done); init_completion(&b.done);
    struct task_struct *tasks[4];
    int created_a = 0, created_b = 0;
    for (int i = 0; i < 4; i++) {
        tasks[i] = kthread_run(address_worker, i < 2 ? &a : &b, "test-event-%d", i);
        if (!IS_ERR(tasks[i])) {
            if (i < 2) created_a++; else created_b++;
        }
    }
    bool ready_a = wait_count(&a.ready, created_a), ready_b = wait_count(&b.ready, created_b);
    lkpi_darwin_wakeup(&a.event, 1);
    if (created_a) wait_count(&a.awake, 1);
    int a_first = atomic_read(&a.awake), b_first = atomic_read(&b.awake);
    lkpi_darwin_wakeup(&b.event, 0);
    if (created_b) wait_count(&b.awake, created_b);
    int a_second = atomic_read(&a.awake), b_second = atomic_read(&b.awake);
    lkpi_darwin_wakeup(&a.event, 0);
    int completed_a = 0, completed_b = 0, stopped = 0;
    for (int i = 0; i < 4; i++) {
        if (IS_ERR(tasks[i])) continue;
        bool done = wait_for_completion_timeout(i < 2 ? &a.done : &b.done, 5 * HZ) != 0;
        if (i < 2) completed_a += done; else completed_b += done;
        stopped += kthread_stop(tasks[i]) == 0;
    }
    check("event-address waits stay independent", created_a == 2 && created_b == 2 && ready_a && ready_b &&
        a_first == 1 && b_first == 0 && a_second == 1 && b_second == 2 && completed_a == 2 && completed_b == 2 &&
        stopped == 4 && !atomic_read(&a.timedout) && !atomic_read(&b.timedout),
        "created=%d,%d expected=2,2 prepared=%u,%u expected=1,1 after_first=%d,%d expected=1,0 after_second=%d,%d expected=1,2 completions=%d,%d expected=2,2 stopped=%d expected=4 timeouts=%d,%d expected=0,0",
        created_a, created_b, ready_a, ready_b, a_first, b_first, a_second, b_second, completed_a, completed_b,
        stopped, atomic_read(&a.timedout), atomic_read(&b.timedout));
}
struct work_test {
    struct work_struct gate, canceled, counted;
    struct completion entered, flushed;
    wait_queue_head_t wait;
    bool release;
    atomic_t count, cancel_count, flush_entered, flush_done;
};
static void gate_work(struct work_struct *work)
{
    struct work_test *t = container_of(work, struct work_test, gate);
    complete(&t->entered);
    wait_event(t->wait, READ_ONCE(t->release));
    atomic_inc(&t->count);
}
static void canceled_work(struct work_struct *work)
{
    struct work_test *t = container_of(work, struct work_test, canceled);
    atomic_inc(&t->cancel_count);
}
static void counted_work(struct work_struct *work)
{
    struct work_test *t = container_of(work, struct work_test, counted);
    atomic_inc(&t->count);
}
static int flush_worker(void *arg)
{
    struct work_test *t = arg;
    atomic_set(&t->flush_entered, 1);
    flush_work(&t->gate);
    atomic_set(&t->flush_done, 1);
    complete(&t->flushed);
    return 0;
}
static void test_workqueues(void)
{
    struct work_test t = {0};
    INIT_WORK(&t.gate, gate_work); INIT_WORK(&t.canceled, canceled_work); INIT_WORK(&t.counted, counted_work);
    init_completion(&t.entered); init_completion(&t.flushed); init_waitqueue_head(&t.wait);
    struct workqueue_struct *wq = alloc_ordered_workqueue("test-ordered", 0);
    if (!wq) { check("workqueue allocation", false, "queue=%p expected non-NULL", wq); return; }
    bool gate_queued = queue_work(wq, &t.gate);
    unsigned long entered = gate_queued ? wait_for_completion_timeout(&t.entered, 2 * HZ) : 0;
    bool cancel_queued = queue_work(wq, &t.canceled);
    bool canceled = cancel_work_sync(&t.canceled);
    check("cancel queued work", cancel_queued && canceled && !atomic_read(&t.cancel_count),
        "queued=%u canceled=%u expected=1,1 runs=%d expected=0", cancel_queued, canceled, atomic_read(&t.cancel_count));
    struct task_struct *task = kthread_run(flush_worker, &t, "test-flush");
    bool flush_entered = !IS_ERR(task) && wait_count(&t.flush_entered, 1);
    msleep(10);
    int before_release = atomic_read(&t.flush_done);
    WRITE_ONCE(t.release, true); wake_up_all(&t.wait);
    unsigned long flushed = 0;
    int stopped = -EINVAL;
    if (!IS_ERR(task)) {
        flushed = wait_for_completion_timeout(&t.flushed, 2 * HZ);
        stopped = kthread_stop(task);
    }
    flush_workqueue(wq);
    check("flush waits for a running work", gate_queued && entered && flush_entered && !before_release &&
        flushed && stopped == 0 && atomic_read(&t.count) == 1,
        "queued=%u expected=1 entered_remaining=%lu expected positive task=%p flush_entered=%u expected=1 before_release=%d expected=0 flushed_remaining=%lu expected positive stop=%d expected=0 runs=%d expected=1",
        gate_queued, entered, task, flush_entered, before_release, flushed, stopped, atomic_read(&t.count));
    bool queued = queue_work(wq, &t.counted);
    flush_workqueue(wq);
    check("workqueue flush drains queued works", queued && atomic_read(&t.count) == 2,
        "queued=%u expected=1 runs=%d expected=2", queued, atomic_read(&t.count));
    destroy_workqueue(wq);
}
struct timing_test {
    struct delayed_work work;
    struct timer_list timer;
    struct hrtimer hrtimer;
    struct completion done;
    u64 fired;
    atomic_t runs;
};
static void timing_work(struct work_struct *work)
{
    struct timing_test *t = container_of(to_delayed_work(work), struct timing_test, work);
    t->fired = lkpi_darwin_uptime_ns(); atomic_inc(&t->runs); complete(&t->done);
}
static void timing_timer(struct timer_list *timer)
{
    struct timing_test *t = from_timer(t, timer, timer);
    t->fired = lkpi_darwin_uptime_ns(); atomic_inc(&t->runs); complete(&t->done);
}
static enum hrtimer_restart timing_hrtimer(struct hrtimer *timer)
{
    struct timing_test *t = container_of(timer, struct timing_test, hrtimer);
    t->fired = lkpi_darwin_uptime_ns(); atomic_inc(&t->runs); complete(&t->done);
    return HRTIMER_NORESTART;
}
static void timing_result(const char *name, unsigned long completed, u64 fired, u64 due, u64 tolerance)
{
    s64 error = (s64)(fired - due);
    pr_info("selftest-lkpi: timing %s deadline_ns=%llu fired_ns=%llu error_ns=%lld\n", name, due, fired, (long long)error);
    check(name, completed && error >= -1000000 && error < (s64)tolerance,
        "completion_remaining=%lu expected positive fired_ns=%llu deadline_ns=%llu error_ns=%lld range=-1000000..%llu",
        completed, fired, due, (long long)error, tolerance - 1);
}
static void test_timing(void)
{
    struct timing_test t = {0};
    init_completion(&t.done); INIT_DELAYED_WORK(&t.work, timing_work);
    bool queued = queue_delayed_work(system_wq, &t.work, msecs_to_jiffies(30));
    check("queue delayed work", queued, "queued=%u expected=1", queued);
    u64 due = t.work.timer.deadline_ns;
    unsigned long completed = queued ? wait_for_completion_timeout(&t.done, 2 * HZ) : 0;
    flush_delayed_work(&t.work);
    timing_result("delayed work", completed, t.fired, due, 1000000000ULL);
    reinit_completion(&t.done);
    queued = queue_delayed_work(system_wq, &t.work, HZ);
    bool canceled = cancel_delayed_work_sync(&t.work);
    msleep(20);
    bool done = completion_done(&t.done);
    check("cancel delayed work", queued && canceled && atomic_read(&t.runs) == 1 && !done,
        "queued=%u canceled=%u expected=1,1 runs=%d expected=1 completed=%u expected=0",
        queued, canceled, atomic_read(&t.runs), done);
    timer_setup(&t.timer, timing_timer, 0);
    unsigned long expires = jiffies + msecs_to_jiffies(30);
    due = (u64)expires * NSEC_PER_JIFFY;
    mod_timer(&t.timer, expires);
    completed = wait_for_completion_timeout(&t.done, 2 * HZ);
    timer_delete_sync(&t.timer);
    timing_result("timer", completed, t.fired, due, 1000000000ULL);
    reinit_completion(&t.done);
    hrtimer_setup(&t.hrtimer, timing_hrtimer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
    u64 requested = lkpi_darwin_uptime_ns() + 30000000ULL;
    hrtimer_start(&t.hrtimer, 30000000, HRTIMER_MODE_REL);
    due = t.hrtimer.t.deadline_ns;
    completed = wait_for_completion_timeout(&t.done, 2 * HZ);
    hrtimer_cancel(&t.hrtimer);
    pr_info("selftest-lkpi: hrtimer arm_skew_ns=%lld\n", (long long)(due - requested));
    timing_result("hrtimer", completed, t.fired, due, 1000000000ULL);
    check("hrtimer lateness under 1 ms", completed && t.fired >= due && t.fired - due < 1000000,
        "completion_remaining=%lu expected positive fired_ns=%llu deadline_ns=%llu error_ns=%lld range=0..999999",
        completed, t.fired, due, (long long)(t.fired - due));
}
struct rcu_test {
    struct rcu_head head;
    struct completion reader_entered, reader_done, sync_done;
    wait_queue_head_t wait;
    bool release;
    atomic_t sync_entered, synchronized, callbacks;
};
static int rcu_reader(void *arg)
{
    struct rcu_test *t = arg;
    rcu_read_lock(); complete(&t->reader_entered);
    wait_event(t->wait, READ_ONCE(t->release));
    rcu_read_unlock(); complete(&t->reader_done);
    return 0;
}
static int rcu_syncer(void *arg)
{
    struct rcu_test *t = arg;
    atomic_set(&t->sync_entered, 1);
    synchronize_rcu(); atomic_set(&t->synchronized, 1); complete(&t->sync_done);
    return 0;
}
static void rcu_callback(struct rcu_head *head)
{
    struct rcu_test *t = container_of(head, struct rcu_test, head);
    atomic_inc(&t->callbacks);
}
static void test_rcu(void)
{
    struct rcu_test t = {0};
    init_completion(&t.reader_entered); init_completion(&t.reader_done); init_completion(&t.sync_done);
    init_waitqueue_head(&t.wait);
    struct task_struct *reader = kthread_run(rcu_reader, &t, "test-rcu-reader");
    unsigned long entered = !IS_ERR(reader) ? wait_for_completion_timeout(&t.reader_entered, 2 * HZ) : 0;
    call_rcu(&t.head, rcu_callback);
    struct task_struct *syncer = kthread_run(rcu_syncer, &t, "test-rcu-sync");
    bool sync_entered = !IS_ERR(syncer) && wait_count(&t.sync_entered, 1);
    msleep(20);
    int early_sync = atomic_read(&t.synchronized), early_callbacks = atomic_read(&t.callbacks);
    WRITE_ONCE(t.release, true); wake_up_all(&t.wait);
    unsigned long reader_done = 0, sync_done = 0;
    int reader_result = -EINVAL, sync_result = -EINVAL;
    if (!IS_ERR(reader)) {
        reader_done = wait_for_completion_timeout(&t.reader_done, 2 * HZ);
        reader_result = kthread_stop(reader);
    }
    if (!IS_ERR(syncer)) {
        sync_done = wait_for_completion_timeout(&t.sync_done, 2 * HZ);
        sync_result = kthread_stop(syncer);
    }
    rcu_barrier();
    check("RCU grace period and callback barrier", entered && sync_entered && !early_sync && !early_callbacks &&
        reader_done && sync_done && !reader_result && !sync_result &&
        atomic_read(&t.synchronized) && atomic_read(&t.callbacks) == 1,
        "reader=%p syncer=%p expected valid reader_entered=%lu sync_entered=%u expected positive early_sync=%d early_callbacks=%d expected=0,0 reader_done=%lu sync_done=%lu expected positive returns=%d,%d expected=0,0 synchronized=%d callbacks=%d expected=1,1",
        reader, syncer, entered, sync_entered, early_sync, early_callbacks, reader_done, sync_done,
        reader_result, sync_result, atomic_read(&t.synchronized), atomic_read(&t.callbacks));
}
static int stop_worker(void *arg)
{
    struct completion *entered = arg;
    complete(entered);
    while (!kthread_should_stop()) {
        set_current_state(TASK_INTERRUPTIBLE);
        if (!kthread_should_stop()) schedule();
        __set_current_state(TASK_RUNNING);
    }
    return 31;
}
static void test_memory_and_ids(void)
{
    struct xarray xa;
    xa_init(&xa);
    int values[32], stored = 0, loaded = 0, erased = 0, bad_index = -1;
    void *bad_actual = NULL, *bad_expected = NULL;
    for (int i = 0; i < 32; i++) {
        values[i] = i;
        void *actual = xa_store(&xa, i * 257, &values[i], GFP_KERNEL);
        stored += actual == NULL;
        if (actual && bad_index < 0) { bad_index = i; bad_actual = actual; }
    }
    for (int i = 0; i < 32; i++) {
        void *actual = xa_load(&xa, i * 257);
        loaded += actual == &values[i];
        if (actual != &values[i] && bad_index < 0) { bad_index = i; bad_actual = actual; bad_expected = &values[i]; }
        actual = xa_erase(&xa, i * 257);
        erased += actual == &values[i];
        if (actual != &values[i] && bad_index < 0) { bad_index = i; bad_actual = actual; bad_expected = &values[i]; }
    }
    bool empty = xa_empty(&xa);
    check("xarray sparse store lookup erase", stored == 32 && loaded == 32 && erased == 32 && empty,
        "stores=%d loads=%d erases=%d expected=32,32,32 empty=%u expected=1 first_bad_index=%d actual=%p expected=%p",
        stored, loaded, erased, empty, bad_index, bad_actual, bad_expected);
    xa_destroy(&xa);
    struct idr idr;
    idr_init(&idr); int ids[32];
    stored = loaded = erased = 0; bad_index = -1; bad_actual = bad_expected = NULL;
    for (int i = 0; i < 32; i++) {
        ids[i] = idr_alloc(&idr, &values[i], 1, 0, GFP_KERNEL);
        stored += ids[i] > 0;
        if (ids[i] <= 0 && bad_index < 0) { bad_index = i; bad_actual = ERR_PTR(ids[i]); }
    }
    for (int i = 0; i < 32; i++) {
        if (ids[i] <= 0) continue;
        void *actual = idr_find(&idr, ids[i]);
        loaded += actual == &values[i];
        if (actual != &values[i] && bad_index < 0) { bad_index = i; bad_actual = actual; bad_expected = &values[i]; }
        actual = idr_remove(&idr, ids[i]);
        erased += actual == &values[i];
        if (actual != &values[i] && bad_index < 0) { bad_index = i; bad_actual = actual; bad_expected = &values[i]; }
    }
    empty = idr_is_empty(&idr);
    check("idr allocate lookup remove", stored == 32 && loaded == 32 && erased == 32 && empty,
        "allocations=%d loads=%d removes=%d expected=32,32,32 empty=%u expected=1 first_bad_index=%d id=%d actual=%p expected=%p",
        stored, loaded, erased, empty, bad_index, bad_index >= 0 ? ids[bad_index] : 0, bad_actual, bad_expected);
    idr_destroy(&idr);
    idr_init_base(&idr, 1);
    int first = idr_alloc(&idr, &values[0], 1, 2, GFP_KERNEL);
    int fourth = idr_alloc(&idr, &values[1], 4, 5, GFP_KERNEL);
    check("idr base-one allocation", first == 1 && fourth == 4,
        "first=%d fourth=%d expected=1,4", first, fourth);
    unsigned int count = 0;
    void *entry;
    int id;
    bool ordered = true;
    idr_for_each_entry(&idr, entry, id) {
        ordered &= count < 2 && id == (count ? 4 : 1) && entry == &values[count];
        count++;
    }
    check("idr base-one integer iteration", ordered && count == 2,
        "ordered=%u count=%u expected=1,2", ordered, count);
    unsigned long next, tmp;
    count = 0; ordered = true;
    idr_for_each_entry_ul(&idr, entry, tmp, next) {
        ordered &= count < 2 && next == (count ? 4UL : 1UL) && entry == &values[count];
        count++;
    }
    check("idr base-one wide iteration", ordered && count == 2 && tmp == 0,
        "ordered=%u count=%u temporary=%lu expected=1,2,0", ordered, count, tmp);
    idr_destroy(&idr);
    void *p = kzalloc(32769, GFP_KERNEL);
    void *bad_zero = p ? memchr_inv(p, 0, 32769) : NULL;
    unsigned int bad_zero_byte = bad_zero ? *(u8 *)bad_zero : 0;
    size_t size = p ? ksize(p) : 0;
    bool ok = p && !bad_zero && size >= 32769;
    if (p) memset(p, 0xa5, 32769);
    void *q = p ? krealloc(p, 65536, GFP_KERNEL | __GFP_ZERO) : NULL;
    unsigned int preserved = q ? ((u8 *)q)[32768] : 0;
    void *bad_tail = q ? memchr_inv((u8 *)q + 32769, 0, 65536 - 32769) : NULL;
    unsigned int bad_tail_byte = bad_tail ? *(u8 *)bad_tail : 0;
    ok &= q && preserved == 0xa5 && !bad_tail;
    if (q) kfree(q); else kfree(p);
    check("kmalloc zero resize preserve and kfree", ok,
        "initial=%p resized=%p expected non-NULL size=%zu minimum=32769 zero_mismatch=%p byte=%#x expected=0 preserved=%#x expected=0xa5 tail_mismatch=%p byte=%#x expected=0",
        p, q, size, bad_zero, bad_zero_byte, preserved, bad_tail, bad_tail_byte);
    struct page *pages = alloc_pages(GFP_KERNEL | __GFP_ZERO, 1);
    void *address = pages ? page_address(pages) : NULL;
    struct page *virtual_page = pages ? virt_to_page(address) : NULL;
    struct page *physical_page = pages ? pfn_to_page(page_to_pfn(pages + 1)) : NULL;
    check("process pages alignment and page lookup", pages && !((uintptr_t)address & (PAGE_SIZE - 1)) &&
        virtual_page == pages && physical_page == pages + 1,
        "pages=%p expected non-NULL address=%p alignment=%lu remainder=%lu virtual_page=%p expected=%p physical_page=%p expected=%p",
        pages, address, PAGE_SIZE, (uintptr_t)address & (PAGE_SIZE - 1), virtual_page, pages,
        physical_page, pages ? pages + 1 : NULL);
    if (pages) __free_pages(pages, 1);
    struct completion entered; init_completion(&entered);
    struct task_struct *task = kthread_run(stop_worker, &entered, "test-stop");
    unsigned long ready = !IS_ERR(task) ? wait_for_completion_timeout(&entered, HZ) : 0;
    int stopped = !IS_ERR(task) ? kthread_stop(task) : PTR_ERR(task);
    check("kthread_run and stop a sleeping thread", ready && stopped == 31,
        "task=%p expected valid entered_remaining=%lu expected positive return=%d expected=31", task, ready, stopped);
    char bytes[8] = {0}; lkpi_size_t done = 0;
    int copyin = lkpi_darwin_copyin(NULL, bytes, 1);
    int copyout = lkpi_darwin_copyout(bytes, NULL, 1);
    int copyinstr = lkpi_darwin_copyinstr("abc", bytes, sizeof(bytes), &done);
    check("in-process copies and NULL rejection", copyin == EFAULT && copyout == EFAULT &&
        !copyinstr && done == 4 && !memcmp(bytes, "abc", 4),
        "copyin=%d copyout=%d expected=%d,%d copyinstr=%d expected=0 copied=%lu expected=4 bytes=%02x,%02x,%02x,%02x expected=61,62,63,00",
        copyin, copyout, EFAULT, EFAULT, copyinstr, done, (u8)bytes[0], (u8)bytes[1], (u8)bytes[2], (u8)bytes[3]);
}
static void test_device_memory(void)
{
    struct gpud_counts before, after;
    before = selftest_counters().counts;
    void *va = NULL, *handle = NULL, *mapping = NULL;
    void *md = lkpi_darwin_display_alloc(PAGE_SIZE, U64_MAX, &va, &handle);
    void *nonzero = md && va ? memchr_inv(va, 0, PAGE_SIZE) : NULL;
    bool ok = md && va && !nonzero;
    lkpi_u64 address = md ? lkpi_darwin_md_phys(md, 0) : 0;
    lkpi_u64 virtual_address = 0, bus = 0, reverse = 0;
    int translated = 0, reversed = 0;
    void *alias = NULL;
    u32 pattern = 0;
    if (md) {
        virtual_address = lkpi_darwin_kvtophys((char *)va + 123);
        translated = lkpi_darwin_dma_address(NULL, address + 123, &bus);
        if (translated) reversed = lkpi_darwin_cpu_address(NULL, bus, &reverse);
        alias = lkpi_darwin_map_phys(address + 64, 64, LKPI_CACHE_WC, &mapping);
        if (alias) {
            *(volatile u32 *)alias = 0x12345678;
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            pattern = ((volatile u32 *)va)[16];
            lkpi_darwin_unmap_phys(mapping);
        }
        ok &= address && !(address & (PAGE_SIZE - 1)) && virtual_address == address + 123 &&
            translated && reversed && reverse == address + 123 && alias == (char *)va + 64 && pattern == 0x12345678;
        lkpi_darwin_display_free(handle);
    }
    check("PIEGfx buffer and bus-address round trip", ok,
        "md=%p va=%p expected non-NULL nonzero=%p expected NULL address=%#llx alignment=%lu virtual_address=%#llx expected=%#llx translated=%d reversed=%d expected=1,1 bus=%#llx reverse=%#llx expected=%#llx alias=%p expected=%p pattern=%#x expected=0x12345678",
        md, va, nonzero, address, PAGE_SIZE, virtual_address, address + 123, translated, reversed,
        bus, reverse, address + 123, alias, va ? (char *)va + 64 : NULL, pattern);
    void *raw = lkpi_darwin_map_phys(0xdead0000, PAGE_SIZE, LKPI_CACHE_DEVICE, &mapping);
    check("raw physical map is refused", !raw, "address=0xdead0000 mapped=%p expected NULL", raw);
    if (raw) lkpi_darwin_unmap_phys(mapping);
    md = lkpi_darwin_shmem_alloc(PAGE_SIZE, &va, &mapping);
    address = md ? lkpi_darwin_md_phys(md, 0) : 0;
    translated = md ? lkpi_darwin_dma_address(NULL, address, &bus) : -EINVAL;
    reversed = translated == 1 ? lkpi_darwin_cpu_address(NULL, bus, &reverse) : 0;
    check("internal shmem has V3D DMA backing", md && va && address && translated == 1 && reversed == 1 && reverse == address,
        "md=%p va=%p expected non-NULL address=%#llx expected nonzero translated=%d reversed=%d expected=1,1 bus=%#llx reverse=%#llx expected=%#llx",
        md, va, address, translated, reversed, bus, reverse, address);
    if (md) lkpi_darwin_shmem_free(md, mapping);
    void *software = lkpi_darwin_malloc_pages(PAGE_SIZE);
    address = software ? lkpi_darwin_kvtophys(software) : 0;
    translated = address ? lkpi_darwin_dma_address(NULL, address, &bus) : -EINVAL;
    check("ordinary process pages are not device DMA", software && address && translated == 0,
        "pages=%p expected non-NULL address=%#llx expected nonzero translated=%d expected=0", software, address, translated);
    if (software) lkpi_darwin_free_pages(software, PAGE_SIZE);
    after = selftest_counters().counts;
    check("device memory resources released", before.buffers == after.buffers &&
        before.mappings == after.mappings && before.handles == after.handles,
        "buffers=%llu expected=%llu maps=%llu expected=%llu handles=%llu expected=%llu",
        after.buffers, before.buffers, after.mappings, before.mappings, after.handles, before.handles);
}
static void test_registry_values(void)
{
    int strings=gpud_test_registry_strings();
    check("registry text and binary properties",strings==0,"failed=%d expected=0",strings);
    __le32 address_cells = cpu_to_le32(2), size_cells = cpu_to_le32(2);
    __le64 ranges[4] = { cpu_to_le64(0xb04000), cpu_to_le64(0x20),
        cpu_to_le64(0x123456789abc0000ULL), cpu_to_le64(0x2000) };
    __le32 interrupts[3] = { cpu_to_le32(0), cpu_to_le32(107), cpu_to_le32(4) };
    struct property sizes = { .name = "#size-cells", .length = sizeof(size_cells), .value = &size_cells };
    struct property addresses = { .name = "#address-cells", .length = sizeof(address_cells), .value = &address_cells, .next = &sizes };
    struct property irqs = { .name = "interrupts", .length = sizeof(interrupts), .value = interrupts };
    struct property regs = { .name = "reg", .length = sizeof(ranges), .value = ranges, .next = &irqs };
    struct device_node parent = { .properties = &addresses };
    struct device_node node = { .parent = &parent, .properties = &regs, .full_name = "registry-test" };
    struct resource resource = {0};
    int error = of_address_to_resource(&node, 0, &resource);
    check("registry register address and size", error == 0 && resource.start == 0xb04000 && resource_size(&resource) == 0x20,
        "result=%d expected=0 address=%#llx expected=0xb04000 size=%#llx expected=0x20",
        error, resource.start, resource_size(&resource));
    error = of_address_to_resource(&node, 1, &resource);
    check("registry 64-bit register address", error == 0 && resource.start == 0x123456789abc0000ULL && resource_size(&resource) == 0x2000,
        "result=%d expected=0 address=%#llx expected=0x123456789abc0000 size=%#llx expected=0x2000",
        error, resource.start, resource_size(&resource));
    u64 native_address = 0;
    error = of_property_read_u64(&node, "reg", &native_address);
    check("registry typed 64-bit register value", !error && native_address == 0xb04000,
        "result=%d expected=0 value=%#llx expected=0xb04000", error, native_address);
    u32 irq_values[3] = {0};
    error = of_property_read_u32_array(&node, "interrupts", irq_values, 3);
    check("registry interrupt values", error == 0 && irq_values[0] == 0 && irq_values[1] == 107 && irq_values[2] == 4,
        "result=%d expected=0 values=%u,%u,%u expected=0,107,4", error, irq_values[0], irq_values[1], irq_values[2]);
    u32 indexed_irq = 0;
    error = of_property_read_u32_index(&node, "interrupts", 1, &indexed_irq);
    check("registry indexed interrupt value", error == 0 && indexed_irq == 107,
        "index=1 result=%d expected=0 value=%u expected=107", error, indexed_irq);
    error = of_property_read_u32_index(&node, "interrupts", 3, &indexed_irq);
    check("registry indexed interrupt bounds", error == -EOVERFLOW,
        "index=3 cells=3 result=%d expected=%d", error, -EOVERFLOW);
    regs.length--;
    error = of_address_to_resource(&node, 0, &resource);
    check("registry malformed range rejected", error == -EINVAL, "result=%d expected=%d bytes=%d", error, -EINVAL, regs.length);
}
static void test_registry_status(void)
{
    static const struct { const char *value; int length,available; } cases[]={
        {NULL,0,1},{"okay",5,1},{"ok",3,1},{"disabled",9,0},{"absent",7,0},
        {"reserved",9,0},{"",0,0},{"okay",4,0},{"okayX",6,0},{"okX",4,0},{"okay\0tail",10,1},
    };
    for (unsigned int i=0;i<ARRAY_SIZE(cases);i++) {
        struct property status={.name="status",.length=cases[i].length,.value=(void *)cases[i].value};
        struct device_node node={.properties=cases[i].value?&status:NULL};
        int actual=of_device_is_available(&node);
        check("registry node status",actual==cases[i].available,
            "case=%u value=%s bytes=%d present=%u available=%d expected=%d",i,cases[i].value?cases[i].value:"missing",cases[i].length,node.properties!=NULL,actual,cases[i].available);
    }
    int actual=of_device_is_available(NULL);
    check("null registry node unavailable",actual==0,"available=%d expected=0",actual);
}
static void test_registry_references(void)
{
    struct device_node *hdmi = of_find_compatible_node(NULL, NULL, "brcm,bcm2711-hdmi0");
    if (!hdmi) hdmi = of_find_compatible_node(NULL, NULL, "brcm,bcm2712-hdmi0");
    if (!check("registry HDMI node", hdmi != NULL, "node=%p expected non-NULL", hdmi)) return;
    u32 native = 0;
    int error = of_property_read_u32(hdmi, "AAPL,phandle", &native);
    struct device_node *identity = of_find_node_by_phandle(native);
    check("registry native phandle identity", !error && native && native == hdmi->phandle && identity == hdmi,
        "result=%d expected=0 native=%#x expected=%#x lookup=%p expected=%p", error, native, hdmi->phandle, identity, hdmi);
    int length = 0;
    const __be32 *ddc = of_get_property(hdmi, "ddc", &length);
    u32 reference = ddc && length >= 4 ? be32_to_cpup(ddc) : 0;
    struct device_node *provider = of_parse_phandle(hdmi, "ddc", 0);
    char path[512] = "";
    error = provider ? of_node_full_path(provider, path, sizeof(path)) : -ENODEV;
    check("FDT DDC reference resolves native phandle", reference && provider && !error && provider->phandle == reference,
        "property=%p bytes=%d minimum=4 reference=%#x provider=%p expected non-NULL phandle=%#x expected=%#x path_result=%d expected=0 path=%s",
        ddc, length, reference, provider, provider ? provider->phandle : 0, reference, error, path);
    struct of_phandle_args args = {0};
    error = of_parse_phandle_with_args(hdmi, "clocks", "#clock-cells", 0, &args);
    u32 cells = 0, raw_phandle = 0;
    int clock_length = 0;
    const __be32 *clocks = of_get_property(hdmi, "clocks", &clock_length);
    if (clocks && clock_length >= 4) raw_phandle = be32_to_cpup(clocks);
    int count_error = args.np ? of_property_read_u32(args.np, "#clock-cells", &cells) : -ENODEV;
    bool match = !error && args.np && raw_phandle == args.np->phandle && !count_error &&
        cells == (u32)args.args_count && args.args_count <= MAX_PHANDLE_ARGS && clock_length >= 4 * (1 + args.args_count);
    u32 first = clocks && clock_length >= 8 ? be32_to_cpup(clocks + 1) : 0;
    if (args.args_count) match &= args.args[0] == first;
    check("FDT clock provider and specifier", match,
        "result=%d count_result=%d expected=0,0 provider=%p expected non-NULL phandle=%#x expected=%#x cells=%u arguments=%d maximum=%u property_bytes=%d minimum=%d first_arg=%#x expected=%#x",
        error, count_error, args.np, args.np ? args.np->phandle : 0, raw_phandle, cells, args.args_count,
        MAX_PHANDLE_ARGS, clock_length, 4 * (1 + args.args_count), args.args[0], first);
}
static void test_mode_order(void)
{
    struct drm_device device = {0};
    struct drm_connector connector = { .dev = &device };
    mutex_init(&device.mode_config.mutex);
    INIT_LIST_HEAD(&connector.modes);
    INIT_LIST_HEAD(&connector.probed_modes);
    mutex_lock(&device.mode_config.mutex);
    unsigned int widths[] = {3840, 1920, 4096, 1920};
    unsigned int heights[] = {2160, 1080, 2160, 1080};
    struct drm_display_mode *mode, *next;
    unsigned int created = 0;
    for (unsigned int i = 0; i < ARRAY_SIZE(widths); i++) {
        mode = drm_mode_create(&device);
        if (!mode) break;
        mode->hdisplay = widths[i]; mode->vdisplay = heights[i];
        mode->htotal = widths[i] + 80; mode->vtotal = heights[i] + 20;
        mode->clock = widths[i] * 100;
        mode->type = DRM_MODE_TYPE_DRIVER | (i == 0 ? DRM_MODE_TYPE_PREFERRED : 0);
        drm_mode_probed_add(&connector, mode);
        created++;
    }
    if (!check("mode probe fixture", created == 4, "created=%u expected=4", created)) goto finish;
    drm_connector_list_update(&connector);
    unsigned int merged = 0;
    list_for_each_entry_safe(mode, next, &connector.modes, head) {
        merged++;
        if (mode->type & DRM_MODE_TYPE_PREFERRED) {
            list_del(&mode->head);
            drm_mode_destroy(&device, mode);
        }
    }
    check("duplicate probe modes merge", merged == 3, "modes=%u expected=3", merged);
    drm_mode_sort(&connector.modes);
    const struct drm_display_mode *fallback = gpud_connector_fallback_mode(&connector, 8192, 8192);
    struct drm_display_mode *largest = list_first_entry(&connector.modes, struct drm_display_mode, head);
    check("fallback prefers smooth modes after preferred mode is pruned", fallback && fallback->hdisplay == 1920 &&
        fallback->vdisplay == 1080 && fallback->gpud_probe_order == 2 && largest->hdisplay == 4096,
        "fallback=%p expected non-NULL width=%u expected=1920 height=%u expected=1080 order=%u expected=2 first_sorted_width=%u expected=4096",
        fallback, fallback ? fallback->hdisplay : 0, fallback ? fallback->vdisplay : 0,
        fallback ? fallback->gpud_probe_order : 0, largest->hdisplay);
    fallback = gpud_connector_fallback_mode(&connector, 1280, 720);
    check("fallback obeys size limit", !fallback, "mode=%p expected=NULL width_limit=1280 height_limit=720", fallback);
    list_for_each_entry(mode, &connector.modes, head) mode->status = MODE_STALE;
    mode = drm_mode_create(&device);
    if (!check("mode reprobe fixture", mode != NULL, "mode=%p expected non-NULL", mode)) goto finish;
    mode->hdisplay = 1920; mode->vdisplay = 1080;
    mode->htotal = 2000; mode->vtotal = 1100; mode->clock = 192000;
    mode->type = DRM_MODE_TYPE_DRIVER;
    drm_mode_probed_add(&connector, mode);
    drm_connector_list_update(&connector);
    fallback = gpud_connector_fallback_mode(&connector, 8192, 8192);
    check("reprobe uses the current source order", fallback && fallback->hdisplay == 1920 && fallback->gpud_probe_order == 1,
        "mode=%p expected non-NULL width=%u expected=1920 order=%u expected=1", fallback,
        fallback ? fallback->hdisplay : 0, fallback ? fallback->gpud_probe_order : 0);
finish:
    list_for_each_entry_safe(mode, next, &connector.probed_modes, head) {
        list_del(&mode->head); drm_mode_destroy(&device, mode);
    }
    list_for_each_entry_safe(mode, next, &connector.modes, head) {
        list_del(&mode->head); drm_mode_destroy(&device, mode);
    }
    mutex_unlock(&device.mode_config.mutex);
    mutex_destroy(&device.mode_config.mutex);
}
int gpud_selftest_lkpi(void)
{
    test.passed = test.failed = 0;
    test_locks(); test_waits(); test_wait_buckets(); test_workqueues(); test_timing(); test_rcu(); test_memory_and_ids(); test_device_memory();
    test_registry_values(); test_registry_status(); test_registry_references();
    test_mode_order();
    check("timer scheduling policy accepted", selftest_counters().scheduling_errors == 0,
        "policy_errors=%u expected=0", selftest_counters().scheduling_errors);
    int timers = lkpi_timer_pending_count(true);
    bool quiet = lkpi_workqueues_quiet(true);
    check("no test timers or workqueues left", !timers && quiet, "pending_timers=%d expected=0 workqueues_quiet=%u expected=1", timers, quiet);
    pr_info("selftest-lkpi: %u passed, %u failed\n", test.passed, test.failed);
    return test.failed ? 1 : 0;
}
