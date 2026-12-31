/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#include <errno.h>
#include <execinfo.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>
#include "lkpi/darwin.h"
#include "gpud.h"
#include "gpud_gpu_backend.h"
#include <pie/gpud_gpu.h>
#include <PIEGfx.h>

struct process_thread {
    pthread_cond_t condition;
    const void *event;
    uint64_t deadline, id;
    int armed, woken, timedout;
    struct process_thread *next;
};
#define WAIT_BUCKETS 256
struct wait_bucket {
    pthread_mutex_t lock;
    struct process_thread *head, **tail;
};
static struct wait_bucket wait_buckets[WAIT_BUCKETS];
static pthread_once_t wait_once = PTHREAD_ONCE_INIT;
static void init_wait_buckets(void)
{
    for (unsigned int i = 0; i < WAIT_BUCKETS; i++) {
        if (pthread_mutex_init(&wait_buckets[i].lock, NULL)) abort();
        wait_buckets[i].tail = &wait_buckets[i].head;
    }
}
static struct wait_bucket *event_bucket(const void *event)
{
    pthread_once(&wait_once, init_wait_buckets);
    uintptr_t value = (uintptr_t)event;
    value ^= value >> 13;
    value ^= value >> 7;
    return &wait_buckets[(value >> 3) & (WAIT_BUCKETS - 1)];
}
static pthread_key_t thread_key;
static pthread_once_t thread_once = PTHREAD_ONCE_INIT;
static _Thread_local struct process_thread *this_thread;
static uint64_t next_id;
static void unlink_wait(struct wait_bucket *bucket, struct process_thread *t)
{
    struct process_thread **p = &bucket->head;
    while (*p && *p != t)
        p = &(*p)->next;
    if (*p) {
        *p = t->next;
        if (bucket->tail == &t->next)
            bucket->tail = p;
    }
    t->next = NULL;
    t->armed = 0;
}

static void destroy_thread(void *p)
{
    struct process_thread *t = p;
    gpud_task_thread_exit();
    struct wait_bucket *bucket = event_bucket(t->event);
    pthread_mutex_lock(&bucket->lock);
    unlink_wait(bucket, t);
    pthread_mutex_unlock(&bucket->lock);
    pthread_cond_destroy(&t->condition);
    this_thread = NULL;
    free(t);
}

static void init_thread_key(void)
{
    if (pthread_key_create(&thread_key, destroy_thread))
        abort();
}

static struct process_thread *self(void)
{
    if (!this_thread) {
        pthread_once(&thread_once, init_thread_key);
        struct process_thread *t = calloc(1, sizeof(*t));
        if (!t || pthread_cond_init(&t->condition, NULL))
            abort();
        t->id = __atomic_add_fetch(&next_id, 1, __ATOMIC_RELAXED);
        this_thread = t;
        if (pthread_setspecific(thread_key, t))
            abort();
    }
    return this_thread;
}

void *lkpi_darwin_current_thread(void) { return self(); }
lkpi_u64 lkpi_darwin_thread_id(void) { return self()->id; }

void lkpi_darwin_prepare_wait(const void *event, int mode, lkpi_u64 deadline)
{
    (void)mode;
    struct process_thread *t = self();
    struct wait_bucket *old = event_bucket(t->event);
    pthread_mutex_lock(&old->lock);
    unlink_wait(old, t);
    pthread_mutex_unlock(&old->lock);
    struct wait_bucket *bucket = event_bucket(event);
    pthread_mutex_lock(&bucket->lock);
    t->event = event;
    t->deadline = deadline;
    t->woken = 0;
    t->timedout = deadline && gpud_platform_uptime_ns() >= deadline;
    if (!t->timedout) {
        t->armed = 1;
        *bucket->tail = t;
        bucket->tail = &t->next;
    }
    pthread_mutex_unlock(&bucket->lock);
}

static __thread struct lkpi_darwin_profile *profile;
static __thread uint64_t profile_register_ns;
__thread int lkpi_darwin_profiling;
void lkpi_darwin_profile_io(lkpi_u64 started) { profile_register_ns += gpud_platform_uptime_ns() - started; }
void lkpi_darwin_profile_begin(struct lkpi_darwin_profile *p)
{
    memset(p, 0, sizeof(*p));
    profile_register_ns = 0;
    profile = p;
    lkpi_darwin_profiling = 1;
}
void lkpi_darwin_profile_end(struct lkpi_darwin_profile *p)
{
    if (profile != p) return;
    p->register_ns = profile_register_ns;
    profile = NULL;
    lkpi_darwin_profiling = 0;
}
static unsigned long long allocations;
void *lkpi_darwin_malloc(lkpi_size_t size, int zero)
{
    void *p = zero ? calloc(1, size) : malloc(size);
    if (p) __atomic_add_fetch(&allocations, 1, __ATOMIC_RELAXED);
    return p;
}
void lkpi_darwin_free(void *p, lkpi_size_t size)
{
    (void)size;
    if (!p) return;
    __atomic_sub_fetch(&allocations, 1, __ATOMIC_RELAXED);
    free(p);
}
void *lkpi_darwin_shmem_alloc(lkpi_size_t size, void **va, void **map)
{
    *map = NULL;
    if (gpud_gpu_driver() == GPUD_GPU_DRIVER_VENDOR) return gpud_gpu_alloc(size, gpud_gpu_dma_mask(), 0, NULL, va);
    unsigned int flags = gpud_gpu_driver() == GPUD_GPU_DRIVER_PANFROST ? 0 : GPUD_GPU_ALLOC_CONTIGUOUS;
    return gpud_gpu_alloc(size, UINT32_MAX, flags, NULL, va);
}
static int mali_clock(lkpi_u64 *rate)
{
    struct gpud_target_info target;
    struct gpud_clock_info info;
    *rate = 0;
    if (gpud_platform_target(kPIEGfxTargetMali, &target) || !(target.flags & kPIEGfxTargetAvailable)) return -ENODEV;
    int error = gpud_platform_clock_get(kPIEGfxClockGPU, GPUD_CLOCK_RANGE, &info);
    if (error) return error;
    if (info.flags) return -EIO;
    if (!info.minimum_hz || info.minimum_hz != info.maximum_hz || (info.rate_hz && info.rate_hz != info.minimum_hz))
        return -ERANGE;
    *rate = info.minimum_hz;
    return 0;
}
int lkpi_darwin_mali_clock(lkpi_u64 *rate) { return lkpi_errno_from_bsd(mali_clock(rate)); }
int lkpi_darwin_gpu_clock(lkpi_u64 *rate, lkpi_u64 *minimum, lkpi_u64 *maximum)
{
    struct gpud_clock_info now, range;
    *rate = *minimum = *maximum = 0;
    int error = gpud_platform_clock_get(kPIEGfxClockGPU, 0, &now);
    if (!error) error = gpud_platform_clock_get(kPIEGfxClockGPU, GPUD_CLOCK_RANGE, &range);
    if (error) return lkpi_errno_from_bsd(error);
    *rate = now.rate_hz;
    *minimum = range.minimum_hz;
    *maximum = range.maximum_hz;
    return 0;
}
void *lkpi_darwin_gpu_alloc_account(lkpi_size_t size, lkpi_u64 mask, unsigned int flags,
    struct gpud_gpu_account *account, void **va, int *error)
{
    errno = 0;
    void *memory = gpud_gpu_alloc(size, mask, flags, account, va);
    *error = memory ? 0 : lkpi_errno_from_bsd(errno == ENOSPC ? -ENOSPC : -ENOMEM);
    return memory;
}
unsigned long long lkpi_darwin_allocations(void) { return __atomic_load_n(&allocations, __ATOMIC_RELAXED); }
static __thread unsigned int io_depth;
void lkpi_darwin_io_scope(int delta) { io_depth += (unsigned int)delta; }
int lkpi_darwin_io_depth(void) { return io_depth != 0; }
struct lkpi_darwin_profile *lkpi_darwin_profile(void) { return profile; }
void lkpi_darwin_profile_probe(const char *name, lkpi_u64 ns)
{
    if (!profile) return;
    profile->probes++;
    profile->probe_ns += ns;
    if (ns < profile->probe_max_ns) return;
    profile->probe_max_ns = ns;
    strlcpy(profile->probe_max, name ? name : "unnamed", sizeof(profile->probe_max));
}
static int block_thread(void);
int lkpi_darwin_block(void)
{
    if (!profile) return block_thread();
    uint64_t start = gpud_platform_uptime_ns();
    int result = block_thread();
    if (profile) { profile->waits++; profile->wait_ns += gpud_platform_uptime_ns() - start; }
    return result;
}
static int block_thread(void)
{
    struct process_thread *t = self();
    int result = 0;
    struct wait_bucket *bucket = event_bucket(t->event);
    pthread_mutex_lock(&bucket->lock);
    while (t->armed && !t->woken) {
        if (!t->deadline) {
            int error = pthread_cond_wait(&t->condition, &bucket->lock);
            if (error)
                abort();
        } else {
            uint64_t now = gpud_platform_uptime_ns();
            if (now >= t->deadline) {
                result = 1;
                break;
            }
            uint64_t left = t->deadline - now;
            struct timespec relative = { (time_t)(left / 1000000000), (long)(left % 1000000000) };
            int error = pthread_cond_timedwait_relative_np(&t->condition, &bucket->lock, &relative);
            if (error && error != ETIMEDOUT)
                abort();
        }
    }
    if (t->timedout)
        result = 1;
    unlink_wait(bucket, t);
    t->event = NULL;
    t->woken = t->timedout = 0;
    pthread_mutex_unlock(&bucket->lock);
    return result;
}

void lkpi_darwin_wakeup(const void *event, int one)
{
    struct wait_bucket *bucket = event_bucket(event);
    pthread_mutex_lock(&bucket->lock);
    for (struct process_thread *t = bucket->head, *next; t; t = next) {
        next = t->next;
        if (t->event != event)
            continue;
        if (t->deadline && gpud_platform_uptime_ns() >= t->deadline) {
            t->timedout = 1;
            unlink_wait(bucket, t);
            pthread_cond_signal(&t->condition);
            continue;
        }
        t->woken = 1;
        unlink_wait(bucket, t);
        pthread_cond_signal(&t->condition);
        if (one)
            break;
    }
    pthread_mutex_unlock(&bucket->lock);
}
void lkpi_darwin_yield(void) { sched_yield(); }

static uint64_t clock_ns(clockid_t clock)
{
    struct timespec ts;
    if (clock_gettime(clock, &ts))
        abort();
    return (uint64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
lkpi_u64 lkpi_darwin_monotonic_ns(void) { return clock_ns(CLOCK_MONOTONIC); }
lkpi_u64 lkpi_darwin_realtime_ns(void) { return clock_ns(CLOCK_REALTIME); }
void lkpi_darwin_delay_us(lkpi_u64 us)
{
    uint64_t start = gpud_platform_uptime_ns();
    if (us > UINT64_MAX / 1000)
        abort();
    while (gpud_platform_uptime_ns() - start < us * 1000)
        __asm__ volatile("yield");
    if (profile) { profile->delays++; profile->delay_ns += gpud_platform_uptime_ns() - start; }
}

void lkpi_darwin_thread_done(void)
{
    struct process_thread *t = this_thread;
    if (t) {
        pthread_setspecific(thread_key, NULL);
        destroy_thread(t);
    }
    gpud_task_thread_exit();
}
void lkpi_darwin_log(const char *s)
{
    fputs(s, stderr);
    syslog(LOG_INFO, "%s", s);
}
void lkpi_darwin_backtrace(const char *s)
{
    void *frames[32];
    fprintf(stderr, "%s\n", s);
    int n = backtrace(frames, 32);
    backtrace_symbols_fd(frames, n, STDERR_FILENO);
}
int lkpi_darwin_copyin(const void *src, void *dst, lkpi_size_t len)
{
    if (!src || !dst)
        return EFAULT;
    memmove(dst, src, len);
    return 0;
}
int lkpi_darwin_copyout(const void *src, void *dst, lkpi_size_t len)
{
    return lkpi_darwin_copyin(src, dst, len);
}
int lkpi_darwin_copyinstr(const void *src, void *dst, lkpi_size_t len, lkpi_size_t *done)
{
    if (done)
        *done = 0;
    if (!src || !dst)
        return EFAULT;
    size_t n = strnlen(src, len);
    size_t copied = n < len ? n + 1 : len;
    memmove(dst, src, copied);
    if (done)
        *done = copied;
    return n < len ? 0 : ENAMETOOLONG;
}
int lkpi_darwin_pid(void) { return getpid(); }
void lkpi_darwin_procname(char *buf, int size)
{
    if (size > 0)
        strlcpy(buf, "pie-gpud", (size_t)size);
}
int lkpi_darwin_signal_pending(void) { return 0; }
int lkpi_darwin_fatal_signal_pending(void) { return 0; }
int lkpi_darwin_exiting(void) { return 0; }
int lkpi_darwin_suser(void) { return 1; }
int lkpi_darwin_cpu(void) { return 0; }
long lkpi_darwin_boot_arg(const char *name, long def) { (void)name; return def; }
const char *lkpi_darwin_boot_args(void) { return ""; }
void lkpi_darwin_poll_wakeup(int kind, void *poller, unsigned int events)
{
    (void)kind; (void)poller; (void)events;
    fprintf(stderr, "pie-gpud: U3 external event delivery unavailable\n");
}
int piegpu_gpu_suspend_drain(int (*idle)(void *), void *context, unsigned long long deadline,
    unsigned long long (*now)(void), void (*pause)(void))
{
    for (;;) {
        if (idle(context)) return 0;
        if (now() >= deadline) return idle(context) ? 0 : lkpi_errno_from_bsd(-ETIMEDOUT);
        pause();
    }
}
static unsigned long long reach_sessions;
unsigned long long piegpu_gpu_reach_session(void) { return __atomic_add_fetch(&reach_sessions, 1, __ATOMIC_RELAXED); }
