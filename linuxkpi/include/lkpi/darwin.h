/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_DARWIN_H
#define _LKPI_DARWIN_H
#include "gpud_abi_compat.h"
#include "gpud_io.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned long lkpi_size_t;
typedef unsigned long long lkpi_u64;

#define LKPI_WAIT_UNINT 0
#define LKPI_WAIT_KILLABLE 1
#define LKPI_WAIT_SIGNAL 2

#define LKPI_CACHE_DEFAULT 0
#define LKPI_CACHE_WC 1
#define LKPI_CACHE_NOCACHE 2
#define LKPI_CACHE_DEVICE 3

static inline int lkpi_darwin_mali_power(unsigned int operation, unsigned int *state)
{
    return lkpi_errno_from_bsd(gpud_platform_gpu_power(operation, state));
}
static inline int lkpi_darwin_mali_suspend(void)
{
    return lkpi_errno_from_bsd(gpud_platform_gpu_power(GPUD_POWER_SUSPEND, NULL));
}
int lkpi_darwin_mali_clock(lkpi_u64 *rate);
int lkpi_darwin_gpu_clock(lkpi_u64 *rate, lkpi_u64 *minimum, lkpi_u64 *maximum);
int lkpi_clk_v3d_request(unsigned long rate);
static inline int lkpi_darwin_v3d_power(unsigned int operation, unsigned int *state)
{
    return lkpi_errno_from_bsd(gpud_platform_gpu_power(operation, state));
}

void *lkpi_darwin_malloc(lkpi_size_t size, int zero);
void lkpi_darwin_free(void *p, lkpi_size_t size);
unsigned long long lkpi_darwin_allocations(void);
static inline void *lkpi_darwin_malloc_pages(lkpi_size_t size) { return gpud_platform_malloc_pages(size); }
static inline void lkpi_darwin_free_pages(void *p, lkpi_size_t size) { gpud_platform_free_pages(p, size); }
static inline lkpi_u64 lkpi_darwin_kvtophys(const void *va) { return gpud_platform_kvtophys(va); }

static inline void *lkpi_darwin_dma_alloc(lkpi_size_t size, void **va) { return gpud_platform_dma_alloc(size, ~0ULL, va); }
static inline void *lkpi_darwin_dma_alloc_contig(lkpi_size_t size, lkpi_u64 mask, int wc, void **va)
{
    (void)wc;
    return gpud_platform_dma_alloc(size, mask, va);
}
static inline void *lkpi_darwin_display_alloc(lkpi_size_t size, lkpi_u64 mask, void **va, void **handle)
{
    void *md = gpud_platform_dma_alloc(size, mask, va);
    *handle = md;
    return md;
}
static inline void lkpi_darwin_display_free(void *handle) { gpud_platform_memory_free(handle); }
void *lkpi_darwin_shmem_alloc(lkpi_size_t size, void **va, void **map);
static inline void lkpi_darwin_shmem_free(void *md, void *map) { (void)map; gpud_platform_memory_free(md); }
static inline void lkpi_darwin_dma_free(void *md) { gpud_platform_memory_free(md); }
static inline lkpi_u64 lkpi_darwin_md_phys(void *md, lkpi_u64 offset) { return gpud_platform_md_phys(md, offset); }
static inline void lkpi_darwin_cache_flush_phys(lkpi_u64 pa, lkpi_size_t len) { gpud_platform_cache_flush_phys(pa, len); }
static inline void *lkpi_darwin_gpu_alloc(lkpi_size_t size, lkpi_u64 mask, void **va)
{
    return gpud_gpu_alloc(size, mask, GPUD_GPU_ALLOC_CONTIGUOUS, NULL, va);
}
void *lkpi_darwin_gpu_alloc_account(lkpi_size_t size, lkpi_u64 mask, unsigned int flags,
    struct gpud_gpu_account *account, void **va, int *error);
static inline void *lkpi_darwin_gpu_alloc_charged(lkpi_size_t size, lkpi_u64 mask, void **va,
    struct gpud_gpu_account *account, int *error)
{
    return lkpi_darwin_gpu_alloc_account(size, mask, 0, account, va, error);
}
static inline void *lkpi_darwin_gpu_table_alloc(lkpi_size_t size, lkpi_u64 mask, void **va,
    struct gpud_gpu_account *account, int *error)
{
    return lkpi_darwin_gpu_alloc_account(size, mask,
        GPUD_GPU_ALLOC_CONTIGUOUS | GPUD_GPU_ALLOC_CACHED | GPUD_GPU_ALLOC_ALL_SPACES, account, va, error);
}

extern __thread int lkpi_darwin_profiling;
void lkpi_darwin_profile_io(lkpi_u64 started);
static inline lkpi_u64 lkpi_darwin_io_read(const volatile void *address, unsigned int width)
{
    if (!lkpi_darwin_profiling) return gpud_platform_io_read(address, width);
    lkpi_u64 started = gpud_platform_uptime_ns();
    lkpi_u64 value = gpud_platform_io_read(address, width);
    lkpi_darwin_profile_io(started);
    return value;
}
static inline void lkpi_darwin_io_write(lkpi_u64 value, volatile void *address, unsigned int width)
{
    if (!lkpi_darwin_profiling) {
        gpud_platform_io_write(value, address, width);
        return;
    }
    lkpi_u64 started = gpud_platform_uptime_ns();
    gpud_platform_io_write(value, address, width);
    lkpi_darwin_profile_io(started);
}
static inline void lkpi_darwin_io_copy(void *to, const void *from, lkpi_size_t count, int direction, int fill)
{
    gpud_platform_io_copy(to, from, count, direction, fill);
}
static inline void *lkpi_darwin_map_phys(lkpi_u64 pa, lkpi_size_t size, int cache, void **handle)
{
    (void)cache;
    return gpud_platform_map_phys(pa, size, handle);
}
static inline void lkpi_darwin_unmap_phys(void *handle) { gpud_platform_unmap_phys(handle); }

static inline int lkpi_darwin_dma_address(void *service, lkpi_u64 pa, lkpi_u64 *bus)
{
    (void)service;
    return gpud_platform_dma_address(pa, (uint64_t *)bus);
}
static inline int lkpi_darwin_cpu_address(void *service, lkpi_u64 bus, lkpi_u64 *pa)
{
    (void)service;
    return gpud_platform_cpu_address(bus, (uint64_t *)pa);
}
int lkpi_darwin_dma_reach(void *service, lkpi_u64 *reach);
int lkpi_darwin_mem_range(void *service, int index, lkpi_u64 *pa, lkpi_u64 *len);
int lkpi_darwin_irq_count(void *service);
void *lkpi_darwin_irq_attach(void *service, int source, void (*fn)(void *), void *arg, const char *name);
static inline void lkpi_darwin_irq_enable(void *irq) { gpud_platform_irq_enable(irq); }
static inline void lkpi_darwin_irq_disable(void *irq) { gpud_platform_irq_disable(irq); }
static inline void lkpi_darwin_irq_sync(void *irq) { gpud_platform_irq_sync(irq); }
static inline void lkpi_darwin_irq_detach(void *irq) { gpud_platform_irq_detach(irq); }
int lkpi_darwin_firmware_property(unsigned int tag, void *data, unsigned int len);

static inline int lkpi_darwin_thread_start(void (*fn)(void *), void *arg, unsigned int flags)
{
    return lkpi_errno_from_bsd(gpud_platform_thread_start(fn, arg, flags));
}
static inline lkpi_u64 lkpi_darwin_uptime_ns(void) { return gpud_platform_uptime_ns(); }
__attribute__((__noreturn__)) static inline void lkpi_darwin_panic(const char *s) { gpud_platform_panic(s); }

void *lkpi_darwin_current_thread(void);
lkpi_u64 lkpi_darwin_thread_id(void);
void lkpi_darwin_prepare_wait(const void *event, int mode, lkpi_u64 deadline_ns);
int lkpi_darwin_block(void);
void lkpi_darwin_wakeup(const void *event, int one);
void lkpi_darwin_yield(void);
void lkpi_darwin_thread_done(void);

lkpi_u64 lkpi_darwin_monotonic_ns(void);
lkpi_u64 lkpi_darwin_realtime_ns(void);
void lkpi_darwin_delay_us(lkpi_u64 us);

struct lkpi_darwin_profile {
    lkpi_u64 wait_ns, delay_ns, firmware_ns, register_ns, probe_ns, probe_max_ns, dt_ns;
    unsigned int waits, delays, firmware_calls, probes, dt_nodes;
    char probe_max[40];
};
void lkpi_darwin_profile_begin(struct lkpi_darwin_profile *profile);
void lkpi_darwin_profile_end(struct lkpi_darwin_profile *profile);
struct lkpi_darwin_profile *lkpi_darwin_profile(void);
void lkpi_darwin_profile_probe(const char *name, lkpi_u64 ns);

void lkpi_darwin_poll_wakeup(int kind, void *poller, unsigned int events);

void *lkpi_darwin_of_root(void);
int lkpi_darwin_of_children(void *entry, int (*add)(void *context, void *child), void *context);
void lkpi_darwin_of_put(void *entry);
void lkpi_darwin_of_name(void *entry, char *buf, int size);
int lkpi_darwin_of_prop(void *entry, int index, char *name, int namesize, const void **value, int *len);
void *lkpi_darwin_service(void *entry);
void lkpi_darwin_service_release(void *service);
const char *gpud_service_path(void *service, char *path, unsigned long size);

long lkpi_darwin_boot_arg(const char *name, long def);
const char *lkpi_darwin_boot_args(void);
void lkpi_darwin_log(const char *s);
void lkpi_darwin_backtrace(const char *s);

int lkpi_darwin_copyin(const void *src, void *dst, lkpi_size_t len);
int lkpi_darwin_copyout(const void *src, void *dst, lkpi_size_t len);
int lkpi_darwin_copyinstr(const void *src, void *dst, lkpi_size_t len, lkpi_size_t *done);

int lkpi_darwin_pid(void);
void lkpi_darwin_procname(char *buf, int size);
int lkpi_darwin_signal_pending(void);
int lkpi_darwin_fatal_signal_pending(void);
int lkpi_darwin_exiting(void);
int lkpi_darwin_suser(void);
int lkpi_darwin_cpu(void);
#ifdef __cplusplus
}
#endif
#endif
