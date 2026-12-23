/* SPDX-License-Identifier: BSD-2-Clause */

/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#include "gpud_device.h"
#include <linux/kernel.h>
#include <linux/dma-buf.h>
#include <linux/dma-fence.h>
#include "gpud_fence_wake.h"
#include <linux/dma-resv.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include <linux/pm_runtime.h>
#include <linux/rcupdate.h>
#include <linux/xarray.h>
#include <linux/platform_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_prime.h>
#include <drm/drm_syncobj.h>
#include <lkpi/darwin.h>
#include <lkpi/file.h>
#include <lkpi/lkpi.h>
#include <lkpi/panfrost.h>
#include <lkpi/pie_panfrost.h>
#include "uapi/drm/panfrost_drm.h"
#include "gpud.h"
#include "gpud_gpu_backend.h"
#include "gpud_gpu_memory.h"
#include "gpud_gpu_driver.h"
#include "gpud_gpu_lifecycle.h"
#include "gpud_gpu_exec.h"
#include "gpud_timeline.h"

_Static_assert(sizeof(struct gpud_gpu_panfrost_submit)==sizeof(struct drm_panfrost_submit),"Panfrost submit layout");
_Static_assert(sizeof(struct gpud_gpu_get_param)==sizeof(struct drm_panfrost_get_param),"Panfrost parameter layout");
static struct drm_device *pf_gpu;
static struct drm_minor *pf_render;
static unsigned int pf_stage;
static int pf_error, pf_suspending;
static unsigned long long pf_stop_retry;
int lkpi_module_init_drm_sched_fence_slab_init(void);
void lkpi_module_exit_drm_sched_fence_slab_fini(void);
int lkpi_module_init_panfrost_driver_init(void);
void lkpi_module_exit_panfrost_driver_exit(void);
static int pf_ioctl(struct gpu_session *s,unsigned int op,void *data)
{ return drm_ioctl(s->file,op,(unsigned long)data); }
static int pf_drain(int force,unsigned long long until)
{
    struct panfrost_device *native=pf_gpu->dev_private;
    int error=pie_panfrost_job_drain(native);
    int failed=gpud_gpu_device_error();
    if (failed) return failed;
    if (error!=-EBUSY || force<2) return error;
    for (;;) {
        while (!gpud_gpu_device_error() && lkpi_darwin_uptime_ns()<until &&
            (!pie_panfrost_jobs_idle(pf_gpu) || pie_panfrost_recovery_busy(native))) usleep_range(1000,2000);
        failed=gpud_gpu_device_error();
        if (failed) return failed;
        error=pie_panfrost_job_drain(native);
        failed=gpud_gpu_device_error();
        if (failed) return failed;
        if (error!=-EBUSY || lkpi_darwin_uptime_ns()>=until) break;
        usleep_range(1000,2000);
    }
    if (error==-EBUSY) pr_err("Panfrost stop after %u ms: %s; the jobs stay queued\n",GPUD_PANFROST_STOP_DRAIN_MS,
        pie_panfrost_recovery_busy(native)?"recovery busy":"jobs running");
    return error;
}
static int pf_stop(int force)
{
    if (gpud_gpu_device_error()) return -EIO;
    if (pf_suspending || gpud_gpu_session_count()) return -EBUSY;
    pf_stop_retry=0;
    if (pf_gpu) {
        unsigned long long until=lkpi_darwin_uptime_ns()+GPUD_PANFROST_STOP_DRAIN_MS*1000000ULL;
        int unpowered=pm_runtime_status_suspended(pf_gpu->dev);
        int error=unpowered?0:pie_panfrost_wake(pf_gpu);
        if (!error) {
            error=pf_drain(force,until);
            if (!unpowered) pm_runtime_put_autosuspend(pf_gpu->dev);
        }
        if (error==-EBUSY && !gpud_gpu_device_error() && !gpud_gpu_retirement_error()) {
            pf_stop_retry=lkpi_darwin_uptime_ns()+GPUD_PANFROST_IDLE_MS*1000000ULL;
            return force?error:0;
        }
        if (error) return error;
        gpud_gpu_surface_flush(); rcu_barrier();
        if (unpowered) pie_panfrost_unpowered(pf_gpu);
    }
    gpud_gpu_reach_register(NULL);
    if (pf_stage>=4) { gpud_minors_lock(); lkpi_module_exit_panfrost_driver_exit(); gpud_minors_unlock(); }
    pf_gpu=NULL; pf_render=NULL;
    if (pf_stage>=3) lkpi_module_exit_drm_sched_fence_slab_fini();
    if (pf_stage>=2) gpud_gpu_surface_fini();
    int error=pf_stage?lkpi_darwin_mali_power(1,NULL):0;
    if (!error) gpud_gpu_retire_buffers();
    if (error) { gpud_gpu_retirement_fail(error); pf_error=error; }
    pf_stage=0;
    gpud_gpu_state_set(GPUD_GPU_SUSPENDED,error);
    return error;
}
static int pf_initialize(void) { return lkpi_darwin_mali_power(3,NULL); }
static void pf_runtime_policy(struct drm_device *device)
{
    pm_runtime_set_autosuspend_delay(device->dev,GPUD_PANFROST_IDLE_MS);
    pm_runtime_use_autosuspend(device->dev);
}
static int pf_start(void)
{
    if (gpud_gpu_device_error()) return -EIO;
    if (pf_error || gpud_gpu_retirement_error()) return pf_error?:gpud_gpu_retirement_error();
    if (pf_gpu) { pf_stop_retry=0; return 0; }
    if (!gpud_graphics_ready()) return -ENODEV;
    unsigned int state=GPUD_GPU_POWER_UNKNOWN;
    int error=lkpi_darwin_mali_power(GPUD_POWER_ON,&state);
    if (((error==-EBUSY && state==GPUD_GPU_POWER_OFF) || error==-ECANCELED) &&
        !gpud_gpu_device_error() && !gpud_gpu_retirement_error())
        return -EINPROGRESS;
    if (error && (state!=GPUD_GPU_POWER_ON || gpud_gpu_retirement_error())) return error;
    pf_stage=1;
    if (error) goto fail;
    error=gpud_gpu_surface_init();
    if (error) goto fail;
    pf_stage=2;
    error=lkpi_module_init_drm_sched_fence_slab_init();
    if (error) goto fail;
    pf_stage=3;
    int registered=0;
    pf_render=lkpi_gpu_bind(lkpi_module_init_panfrost_driver_init,"panfrost",&registered,&error);
    if (registered) pf_stage=4;
    if (error) goto fail;
    if (pf_render) pf_gpu=pf_render->dev;
    if (!pf_gpu) { error=-ENODEV; goto fail; }
    pf_runtime_policy(pf_gpu);
    return pie_panfrost_startup(pf_gpu);
fail:
    {
        int stopped=pf_stop(1);
        if (stopped && stopped!=-EBUSY) pr_err("Panfrost stop after a failed start result=%d start=%d\n",stopped,error);
        return error;
    }
}
static int pf_open(struct gpu_session *s)
{
    int error=pf_render?gpud_drm_file_open(pf_render,(void **)&s->file):-ENODEV;
    if (!error) {
        error=pie_panfrost_file_setup(s->file->private_data,s->budget);
        if (error) { lkpi_file_put(s->file); s->file=NULL; }
    }
    return error;
}
static int pf_session_error(struct gpu_session *s) { return pie_panfrost_session_error(s->file->private_data); }
static int pf_check(struct gpu_session *s,struct gpud_gpu_call *call,unsigned int *command,struct gpud_gpu_extension **cpu)
{
    (void)cpu;
    if (call->opcode!=GPUD_GPU_PANFROST_SUBMIT) return -EOPNOTSUPP;
    struct gpud_gpu_panfrost_submit *args=&call->args.panfrost_submit;
    if (args->in_syncs || args->in_sync_count || args->out_sync || args->bo_handles ||
        args->bo_handle_count!=call->bo_count || !call->bo_count || (args->requirements&~3U) ||
        !args->jc || (args->jc&7)) return -EINVAL;
    int entry=0;
    for (unsigned int i=0;i<call->bo_count;i++) {
        struct gpu_bo *bo=gpud_gpu_find_bo(s,call->bos[i]);
        if (!bo) return -ENOENT;
        if (!bo->heap && args->jc>=bo->address && args->jc-bo->address<bo->size && 32<=bo->size-(args->jc-bo->address)) entry=1;
    }
    if (!entry) return -EINVAL;
    *command=DRM_IOCTL_PANFROST_SUBMIT; return 0;
}
static int pf_submit(struct gpu_session *s,struct gpud_gpu_call *call,unsigned int command,struct gpud_gpu_extension *cpu,unsigned int input,unsigned int output)
{
    (void)cpu;
    struct gpud_gpu_panfrost_submit *args=&call->args.panfrost_submit;
    args->bo_handles=(uintptr_t)call->bos; args->out_sync=output;
    args->in_syncs=input?(uintptr_t)&input:0; args->in_sync_count=!!input;
    int error=pie_panfrost_wake(pf_gpu);
    if (error) return error;
    lkpi_darwin_cache_flush_phys(0,0);
    error=pf_ioctl(s,command,args);
    pm_runtime_put_autosuspend(pf_gpu->dev);
    unsigned long long dropped;
    if (error && lkpi_log_due(&s->log_limit,lkpi_darwin_uptime_ns(),&dropped))
        pr_err("Mali submit ioctl session=%llu result=%d dropped=%llu\n",(unsigned long long)call->session,error,dropped);
    return error;
}
static int pf_param(struct gpu_session *s,struct gpud_gpu_call *call,struct gpud_gpu_result_data *reply)
{
    if (call->opcode!=GPUD_GPU_PANFROST_GET_PARAM) return -EOPNOTSUPP;
    if (call->args.param.pad || call->args.param.value) return -EINVAL;
    return pf_ioctl(s,DRM_IOCTL_PANFROST_GET_PARAM,&reply->args.param);
}
static int pf_heap(struct gpu_session *s,struct gpud_gpu_call *call,struct gpu_bo *slot)
{
        u64 size=call->args.heap.virtual_size;
        struct gpud_gpu_memory_limits limits;
        gpud_gpu_account_limits(s->budget,&limits);
        if (!size || size>limits.session_virtual_bytes || call->args.heap.pad ||
            call->args.heap.flags!=(PANFROST_BO_HEAP|PANFROST_BO_NOEXEC)) return -EINVAL;
        struct drm_panfrost_create_bo args={.size=size,.flags=PANFROST_BO_HEAP|PANFROST_BO_NOEXEC};
        int error=pf_ioctl(s,DRM_IOCTL_PANFROST_CREATE_BO,&args);
        if (error) return error;
        struct drm_gem_object *object=drm_gem_object_lookup(s->file->private_data,args.handle);
        if (!object || !object->filp || !object->filp->f_mapping) error=-EIO;
        else error=lkpi_panfrost_heap_attach(object->filp->f_mapping,s->budget,object->size);
        u64 rounded=object?object->size:0;
        if (object) drm_gem_object_put(object);
        if (error) { struct drm_gem_close close={.handle=args.handle}; pf_ioctl(s,DRM_IOCTL_GEM_CLOSE,&close); return error; }
        *slot=(struct gpu_bo){.handle=args.handle,.address=args.offset,.size=rounded,.heap=true};
        return 0;
}
static int pf_check_import(unsigned int flags,unsigned long long size)
{ unsigned long long alignment; return gpud_gpu_exec_size(flags,size,&alignment); }
static int pf_import(struct gpu_session *s,struct dma_buf *buffer,unsigned int flags,struct gpu_bo *bo)
{
        u32 handle=0;
        unsigned long long alignment;
        int error=gpud_gpu_exec_size(flags,bo->size,&alignment);
        if (error) return error;
        error=pie_panfrost_import(pf_gpu,s->file->private_data,buffer,flags,&handle);
        if (error) {  return error; }
        struct drm_panfrost_get_bo_offset offset={.handle=handle};
        error=pf_ioctl(s,DRM_IOCTL_PANFROST_GET_BO_OFFSET,&offset);
        if (!error) error=gpud_gpu_exec_address(flags,bo->size,offset.offset);
        if (error || offset.offset>((1ULL<<32)-1) || bo->size>(1ULL<<32)-offset.offset) {
            struct drm_gem_close close={.handle=handle}; pf_ioctl(s,DRM_IOCTL_GEM_CLOSE,&close);

            return error?:-ERANGE;
        }
        bo->handle=handle; bo->address=offset.offset;
        return 0;
}
static void pf_cancel(struct gpu_session *s)
{ pie_panfrost_cancel(s->file->private_data); }
static void pf_close(struct gpu_session *s) { lkpi_file_put(s->file); }
static int pf_closed(int error)
{
    gpud_gpu_surface_flush(); rcu_barrier();
    if (error || gpud_gpu_session_count() || pf_suspending) return error;
    return pf_stop(0);
}
static int pf_autosuspend_due(unsigned long long now)
{
    return pf_gpu && !pm_runtime_status_suspended(pf_gpu->dev) &&
        !__atomic_load_n(&pf_gpu->dev->power.usage_count,__ATOMIC_ACQUIRE) && lkpi_pm_runtime_due(pf_gpu->dev,now)<=now;
}
static int pf_collect(void)
{
    if (gpud_gpu_device_error()) return -EIO;
    if (pf_error) return pf_error;
    if (gpud_gpu_retirement_error()) pf_stop_retry=0;
    unsigned long long now=lkpi_darwin_uptime_ns();
    int force=gpud_gpu_retirement_pending() && gpud_gpu_reclaim_pressure();
    if (pf_stop_retry && !pf_suspending && (now>=pf_stop_retry || pf_autosuspend_due(now))) {
        int error=pf_stop(0);
        if (error || !pf_gpu || !force) return error;
    }
    gpud_gpu_surface_flush(); rcu_barrier();
    if (!pf_gpu) return gpud_gpu_retirement_error();
    return pie_panfrost_collect(pf_gpu,force);
}
static unsigned long long pf_due(unsigned long long now)
{
    if (!pf_gpu) return ~0ULL;
    if (gpud_gpu_retirement_pending()) return now;
    if (pf_stop_retry && !pf_suspending) return pf_stop_retry;
    if (pm_runtime_status_suspended(pf_gpu->dev)) return ~0ULL;
    return lkpi_pm_runtime_due(pf_gpu->dev,now);
}
static int pf_reclaim(unsigned long long deadline)
{
    for (;;) {
        if (gpud_gpu_device_error()) return -EIO;
        if (pf_error) return pf_error;
        if (!pf_gpu) return gpud_gpu_retirement_error();
        gpud_gpu_surface_flush(); rcu_barrier();
        int error=pie_panfrost_collect(pf_gpu,1);
        if (error) return error;
        if (pm_runtime_status_suspended(pf_gpu->dev) && !gpud_gpu_retirement_pending()) return 0;
        if (lkpi_darwin_uptime_ns()>=deadline) {
            pr_info("pie-gpud: Panfrost reclaim deadline suspended=%d usage=%d enabled=%d pending=%d\n",
                pm_runtime_status_suspended(pf_gpu->dev),__atomic_load_n(&pf_gpu->dev->power.usage_count,__ATOMIC_ACQUIRE),
                pf_gpu->dev->power.runtime_enabled,gpud_gpu_retirement_pending());
            return 0;
        }
        usleep_range(250,500);
    }
}
static int pf_extra(struct gpu_session *s,struct gpud_gpu_call *call,struct gpud_gpu_result_data *reply)
{ (void)s; (void)call; (void)reply; return -EOPNOTSUPP; }
static void pf_stats(struct gpud_gpu_stats *stats) { (void)stats; }
static int pf_failed(void) { return pf_error || gpud_gpu_device_error(); }
static int pf_suspend(unsigned long long deadline)
{
    if (pf_failed()) {
        int released=lkpi_darwin_mali_power(1,NULL);
        pr_info("pie-gpud: GPU suspend with the GPU failed: Mali released result=%d; PIEGfx decides\n",released);
        return 0;
    }
    pf_suspending=pf_gpu!=NULL;
    return pf_gpu?pie_panfrost_system_suspend(pf_gpu,deadline):0;
}
static int pf_resume(unsigned int flags)
{
    pf_suspending=0;
    if (!pf_gpu) return 0;
    int error=pie_panfrost_system_resume(pf_gpu,flags);
    if (gpud_gpu_session_count()) return error;
    if (error || pf_failed()) {
        int released=lkpi_darwin_mali_power(GPUD_POWER_OFF,NULL);
        return error?:released;
    }
    return pf_stop(0);
}
const struct gpud_gpu_driver_ops gpud_panfrost_ops={
    .error=pf_session_error,.initialize=pf_initialize,.due=pf_due,.start=pf_start,.stop=pf_stop,.open=pf_open,.close=pf_close,.closed=pf_closed,
    .check_import=pf_check_import,.import=pf_import,.check=pf_check,.submit=pf_submit,.param=pf_param,.heap=pf_heap,.extra=pf_extra,
    .collect=pf_collect,.cancel=pf_cancel,.stats=pf_stats,
    .reclaim_reserves=lkpi_panfrost_heap_reclaim,.reclaim=pf_reclaim,
    .suspend=pf_suspend,.resume=pf_resume
};
