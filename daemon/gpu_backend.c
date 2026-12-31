/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#include <linux/kernel.h>
#include <linux/dma-buf.h>
#include <linux/dma-fence.h>
#include "gpud_fence_wake.h"
#include <linux/dma-resv.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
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
#include "v3d_drv.h"
#include "uapi/drm/v3d_drm.h"
#include "gpud.h"
#include "gpud_gpu_backend.h"
#include "gpud_gpu_memory.h"
#include "gpud_trace.h"
#include "gpud_timeline.h"
#include "gpud_gpu_driver.h"
#include "gpud_gpu_account.h"
#include "gpud_gpu_lifecycle.h"
#include "gpud_device.h"
#include "gpud_gpu_suspend.h"
#include <lkpi/panfrost.h>
#include "piegpu_bundle.h"
#define ABI(a,b) _Static_assert(sizeof(struct a) == sizeof(struct b), "V3D payload size")
ABI(gpud_gpu_get_param,drm_v3d_get_param);
ABI(gpud_gpu_submit_cl,drm_v3d_submit_cl);
ABI(gpud_gpu_submit_tfu,drm_v3d_submit_tfu);
ABI(gpud_gpu_submit_csd,drm_v3d_submit_csd);
ABI(gpud_gpu_submit_cpu,drm_v3d_submit_cpu);
ABI(gpud_gpu_indirect_csd,drm_v3d_indirect_csd);
ABI(gpud_gpu_timestamp_query,drm_v3d_timestamp_query);
ABI(gpud_gpu_copy_timestamp_query,drm_v3d_copy_timestamp_query);
ABI(gpud_gpu_reset_timestamp_query,drm_v3d_reset_timestamp_query);
ABI(gpud_gpu_reset_performance_query,drm_v3d_reset_performance_query);
ABI(gpud_gpu_copy_performance_query,drm_v3d_copy_performance_query);
ABI(gpud_gpu_perfmon_get_counter,drm_v3d_perfmon_get_counter);
_Static_assert(GPUD_GPU_PARAM_CORE0_IDENT2==DRM_V3D_PARAM_V3D_CORE0_IDENT2 &&
    GPUD_GPU_PARAM_SUPPORTS_TFU==DRM_V3D_PARAM_SUPPORTS_TFU,"V3D register parameter boundary");
static struct drm_device *gpu;
static struct drm_minor *gpu_render;
static unsigned int users, stage;
static int broken, reclaim_scan;
static struct gpud_gpu_lifecycle device_lifecycle;
int gpud_gpu_state_set(unsigned int state,int error) { return gpud_gpu_lifecycle_move(&device_lifecycle,state,error); }
int piegpu_gpu_state_set(unsigned int state,int error) { return gpud_gpu_state_set(state,lkpi_errno_from_bsd(error)); }
int gpud_gpu_device_error(void) { return __atomic_load_n(&device_lifecycle.error,__ATOMIC_ACQUIRE); }
static int retained_power,final_stop,suspended;
static int collect_pressure,collect_close;
static unsigned long long pressure_entries,pressure_start;
static int idle_armed;
static u64 next_job,idle_since;
static LIST_HEAD(sessions);
static LIST_HEAD(failed_sessions);
static const struct gpud_gpu_driver_ops v3d_ops;
static const struct gpud_gpu_driver_ops *selected=&v3d_ops;
static const struct piegpu_v3d_hooks *v3d_hooks;
static unsigned int selected_kind=GPUD_GPU_DRIVER_NONE;
static const struct gpud_gpu_driver_ops *driver_ops(void) { return selected; }
unsigned int gpud_gpu_driver(void) { return selected_kind; }
void piegpu_gpu_use_v3d(const struct piegpu_v3d_hooks *hooks)
{
    v3d_hooks=hooks; selected=&v3d_ops; selected_kind=GPUD_GPU_DRIVER_V3D;
}
#define PIEGPU_CLOCK_STEP_HZ 100000000ULL
static unsigned long long clock_request,clock_accepted;
static int clock_pending;
int piegpu_gpu_clock_get(struct gpud_driver_clock *clock)
{
    memset(clock,0,sizeof(*clock));
    if (broken) return broken;
    if (selected_kind==GPUD_GPU_DRIVER_PANFROST) {
        lkpi_u64 rate=0;
        int error=lkpi_darwin_mali_clock(&rate);
        if (error) return error;
        *clock=(struct gpud_driver_clock){.rate_hz=rate,.minimum_hz=rate,.maximum_hz=rate,.request_hz=clock_request,.count=1};
        clock->presets[0]=rate;
        return 0;
    }
    if (selected_kind!=GPUD_GPU_DRIVER_V3D) return -EOPNOTSUPP;
    lkpi_u64 rate=0,minimum=0,maximum=0;
    int error=lkpi_darwin_gpu_clock(&rate,&minimum,&maximum);
    if (error) return error;
    if (!minimum || maximum<minimum) return -EIO;
    *clock=(struct gpud_driver_clock){.rate_hz=rate,.minimum_hz=minimum,.maximum_hz=maximum,.request_hz=clock_request};
    clock->presets[clock->count++]=minimum;
    for (unsigned long long step=(minimum/PIEGPU_CLOCK_STEP_HZ+1)*PIEGPU_CLOCK_STEP_HZ;
         step<maximum && clock->count<GPUD_DRIVER_CLOCK_PRESETS-1;step+=PIEGPU_CLOCK_STEP_HZ)
        clock->presets[clock->count++]=step;
    if (maximum>minimum) clock->presets[clock->count++]=maximum;
    return 0;
}
int piegpu_gpu_clock_set(unsigned long long rate_hz)
{
    struct gpud_driver_clock clock;
    int error=piegpu_gpu_clock_get(&clock);
    if (error) return error;
    int preset=!rate_hz;
    for (unsigned int i=0;i<clock.count;i++) if (clock.presets[i]==rate_hz) preset=1;
    if (!preset) return -EINVAL;
    if (selected_kind==GPUD_GPU_DRIVER_V3D) {
        if (suspended) clock_pending=1;
        else {
            lkpi_darwin_io_begin();
            error=lkpi_clk_v3d_request((unsigned long)rate_hz);
            int access_error=lkpi_darwin_io_end();
            if (!error) error=access_error;
            if (error) return error;
            clock_pending=0;
            clock_accepted=rate_hz;
        }
    }
    clock_request=rate_hz;
    pr_info("GPU clock request=%llu pending=%d\n",rate_hz,clock_pending);
    return 0;
}
void piegpu_gpu_use(const struct gpud_gpu_driver_ops *ops)
{
    selected=ops; selected_kind=GPUD_GPU_DRIVER_PANFROST;
}
void piegpu_gpu_use_adreno(const struct gpud_gpu_driver_ops *ops)
{
    selected=ops; selected_kind=GPUD_GPU_DRIVER_VENDOR;
}
unsigned int gpud_gpu_session_count(void) { return users; }
int lkpi_rpi_pm_init(void);
void lkpi_rpi_pm_fini(void);
void lkpi_dma_drop_kept(void);
int lkpi_module_init_drm_sched_fence_slab_init(void);
void lkpi_module_exit_drm_sched_fence_slab_fini(void);
static void gpu_activity(void)
{
    if (idle_armed) gpud_phase("gpu.idle.cancel",users,0);
    idle_armed=0;
    idle_since=0;
}
static int gpu_idle_due(void)
{
    if (!retained_power) return 0;
    u64 grace=gpud_v3d_stay_powered()?GPUD_V3D_COLLECT_IDLE_NS:GPUD_V3D_IDLE_NS;
    u64 now=lkpi_darwin_uptime_ns();
    if (!idle_armed) {
        idle_armed=1;
        idle_since=now;
        gpud_phase("gpu.idle.begin",users,now);
        return 0;
    }
    if (now<idle_since) {
        pr_err("GPU idle clock now=%llu expected>=%llu idle_ns=%llu; retirement refused\n",now,idle_since,grace);
        gpud_gpu_retirement_fail(-EIO);
        broken=-EIO;
        return broken;
    }
    if (now-idle_since<grace) return 0;
    gpud_phase("gpu.idle.expired",users,now-idle_since);
    return 1;
}
static int gpu_power_on(void)
{
    int error;
    if (retained_power) {
        if (gpu) gpud_gpu_mmu_active();
        return lkpi_darwin_v3d_power(GPUD_POWER_RELEASE,NULL);
    } else {
        unsigned int state=GPUD_GPU_POWER_UNKNOWN;
        error=lkpi_darwin_v3d_power(GPUD_POWER_ON,&state);
        if (!error || (state==GPUD_GPU_POWER_ON && !gpud_gpu_retirement_error())) retained_power=1;
    }
    gpud_gpu_state_set(GPUD_GPU_RUNNING,error);
    return error;
}
static int gpu_retire_power(void)
{
    unsigned int state=GPUD_GPU_POWER_UNKNOWN;
    return lkpi_darwin_v3d_power(GPUD_POWER_HOLD,&state);
}
static int gpu_power_off(void)
{
    gpud_gpu_state_set(GPUD_GPU_QUIESCING,0);
    int error=lkpi_darwin_v3d_power(1,NULL);
    gpud_gpu_state_set(GPUD_GPU_SUSPENDED,error);
    if (!error) retained_power=0;
    return error;
}
int v3d_initialize(void)
{
    return gpud_v3d_stay_powered() ? gpu_power_on() : gpu_power_off();
}
static int suspend_quiesce(unsigned long long deadline)
{
    const struct gpud_gpu_driver_ops *ops=driver_ops();
    return ops->suspend?ops->suspend(deadline):-EBUSY;
}
int gpud_gpu_suspend(unsigned long long deadline) { return suspend_quiesce(deadline); }
int gpud_gpu_resume(unsigned int flags)
{
    const struct gpud_gpu_driver_ops *ops=driver_ops();
    return ops->resume?ops->resume(flags):0;
}
int gpud_gpu_initialize(void) { return driver_ops()->initialize(); }
static int resume_gpu(const struct gpud_gpu_call *call)
{
    int error=broken ?: gpud_gpu_retirement_error();
    int clock_error=0;
    unsigned long long rejected_clock=0;
    if (error) return error;
    gpu_activity();
    if (!suspended) return 0;
    if (!gpu || !users) {
        pr_err("GPU resume driver_bound=%u sessions=%u expected=1,nonzero\n",gpu!=NULL,users);
        error=-EIO;
    } else {
        lkpi_darwin_io_begin();
        gpud_phase("gpu.request.resume.begin",call->session,call->opcode);
        gpud_phase("gpu.request.resume.id",call->request_id,users);
        pr_info("GPU resume request session=%llu request=%llu opcode=%u\n",
            (unsigned long long)call->session,(unsigned long long)call->request_id,call->opcode);
        gpud_gpu_state_set(GPUD_GPU_RESETTING,0);
        error=gpu_power_on();
        if (!error) error=v3d_hooks->power_resume(gpu->dev);
        if (!error && clock_pending) {
            rejected_clock=clock_request;
            clock_error=lkpi_clk_v3d_request((unsigned long)clock_request);
            clock_pending=0;
            if (clock_error) clock_request=clock_accepted;
            else clock_accepted=clock_request;
        }
        int access_error=lkpi_darwin_io_end();
        if (!error) error=access_error;
        if (clock_error) gpud_gpu_clock_rejected(rejected_clock,clock_accepted,clock_error);
        gpud_phase("gpu.request.resume.end",call->session,error);
    }
    if (error) {
        pr_err("GPU request resume result=%d expected=0; backing retained and GPU backend disabled until restart\n",error);
        gpud_gpu_retirement_fail(error);
        broken=error; gpud_gpu_state_set(GPUD_GPU_FAILED,error);
    } else suspended=0;
    return error;
}
static int stop_gpu(int force_off)
{
    lkpi_darwin_io_begin();
    gpud_phase("gpu.stop.unbind.begin", stage, users);
    if (stage >= 4) { gpud_minors_lock(); v3d_hooks->unregister_driver(); gpud_minors_unlock(); }
    gpu_render = NULL;
    gpud_phase("gpu.stop.unbind.end", stage, users);
    gpu = NULL;
    gpud_phase("gpu.stop.exports.begin", 0, 0);
    gpud_gpu_surface_fini();
    gpud_phase("gpu.stop.exports.end", 0, 0);
    gpud_phase("gpu.stop.fences.begin", stage, 0);
    if (stage >= 3) lkpi_module_exit_drm_sched_fence_slab_fini();
    gpud_phase("gpu.stop.fences.end", stage, 0);
    int prior_error=lkpi_darwin_io_status();
    if (prior_error) gpud_gpu_retirement_fail(prior_error);
    int needs_power=stage>=2 || retained_power;
    int unsafe=force_off || final_stop || prior_error || broken || gpud_gpu_retirement_error() || !retained_power;
    int error = needs_power ? (unsafe ? gpu_power_off() : gpu_retire_power()) : 0;
    int access_error=lkpi_darwin_io_end();
    if (access_error) gpud_gpu_retirement_fail(access_error);
    if (!error) error=access_error ?: gpud_gpu_retirement_error();
    gpud_phase("gpu.stop.power.end", stage, error);
    if (!error && final_stop) lkpi_dma_drop_kept();
    if (!error && needs_power) {
        gpud_phase("gpu.stop.backing.begin", 0, 0);
        gpud_gpu_retire_buffers();
        gpud_phase("gpu.stop.backing.end", 0, 0);
    }
    gpud_phase("gpu.stop.pm.begin", stage, 0);
    if (stage >= 1) lkpi_rpi_pm_fini();
    gpud_phase("gpu.stop.pm.end", stage, error);
    stage = 0;
    suspended=0;
    collect_pressure=collect_close=0;
    gpu_activity();
    reclaim_scan=0;
    if (error) { gpud_gpu_retirement_fail(error); broken=error; gpud_gpu_state_set(GPUD_GPU_FAILED,error); }
    return error;
}
int gpud_gpu_shutdown(void)
{
    int failed=gpud_gpu_device_error();
    if (failed) return failed;
    final_stop=1;
    return driver_ops()->stop(2);
}
static int start_gpu(void)
{
    if (!broken) broken=gpud_gpu_device_error()?:gpud_gpu_retirement_error();
    if (broken) return broken;
    if (gpu) return 0;
    if (!gpud_graphics_ready()) return -ENODEV;
    int error = lkpi_rpi_pm_init();
    if (error) return error;
    stage = 1;
    stage = 2;
    error = gpu_power_on();
    if (error) goto fail;
    error = gpud_gpu_surface_init();
    if (error) goto fail;
    error = lkpi_module_init_drm_sched_fence_slab_init();
    if (error) goto fail;
    stage = 3;
    int registered = 0;
    gpu_render = lkpi_gpu_bind(v3d_hooks->register_driver, "v3d", &registered, &error);
    if (registered) stage = 4;
    if (error) goto fail;
    if (gpu_render) gpu = gpu_render->dev;
    if (!gpu) { error=-ENODEV; goto fail; }
    pr_info("GPU bound version=%u process_page_bytes=%lu MMU_page_bytes=4096\n",to_v3d_dev(gpu)->ver,PAGE_SIZE);
    return 0;
fail:
    pr_err("GPU bind stage=%u result=%d expected=0\n",stage,error);
    int stopped=stop_gpu(1);
    if (stopped) pr_err("GPU bind cleanup result=%d expected=0; GPU backend disabled until restart\n",stopped);
    return stopped?stopped:error;
}
static long call_ioctl(struct gpu_session *s, unsigned int command, void *data)
{
    return drm_ioctl(s->file,command,(unsigned long)data);
}
static int gpu_get_param(struct gpu_session *s,struct gpud_gpu_call *call,struct gpud_gpu_result_data *reply)
{
    if (call->args.param.pad || call->args.param.value) return -EINVAL;
    if (call->opcode!=GPUD_GPU_GET_PARAM) return -EOPNOTSUPP;
    struct v3d_dev *v=to_v3d_dev(gpu);
    if (call->args.param.param==GPUD_GPU_PARAM_DMA_MASK) { reply->args.param.value=v->dma_mask; return 0; }
    if (call->args.param.param==GPUD_GPU_PARAM_PA_BITS) { reply->args.param.value=v->pa_bits; return 0; }
    if (call->args.param.param==GPUD_GPU_PARAM_MMU_DEBUG) { reply->args.param.value=v->mmu_debug; return 0; }
    if (call->args.param.param<=GPUD_GPU_PARAM_CORE0_IDENT2) {
        int error=resume_gpu(call);
        if (error) return error;
    }
    return call_ioctl(s,DRM_IOCTL_V3D_GET_PARAM,&reply->args.param);
}
enum bo_index { BO_HANDLE, BO_IDENTITY };
_Static_assert(GPUD_GPU_MAX_SESSION_BOS<=65535,"BO slot index width");

static unsigned short *bo_bucket(struct gpu_bo_table *t,enum bo_index index,u32 key)
{
    u32 hash=(key^(key>>16))*0x9e3779b1U;
    return &t->slots[hash%t->capacity].head[index];
}
static unsigned short *bo_link(struct gpu_bo_table *t,enum bo_index index,u32 key)
{
    unsigned short *link=bo_bucket(t,index,key);
    while (*link) {
        struct gpu_bo_slot *slot=&t->slots[*link-1];
        if ((index==BO_HANDLE?slot->bo.handle:slot->bo.identity)==key) break;
        link=&slot->next[index];
    }
    return link;
}
static struct gpu_bo *bo_lookup(struct gpu_bo_table *t,enum bo_index index,u32 key)
{
    if (!key || !t->count) return NULL;
    unsigned int id=*bo_link(t,index,key);
    return id?&t->slots[id-1].bo:NULL;
}
static struct gpu_bo *find_bo(struct gpu_session *s,u32 handle)
{
    return bo_lookup(&s->bos,BO_HANDLE,handle);
}
static void bo_insert(struct gpu_bo_table *t,struct gpu_bo bo)
{
    unsigned int id=t->free_head;
    struct gpu_bo_slot *slot=&t->slots[id-1];
    t->free_head=slot->next[BO_HANDLE];
    slot->bo=bo;
    unsigned short *head=bo_bucket(t,BO_HANDLE,bo.handle);
    slot->next[BO_HANDLE]=*head;
    *head=id;
    if (bo.identity) {
        head=bo_bucket(t,BO_IDENTITY,bo.identity);
        slot->next[BO_IDENTITY]=*head;
        *head=id;
    }
    t->count++;
}
static int bo_reserve(struct gpu_bo_table *t)
{
    if (t->free_head) return 0;
    if (t->count>=GPUD_GPU_MAX_SESSION_BOS) return -ENOSPC;
    u32 capacity=t->capacity?t->capacity*2:16;
    if (capacity>GPUD_GPU_MAX_SESSION_BOS) capacity=GPUD_GPU_MAX_SESSION_BOS;
    struct gpu_bo_table grown={.capacity=capacity,.free_head=1};
    grown.slots=kcalloc(capacity,sizeof(*grown.slots),GFP_KERNEL);
    if (!grown.slots) return -ENOMEM;
    for (u32 i=1;i<capacity;i++) grown.slots[i-1].next[BO_HANDLE]=i+1;
    for (u32 i=0;i<t->count;i++) bo_insert(&grown,t->slots[i].bo);
    kfree(t->slots);
    *t=grown;
    return 0;
}
static void bo_remove(struct gpu_bo_table *t,struct gpu_bo *bo)
{
    unsigned short *link=bo_link(t,BO_HANDLE,bo->handle);
    unsigned int id=*link;
    struct gpu_bo_slot *slot=&t->slots[id-1];
    *link=slot->next[BO_HANDLE];
    if (bo->identity) *bo_link(t,BO_IDENTITY,bo->identity)=slot->next[BO_IDENTITY];
    slot->bo=(struct gpu_bo){0};
    slot->next[BO_HANDLE]=t->free_head;
    t->free_head=id;
    t->count--;
}
struct gpu_bo *gpud_gpu_find_bo(struct gpu_session *s,unsigned int handle) { return find_bo(s,handle); }
static struct gpu_perfmon *find_perfmon(struct gpu_session *s,u32 id)
{
    if (id) for (unsigned int i=0;i<GPUD_GPU_MAX_QUERIES;i++) if (s->perfmons[i].id==id) return &s->perfmons[i];
    return NULL;
}
static bool find_query(struct gpu_session *s,u32 id)
{
    if (id) for (unsigned int i=0;i<GPUD_GPU_MAX_QUERIES;i++) if (s->queries[i]==id) return true;
    return false;
}
static int v3d_open(struct gpu_session *s)
{
    return gpu_render?gpud_drm_file_open(gpu_render,(void **)&s->file):-ENODEV;
}
static void open_cleanup(int error)
{
    int stopped=users?0:driver_ops()->stop(1);
    if (stopped && stopped!=-EBUSY) pr_err("GPU stop after a failed open result=%d open=%d\n",stopped,error);
}
int gpud_gpu_open(unsigned int client_class,struct gpud_gpu_account *account,void **result)
{
    *result=NULL;
    if (client_class>GPUD_GPU_CLASS_BACKGROUND) return -EINVAL;
    const struct gpud_gpu_driver_ops *ops=driver_ops();
    unsigned long long epoch=gpud_platform_gpu_power_epoch();
    int error=gpud_gpu_device_error();
    if (!error) error=ops->start();
    int busy=gpud_platform_gpu_power_epoch()!=epoch;
    if (error && !gpud_gpu_device_error() && !gpud_gpu_retirement_error() && (busy || error==-EINPROGRESS)) {
        pr_info("GPU start met a suspend result=%d, retry on next open\n",error);
        return -EBUSY;
    }
    if (error==-ENOMEM && !gpud_gpu_device_error() && !gpud_gpu_retirement_error()) {
        pr_err("GPU start found no memory, retry on next open\n");
        return error;
    }
    if (error) gpud_gpu_state_set(GPUD_GPU_FAILED,error);
    else gpud_gpu_state_set(GPUD_GPU_RUNNING,0);
    if (error) return error;
    struct gpu_session *s=kzalloc(sizeof(*s),GFP_KERNEL);
    if (!s) { open_cleanup(-ENOMEM); return -ENOMEM; }
    s->budget=account;
    gpud_gpu_account_retain(account);
    error=ops->open(s);
    if (error) {
        gpud_gpu_account_release(s->budget); kfree(s);
        open_cleanup(error); return error;
    }
    users++; collect_close=0;
    list_add_tail(&s->link,&sessions);
    gpu_activity(); *result=s;
    return 0;
}
static bool extent(struct gpu_bo *bo,u64 offset,u64 bytes,u32 alignment)
{
    return bo && !(offset&(alignment-1)) && offset<=bo->size && bytes<=bo->size-offset;
}
static struct gpu_bo *gpu_address(struct gpu_session *s,const u32 *handles,u32 count,u32 address,u64 bytes,u32 alignment)
{
    if (!bytes || (address&(alignment-1))) return NULL;
    for (unsigned int i=0;i<count;i++) {
        struct gpu_bo *bo=find_bo(s,handles[i]);
        if (bo && address>=bo->address && extent(bo,(u64)address-bo->address,bytes,alignment)) return bo;
    }
    return NULL;
}
static bool v3d_cl_valid(struct gpu_session *s,const struct gpud_gpu_call *call,u32 start,u32 end)
{
    if (!end || start==end) return false;
    struct gpu_bo *first=gpu_address(s,call->bos,call->bo_count,start,1,1);
    struct gpu_bo *last=gpu_address(s,call->bos,call->bo_count,end-1,1,1);
    return first && last && (first!=last || start<end);
}
static int handles_valid(struct gpu_session *s,const u32 *handles,u32 count)
{
    if (count>GPUD_GPU_MAX_BOS) return -E2BIG;
    for (unsigned int i=0;i<count;i++) if (!find_bo(s,handles[i])) return -ENOENT;
    return 0;
}
struct decoder {
    struct gpud_gpu_call *call;
    unsigned int used;
    struct { u64 offset,size; } ranges[2*GPUD_GPU_MAX_QUERIES];
};
static void *blob(struct decoder *d,u64 offset,u32 count,u32 element)
{
    u64 bytes=(u64)count*element;
    if (!offset || (offset&7) || !count || offset>d->call->blob_size || bytes>d->call->blob_size-offset ||
        d->used==ARRAY_SIZE(d->ranges)) return NULL;
    for (unsigned int i=0;i<d->used;i++)
        if (offset<d->ranges[i].offset+d->ranges[i].size && d->ranges[i].offset<offset+bytes) return NULL;
    d->ranges[d->used].offset=offset; d->ranges[d->used++].size=bytes;
    return d->call->blob+offset;
}
static int query_array(struct gpu_session *s,struct decoder *d,u64 *pointer,u32 count)
{
    if (!count || count>GPUD_GPU_MAX_QUERIES) return -EINVAL;
    u32 *ids=blob(d,*pointer,count,sizeof(*ids));
    if (!ids) return -EINVAL;
    for (unsigned int i=0;i<count;i++) if (!find_query(s,ids[i])) return -ENOENT;
    *pointer=(uintptr_t)ids;
    return 0;
}
static int perfmon_arrays(struct gpu_session *s,struct decoder *d,u64 *pointer,u32 count,u32 width)
{
    if (!count || count>GPUD_GPU_MAX_QUERIES || !width || width>32) return -EINVAL;
    u64 *lists=blob(d,*pointer,count,sizeof(*lists));
    if (!lists) return -EINVAL;
    for (unsigned int i=0;i<count;i++) {
        u32 *ids=blob(d,lists[i],width,sizeof(*ids));
        if (!ids) return -EINVAL;
        for (unsigned int j=0;j<width;j++) if (!find_perfmon(s,ids[j])) return -ENOENT;
        lists[i]=(uintptr_t)ids;
    }
    *pointer=(uintptr_t)lists;
    return 0;
}
static int csd_valid(struct gpu_session *s,struct gpud_gpu_submit_csd *args,const u32 *handles,u32 count)
{
    if (args->in_sync || args->out_sync || args->extensions || (args->flags&DRM_V3D_SUBMIT_EXTENSION)) return -EOPNOTSUPP;
    if (args->pad || args->flags || args->bo_handle_count!=count || !count || handles_valid(s,handles,count)) return -EINVAL;
    const u8 *padding=(const void *)args;
    for (unsigned int i=sizeof(args->cfg)+sizeof(args->coef);i<offsetof(struct gpud_gpu_submit_csd,bo_handles);i++) if (padding[i]) return -EINVAL;
    if (args->perfmon_id && !find_perfmon(s,args->perfmon_id)) return -ENOENT;
    if (!gpu_address(s,handles,count,args->cfg[5]&~7U,8,8) || !gpu_address(s,handles,count,args->cfg[6],4,4)) return -EINVAL;
    return 0;
}
static int copy_extent(struct gpu_bo *bo,u32 offset,u32 stride,u32 count,u64 bytes,unsigned int align)
{
    if (!count || (offset&(align-1)) || (stride&(align-1))) return -EINVAL;
    u64 last=(u64)offset+(u64)(count-1)*stride;
    return extent(bo,last,bytes,align)?0:-EINVAL;
}
static int cpu_extension(struct gpu_session *s,struct gpud_gpu_call *call,struct gpud_gpu_extension **result)
{
    struct gpud_gpu_submit_cpu *args=&call->args.cpu;
    if (args->flags!=DRM_V3D_SUBMIT_EXTENSION || !args->extensions || args->bo_handles || args->bo_handle_count!=call->bo_count) return -EINVAL;
    if ((args->extensions&7) || args->extensions>call->blob_size || sizeof(struct gpud_gpu_extension)>call->blob_size-args->extensions) return -EINVAL;
    struct gpud_gpu_extension *base=(void *)(call->blob+args->extensions);
    if (base->id==DRM_V3D_EXT_ID_MULTI_SYNC) return -EOPNOTSUPP;
    const unsigned int sizes[]={0,0,sizeof(struct gpud_gpu_indirect_csd),sizeof(struct gpud_gpu_timestamp_query),
        sizeof(struct gpud_gpu_reset_timestamp_query),sizeof(struct gpud_gpu_copy_timestamp_query),
        sizeof(struct gpud_gpu_reset_performance_query),sizeof(struct gpud_gpu_copy_performance_query)};
    const unsigned int bo_counts[]={0,0,1,1,1,2,0,1};
    if (base->id<2 || base->id>7 || base->next || base->flags || call->bo_count!=bo_counts[base->id]) return -EINVAL;
    struct decoder d={.call=call};
    base=blob(&d,args->extensions,1,sizes[base->id]);
    if (!base) return -EINVAL;
    struct gpu_bo *destination=call->bo_count?find_bo(s,call->bos[0]):NULL;
    int error=0;
    switch (base->id) {
    case DRM_V3D_EXT_ID_CPU_INDIRECT_CSD: {
        struct gpud_gpu_indirect_csd *v=(void *)base;
        if (!v->wg_size || v->wg_size>256 || !extent(destination,v->offset,12,4)) return -EINVAL;
        struct gpu_bo *indirect=find_bo(s,v->indirect);
        if (!indirect) return -ENOENT;
        for (unsigned int i=0;i<3;i++) if (v->wg_uniform_offsets[i]!=UINT_MAX && !extent(indirect,(u64)v->wg_uniform_offsets[i]*4,4,4)) return -EINVAL;
        u32 *handles=blob(&d,v->submit.bo_handles,v->submit.bo_handle_count,4);
        if (!handles) return -EINVAL;
        error=csd_valid(s,&v->submit,handles,v->submit.bo_handle_count);
        if (error) return error;
        v->submit.bo_handles=(uintptr_t)handles;
        break;
    }
    case DRM_V3D_EXT_ID_CPU_TIMESTAMP_QUERY: {
        struct gpud_gpu_timestamp_query *v=(void *)base;
        if (v->pad || !v->count || v->count>GPUD_GPU_MAX_QUERIES) return -EINVAL;
        u32 *offsets=blob(&d,v->offsets,v->count,4);
        if (!offsets) return -EINVAL;
        for (unsigned int i=0;i<v->count;i++) if (!extent(destination,offsets[i],8,8)) return -EINVAL;
        error=query_array(s,&d,&v->syncs,v->count);
        v->offsets=(uintptr_t)offsets;
        break;
    }
    case DRM_V3D_EXT_ID_CPU_RESET_TIMESTAMP_QUERY: {
        struct gpud_gpu_reset_timestamp_query *v=(void *)base;
        if (!v->count || v->count>GPUD_GPU_MAX_QUERIES || !extent(destination,v->offset,(u64)v->count*8,8)) return -EINVAL;
        error=query_array(s,&d,&v->syncs,v->count);
        break;
    }
    case DRM_V3D_EXT_ID_CPU_COPY_TIMESTAMP_QUERY: {
        struct gpud_gpu_copy_timestamp_query *v=(void *)base;
        if (v->pad || v->do_64bit>1 || v->do_partial>1 || v->availability_bit>1 || !v->count || v->count>GPUD_GPU_MAX_QUERIES) return -EINVAL;
        u32 *offsets=blob(&d,v->offsets,v->count,4);
        if (!offsets) return -EINVAL;
        struct gpu_bo *source=find_bo(s,call->bos[1]);
        for (unsigned int i=0;i<v->count;i++) if (!extent(source,offsets[i],8,8)) return -EINVAL;
        unsigned int element=v->do_64bit?8:4;
        error=copy_extent(destination,v->offset,v->stride,v->count,(1+v->availability_bit)*element,element);
        if (error) return error;
        error=query_array(s,&d,&v->syncs,v->count);
        v->offsets=(uintptr_t)offsets;
        break;
    }
    case DRM_V3D_EXT_ID_CPU_RESET_PERFORMANCE_QUERY: {
        struct gpud_gpu_reset_performance_query *v=(void *)base;
        error=query_array(s,&d,&v->syncs,v->count);
        if (!error) error=perfmon_arrays(s,&d,&v->kperfmon_ids,v->count,v->nperfmons);
        break;
    }
    case DRM_V3D_EXT_ID_CPU_COPY_PERFORMANCE_QUERY: {
        struct gpud_gpu_copy_performance_query *v=(void *)base;
        if (v->pad || v->do_64bit>1 || v->do_partial>1 || v->availability_bit>1 || !v->count || v->count>GPUD_GPU_MAX_QUERIES ||
            !v->nperfmons || v->nperfmons>32 || !v->ncounters || v->ncounters>v->nperfmons*32) return -EINVAL;
        unsigned int element=v->do_64bit?8:4;
        u64 slots=v->nperfmons*32;
        if (v->availability_bit && slots<(u64)v->ncounters+1) slots=(u64)v->ncounters+1;
        error=copy_extent(destination,v->offset,v->stride,v->count,slots*element,element);
        if (error) return error;
        error=query_array(s,&d,&v->syncs,v->count);
        if (!error) error=perfmon_arrays(s,&d,&v->kperfmon_ids,v->count,v->nperfmons);
        break;
    }
    default: return -EINVAL;
    }
    if (error) return error;
    args->extensions=(uintptr_t)base;
    args->bo_handles=(uintptr_t)call->bos;
    *result=base;
    return 0;
}
struct gpu_dependency { struct dma_fence fence; spinlock_t lock; };
static const char *dependency_driver(struct dma_fence *fence) { (void)fence; return "gpud"; }
static const char *dependency_name(struct dma_fence *fence) { (void)fence; return "iosurface-timeline"; }
static const struct dma_fence_ops dependency_ops={.get_driver_name=dependency_driver,
    .get_timeline_name=dependency_name,.release=dma_fence_free};
static struct dma_fence *gpu_dependency_create(void)
{
    struct gpu_dependency *dependency=kzalloc(sizeof(*dependency),GFP_KERNEL);
    if (!dependency) return NULL;
    spin_lock_init(&dependency->lock);
    dma_fence_init64(&dependency->fence,&dependency_ops,&dependency->lock,dma_fence_context_alloc(1),1);
    return &dependency->fence;
}
static int gpu_dependency_install(struct gpu_session *s,struct dma_fence *fence,u32 *handle)
{
    struct drm_syncobj_create create={0};
    int error=call_ioctl(s,DRM_IOCTL_SYNCOBJ_CREATE,&create);
    if (error) return error;
    *handle=create.handle;
    struct drm_syncobj *object=drm_syncobj_find(s->file->private_data,create.handle);
    if (!object) return -ENOENT;
    drm_syncobj_replace_fence(object,fence);
    drm_syncobj_put(object);
    return 0;
}
enum { TFU_RASTER=0, TFU_LINEARTILE=3, TFU_UBLINEAR_1=4, TFU_UBLINEAR_2=5, TFU_UIF=6, TFU_UIF_XOR=7 };
struct tfu_side { u32 layout,stride,alignment; u64 bytes; };
static void tfu_extent(struct tfu_side *side,u32 texel,u32 width,u32 height)
{
    const u32 tile_width=texel<=2?8:texel<=8?4:2,tile_height=64/texel/tile_width;
    u32 columns=DIV_ROUND_UP(width,tile_width),rows=DIV_ROUND_UP(height,tile_height),blocks=DIV_ROUND_UP(rows,2);
    side->bytes=0; side->alignment=64;
    switch (side->layout) {
    case TFU_RASTER:
        side->alignment=min(texel,4U);
        side->bytes=((u64)(height-1)*side->stride+width)*texel;
        break;
    case TFU_LINEARTILE: side->bytes=(u64)columns*rows*64; break;
    case TFU_UBLINEAR_1: if (columns<=2) side->bytes=(u64)blocks*256; break;
    case TFU_UBLINEAR_2: if (columns<=4) side->bytes=(u64)blocks*512; break;
    case TFU_UIF:
    case TFU_UIF_XOR:
        columns=DIV_ROUND_UP(columns,8);
        if (side->layout==TFU_UIF_XOR && columns>1) blocks=ALIGN(blocks,32);
        side->bytes=((u64)(columns-1)*max(side->stride,blocks)+blocks)*1024;
        break;
    }
}
static bool tfu_sides(const struct gpud_gpu_submit_tfu *v,int version,struct tfu_side *input,struct tfu_side *output)
{
    static const u8 texel_bytes[]={1,1,2,2,4,4,2,2,2,4,2,2,4,4,8,8,2,4,8,4,4,[29]=4,8,16,
        [96]=1,1,2,2,4,4,2,2,4,4,8,8,4,4,8,8,16,16};
    const u32 width=v->ios&0xffff,height=v->ios>>16;
    u32 type,format;
    if (v->ica || v->iua || v->iis>>16) return false;
    if (version<71) {
        if ((v->icfg&0x301fe) || (v->ioa&7)) return false;
        type=(v->icfg>>9)&0x7f; format=(v->icfg>>18)&15;
        if (format && format<11) return false;
        input->layout=format?format-8:TFU_RASTER;
        output->layout=(v->ioa>>3)&7;
        if (output->layout<TFU_LINEARTILE) return false;
    } else {
        if ((v->icfg&0xf800fffe) || (v->v71.ioc&0xfff)) return false;
        type=(v->icfg>>16)&0x7f; input->layout=(v->icfg>>23)&15;
        output->layout=(v->v71.ioc>>12)&15;
    }
    if (type>=ARRAY_SIZE(texel_bytes) || !texel_bytes[type] || input->layout==1 || input->layout==2 || input->layout>TFU_UIF_XOR ||
        output->layout==1 || output->layout==2 || output->layout>TFU_UIF_XOR) return false;
    const u32 texel=texel_bytes[type],block_height=texel==1?16:texel<=4?8:4;
    input->stride=v->iis; output->stride=v->v71.ioc>>16;
    if (version<71) output->stride=DIV_ROUND_UP(height,block_height)+(v->icfg>>22);
    if (version<71 && !input->stride) input->stride=width;
    if (!output->stride) output->stride=width;
    input->bytes=output->bytes=0;
    if (!width || !height || width>16384 || height>16384) return true;
    tfu_extent(input,texel,width,height);
    tfu_extent(output,texel,width,height);
    return true;
}
static int v3d_check(struct gpu_session *s,struct gpud_gpu_call *call,unsigned int *command,struct gpud_gpu_extension **extension)
{
    int error=handles_valid(s,call->bos,call->bo_count);
    if (error) return error;

    struct gpud_gpu_extension *cpu=NULL;
    switch (call->opcode) {
    case GPUD_GPU_SUBMIT_CL: {
        struct gpud_gpu_submit_cl *v=&call->args.cl;
        if (v->in_sync_bcl || v->in_sync_rcl || v->out_sync || v->extensions || (v->flags&DRM_V3D_SUBMIT_EXTENSION)) return -EOPNOTSUPP;
        if (v->pad || v->bo_handles || v->bo_handle_count!=call->bo_count || !call->bo_count || (v->flags&~DRM_V3D_SUBMIT_CL_FLUSH_CACHE)) return -EINVAL;
        if (v->perfmon_id && !find_perfmon(s,v->perfmon_id)) return -ENOENT;
        const char *bad=NULL;
        if ((v->bcl_start || v->bcl_end) && !v3d_cl_valid(s,call,v->bcl_start,v->bcl_end)) bad="bcl";
        else if (!v3d_cl_valid(s,call,v->rcl_start,v->rcl_end)) bad="rcl";
        else if (v->bcl_start!=v->bcl_end && !gpu_address(s,call->bos,call->bo_count,v->qma,v->qms,4)) bad="qma";
        else if (v->bcl_start!=v->bcl_end && !gpu_address(s,call->bos,call->bo_count,v->qts,64,4)) bad="qts";
        else if (v->bcl_start==v->bcl_end && (v->qma || v->qms || v->qts)) bad="tile";
        if (bad) {
            unsigned long long dropped;
            if (!lkpi_log_due(&s->log_limit,lkpi_darwin_uptime_ns(),&dropped)) return -EINVAL;
            pr_err("V3D CL rejected %s session=%llu bcl=%x-%x rcl=%x-%x qma=%x qms=%x qts=%x bos=%u dropped=%llu\n",bad,(unsigned long long)call->session,
                v->bcl_start,v->bcl_end,v->rcl_start,v->rcl_end,v->qma,v->qms,v->qts,call->bo_count,dropped);
            for (unsigned int i=0;i<call->bo_count && i<16;i++) {
                struct gpu_bo *bo=find_bo(s,call->bos[i]);
                if (bo) pr_err("V3D CL bo %u handle=%u address=%llx size=%llx\n",i,bo->handle,(unsigned long long)bo->address,(unsigned long long)bo->size);
            }
            return -EINVAL;
        }
        v->bo_handles=(uintptr_t)call->bos;
        *command=DRM_IOCTL_V3D_SUBMIT_CL;
        break;
    }
    case GPUD_GPU_SUBMIT_TFU: {
        struct gpud_gpu_submit_tfu *v=&call->args.tfu;
        if (v->in_sync || v->out_sync || v->extensions || v->flags) return -EOPNOTSUPP;
        if (call->bo_count || v->v71.pad || !find_bo(s,v->bo_handles[0])) return -EINVAL;
        for (unsigned int i=0;i<4;i++) if (v->bo_handles[i] && !find_bo(s,v->bo_handles[i])) return -ENOENT;
        u32 output=to_v3d_dev(gpu)->ver<71?v->ioa&~63U:v->ioa;
        struct tfu_side in={.bytes=4,.alignment=4},out={.bytes=4,.alignment=4};
        tfu_sides(v,to_v3d_dev(gpu)->ver,&in,&out);
        if (!gpu_address(s,v->bo_handles,1,output,out.bytes,out.alignment) || !gpu_address(s,v->bo_handles,4,v->iia,in.bytes,in.alignment) ||
            (v->ica && !gpu_address(s,v->bo_handles,4,v->ica,4,4)) || (v->iua && !gpu_address(s,v->bo_handles,4,v->iua,4,4))) return -EINVAL;
        *command=DRM_IOCTL_V3D_SUBMIT_TFU;
        break;
    }
    case GPUD_GPU_SUBMIT_CSD:
        if (call->args.csd.bo_handles) return -EINVAL;
        error=csd_valid(s,&call->args.csd,call->bos,call->bo_count);
        if (error) return error;
        call->args.csd.bo_handles=(uintptr_t)call->bos;
        *command=DRM_IOCTL_V3D_SUBMIT_CSD;
        break;
    case GPUD_GPU_SUBMIT_CPU:
        error=cpu_extension(s,call,&cpu);
        if (error) return error;
        *command=DRM_IOCTL_V3D_SUBMIT_CPU;
        break;
    default:return -EINVAL;
    }
    *extension=cpu; return 0;
}
static int v3d_submit(struct gpu_session *s,struct gpud_gpu_call *call,unsigned int command,struct gpud_gpu_extension *cpu,unsigned int input,unsigned int output)
{
    struct drm_v3d_sem signal={.handle=output},wait={.handle=input};
    struct drm_v3d_multi_sync multiple={ .base={.id=DRM_V3D_EXT_ID_MULTI_SYNC}, .out_syncs=(uintptr_t)&signal,
        .out_sync_count=1,.wait_stage=V3D_CPU,.in_syncs=input?(uintptr_t)&wait:0,.in_sync_count=!!input };
    if (cpu) cpu->next=(uintptr_t)&multiple;
    else if (call->opcode==GPUD_GPU_SUBMIT_CL) {
        call->args.cl.out_sync=output; call->args.cl.in_sync_bcl=call->args.cl.in_sync_rcl=input;
    } else if (call->opcode==GPUD_GPU_SUBMIT_TFU) {
        call->args.tfu.out_sync=output; call->args.tfu.in_sync=input;
    } else { call->args.csd.out_sync=output; call->args.csd.in_sync=input; }
    int error=resume_gpu(call);
    if (!error) {
        lkpi_darwin_cache_flush_phys(0,0);
        error=call_ioctl(s,command,&call->args);
    }
    return error;
}
static int end_timelines(void *timelines,int status)
{
    if (!timelines) return 0;
    return lkpi_errno_from_bsd(status<0?gpud_timelines_fail(timelines,-lkpi_errno_to_bsd(status)):gpud_timelines_finish(timelines));
}
static int input_state(struct gpu_job *job)
{
    if (!job->dependency || dma_fence_is_signaled(job->dependency)) return 1;
    int ready=gpud_timelines_ready(job->timelines);
    if (ready<0) {
        if (!dma_fence_is_signaled(job->fence)) dma_fence_set_error(job->fence,lkpi_errno_from_bsd(ready));
        dma_fence_set_error(job->dependency,lkpi_errno_from_bsd(ready));
    }
    if (ready) dma_fence_signal(job->dependency);
    return ready;
}
static int submit(struct gpu_session *s,struct gpud_gpu_call *call,const unsigned int *ports,struct gpud_gpu_result_data *reply)
{
    struct gpu_job *job=NULL;
    for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) if (!s->jobs[i].fence) { job=&s->jobs[i]; break; }
    if (!job) {
        unsigned long long dropped;
        if (!lkpi_log_due(&s->log_limit,lkpi_darwin_uptime_ns(),&dropped)) return -ENOSPC;
        unsigned int done=0;
        for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) done+=!!dma_fence_is_signaled(s->jobs[i].fence);
        pr_err("GPU jobs full session=%llu occupied=%u pending=%u signaled=%u dropped=%llu\n",
            (unsigned long long)call->session,GPUD_GPU_MAX_JOBS,GPUD_GPU_MAX_JOBS-done,done,dropped);
        return -ENOSPC;
    }
    unsigned int command=0;
    struct gpud_gpu_extension *cpu=NULL;
    int error=driver_ops()->check(s,call,&command,&cpu);
    if (error) return error;
    void *timelines=NULL;
    struct dma_fence *dependency=NULL;
    u32 input_handle=0;
    struct gpud_timeline_point inputs[GPUD_GPU_MAX_FENCES],outputs[GPUD_GPU_MAX_FENCES];
    if (call->in_fence_count>GPUD_GPU_MAX_FENCES || call->out_fence_count>GPUD_GPU_MAX_FENCES) return -E2BIG;
    if ((call->in_fence_count || call->out_fence_count) && !ports) return -EINVAL;
    for (unsigned int i=0;i<call->in_fence_count;i++) inputs[i]=(struct gpud_timeline_point){ports[i],call->in_values[i]};
    for (unsigned int i=0;i<call->out_fence_count;i++) outputs[i]=(struct gpud_timeline_point){ports[GPUD_GPU_MAX_FENCES+i],call->out_values[i]};
    error=lkpi_errno_from_bsd(gpud_timelines_create_gpu(call->session,inputs,call->in_fence_count,outputs,call->out_fence_count,&timelines));
    if (error) return error;
    int ready=call->in_fence_count?gpud_timelines_ready(timelines):1;
    if (ready<0) error=lkpi_errno_from_bsd(ready);
    else if (!ready) {
        dependency=gpu_dependency_create();
        if (!dependency) error=-ENOMEM;
        else error=gpu_dependency_install(s,dependency,&input_handle);
    }
    struct drm_syncobj_create sync={0};
    if (!error) error=call_ioctl(s,DRM_IOCTL_SYNCOBJ_CREATE,&sync);
    if (error) goto failed;
    error=driver_ops()->submit(s,call,command,cpu,input_handle,sync.handle);
    struct dma_fence *fence=NULL;
    if (!error) {
        int found=drm_syncobj_find_fence(s->file->private_data,sync.handle,0,0,&fence);
        if (found || !fence) panic("GPU accepted job without completion result=%d fence=%p expected=0,non-null",found,fence);
    }
    struct drm_syncobj_destroy destroy={.handle=sync.handle};
    call_ioctl(s,DRM_IOCTL_SYNCOBJ_DESTROY,&destroy);
    if (input_handle) {
        destroy.handle=input_handle; call_ioctl(s,DRM_IOCTL_SYNCOBJ_DESTROY,&destroy); input_handle=0;
    }
    if (error || !fence) { dma_fence_put(fence); error=error?:-EIO; goto failed; }
    job->fence=fence; job->dependency=dependency; job->timelines=timelines; job->cookie=call->cookie; job->id=++next_job;
    job->input_deadline=dependency?lkpi_darwin_uptime_ns()+GPUD_GPU_INPUT_REPORT_NS:0;
    if (!job->id) job->id=++next_job;
    gpud_fence_arm(fence,&job->wake);
    reply->job=job->id;
    return 0;
failed:
    if (input_handle) {
        struct drm_syncobj_destroy destroy_input={.handle=input_handle};
        call_ioctl(s,DRM_IOCTL_SYNCOBJ_DESTROY,&destroy_input);
    }
    if (dependency && !dma_fence_is_signaled(dependency)) {
        dma_fence_set_error(dependency,error?:-ECANCELED);
        dma_fence_signal(dependency);
    }
    dma_fence_put(dependency);
    int resolved=end_timelines(timelines,error);
    return resolved?:error;
}
static int v3d_check_import(unsigned int flags,unsigned long long size)
{ (void)size; return flags?-EOPNOTSUPP:0; }
static int v3d_import(struct gpu_session *s,struct dma_buf *buffer,unsigned int flags,struct gpu_bo *bo)
{
    if (flags) return -EOPNOTSUPP;
    u32 handle=0;
    int error=drm_gem_prime_dmabuf_to_handle(gpu,s->file->private_data,buffer,&handle);
    if (error) return error;
    struct drm_v3d_get_bo_offset offset={.handle=handle};
    error=call_ioctl(s,DRM_IOCTL_V3D_GET_BO_OFFSET,&offset);
    if (error || (u64)offset.offset+bo->size>1ULL<<32) {
        struct drm_gem_close close={.handle=handle}; call_ioctl(s,DRM_IOCTL_GEM_CLOSE,&close); return error?:-ERANGE;
    }
    bo->handle=handle; bo->address=offset.offset; return 0;
}
static int jobs_settled(unsigned int *published)
{
    int settled=1;
    struct gpu_session *s;
    list_for_each_entry(s,&sessions,link) for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) {
        struct gpu_job *job=&s->jobs[i];
        if (!job->fence || job->reported) continue;
        input_state(job);
        if (!dma_fence_is_signaled(job->fence)) settled=0;
        else if (job->timelines) {
            job->resolved=end_timelines(job->timelines,dma_fence_get_status(job->fence)); job->timelines=NULL;
            (*published)++;
        }
    }
    return settled;
}
int gpud_gpu_reclaim(unsigned long long timeout_ns)
{
    int failed=gpud_gpu_device_error();
    if (failed) return failed;
    struct gpud_memory_budget before,after;
    gpud_memory_budget(&before);
    const struct gpud_gpu_driver_ops *ops=driver_ops();
    if (!ops->reclaim) {
        int error=gpud_gpu_collect();
        if (error) return error;
    }
    unsigned long long began=lkpi_darwin_uptime_ns(),settled_at=began;
    unsigned int published=0;
    if (ops->reclaim) {
        unsigned long long deadline=began+timeout_ns;
        if (ops->reclaim_reserves) {
            ops->reclaim_reserves();
            gpud_gpu_retry_buffers();
            gpud_memory_budget(&after);
            if (after.bytes<before.bytes || after.objects<before.objects) return 1;
        }
        gpud_phase("gpu.reclaim.begin",users,before.bytes);
        while (!jobs_settled(&published)) {
            if (lkpi_darwin_uptime_ns()>=deadline) {
                gpud_phase("gpu.reclaim.unsettled",users,0);
                pr_info("GPU reclaim jobs still running after %llu ns; backing stays held published=%u\n",timeout_ns,published);
                return 0;
            }
            usleep_range(250,500);
        }
        settled_at=lkpi_darwin_uptime_ns();
        int error=ops->reclaim(deadline);
        gpud_phase("gpu.reclaim.end",users,error);
        if (error) return error;
    }
    gpud_memory_budget(&after);
    int progress=after.bytes<before.bytes || after.objects<before.objects;
    if (ops->reclaim) pr_info("GPU reclaim bytes=%llu->%llu objects=%llu->%llu elapsed_us=%llu settle_us=%llu published=%u\n",
        before.bytes,after.bytes,before.objects,after.objects,(lkpi_darwin_uptime_ns()-began)/1000,(settled_at-began)/1000,published);
    return progress;
}
int gpud_gpu_reclaim_pressure(void)
{
    unsigned int held=0;
    unsigned long long bytes=0;
    gpud_gpu_retirement_held(&held,&bytes);
    if (!held) return 0;
    struct gpud_memory_budget budget;
    gpud_memory_budget(&budget);
    return held>=GPUD_V3D_COLLECT_OBJECTS || bytes>=GPUD_V3D_COLLECT_BYTES ||
        budget.bytes>=budget.byte_limit-budget.byte_limit/4 || budget.objects>=budget.object_limit-budget.object_limit/4;
}
static int import_surface_once(struct gpu_session *s,struct gpud_gpu_call *call,const struct gpud_gpu_surface_ref *surface,struct gpud_gpu_result_data *reply,const char **limit)
{
    *limit="session_bo_handles";
    unsigned int flags=call->args.values[0];
    unsigned int identity=surface?surface->identity:0;
    if (!identity) return -EINVAL;
    struct gpu_bo *bo=bo_lookup(&s->bos,BO_IDENTITY,identity);
    if (bo) {
        if (bo->executable!=!!flags) return -EINVAL;
        reply->handle=bo->handle; reply->address=bo->address; reply->length=bo->size; return 0;
    }
    u64 size=surface->size;
    if (!size) return -EINVAL;
    struct gpud_gpu_memory_limits limits;
    gpud_gpu_account_limits(s->budget,&limits);
    if (size>limits.allocation_bytes) return -E2BIG;
    int admitted=driver_ops()->check_import(flags,size);
    if (admitted) return admitted;
    int reserved=bo_reserve(&s->bos);
    if (reserved) return reserved;
    *limit="shared_surface_backing";
    struct dma_buf *buffer=gpud_gpu_surface_export(surface->port,identity);
    if (IS_ERR(buffer)) return PTR_ERR(buffer);
    if (buffer->size!=size) { dma_buf_put(buffer); return -EINVAL; }
    struct gpu_bo imported={.identity=identity,.size=size,.executable=!!flags};
    *limit="session_bytes";
    int error=gpud_gpu_surface_charge(buffer,s->budget,size);
    if (error) { dma_buf_put(buffer); return error; }
    *limit="gpu_mapping";
    error=driver_ops()->import(s,buffer,flags,&imported);
    dma_buf_put(buffer);
    if (error) return error;
    bo_insert(&s->bos,imported); s->bytes+=size;
    reply->handle=imported.handle; reply->address=imported.address; reply->length=imported.size;
    return 0;
}
static int import_surface(struct gpu_session *s,struct gpud_gpu_call *call,const struct gpud_gpu_surface_ref *surface,struct gpud_gpu_result_data *reply)
{
    const char *limit;
    if (!surface) return -EINVAL;
    int error=import_surface_once(s,call,surface,reply,&limit);
    for (unsigned int attempt=0;error==-ENOSPC && attempt<GPUD_GPU_RECLAIM_ATTEMPTS;attempt++) {
        int reclaimed=gpud_gpu_reclaim(GPUD_GPU_RECLAIM_NS);
        if (reclaimed<0) return reclaimed;
        if (!reclaimed) break;
        error=import_surface_once(s,call,surface,reply,&limit);
    }
    if (error==-ENOSPC) pr_err("GPU import ENOSPC limit=%s surface=%u live_bytes=%llu max_bos=%u\n",limit,surface->port,(unsigned long long)s->bytes,GPUD_GPU_MAX_SESSION_BOS);
    return error;
}
static int v3d_extra(struct gpu_session *s,struct gpud_gpu_call *call,struct gpud_gpu_result_data *reply)
{
    switch (call->opcode) {
    case GPUD_GPU_PERFMON_CREATE: {
        if (call->args.perfmon_create.id || !call->args.perfmon_create.ncounters || call->args.perfmon_create.ncounters>32) return -EINVAL;
        struct gpu_perfmon *slot=NULL;
        for (unsigned int i=0;i<GPUD_GPU_MAX_QUERIES;i++) if (!s->perfmons[i].id) { slot=&s->perfmons[i]; break; }
        if (!slot) return -ENOSPC;
        int error=call_ioctl(s,DRM_IOCTL_V3D_PERFMON_CREATE,&reply->args.perfmon_create);
        if (!error) *slot=(struct gpu_perfmon){reply->args.perfmon_create.id,reply->args.perfmon_create.ncounters};
        return error;
    }
    case GPUD_GPU_PERFMON_DESTROY: {
        struct gpu_perfmon *p=find_perfmon(s,call->args.perfmon_destroy.id);
        if (!p) return -ENOENT;
        int error=call_ioctl(s,DRM_IOCTL_V3D_PERFMON_DESTROY,&call->args.perfmon_destroy);
        if (!error) *p=(struct gpu_perfmon){0};
        return error;
    }
    case GPUD_GPU_PERFMON_GET_VALUES: {
        if (call->args.perfmon_values.pad || call->args.perfmon_values.values_ptr) return -EINVAL;
        struct gpu_perfmon *p=find_perfmon(s,call->args.perfmon_values.id);
        if (!p) return -ENOENT;
        memset(&reply->args,0,sizeof(reply->args));
        struct drm_v3d_perfmon_get_values values={.id=p->id,.values_ptr=(uintptr_t)reply->args.values};
        return call_ioctl(s,DRM_IOCTL_V3D_PERFMON_GET_VALUES,&values);
    }
    case GPUD_GPU_PERFMON_GET_COUNTER:
        return call_ioctl(s,DRM_IOCTL_V3D_PERFMON_GET_COUNTER,&reply->args.perfmon_counter);
    case GPUD_GPU_PERFMON_SET_GLOBAL:
        if (!find_perfmon(s,call->args.perfmon_global.id)) return -ENOENT;
        return call_ioctl(s,DRM_IOCTL_V3D_PERFMON_SET_GLOBAL,&call->args.perfmon_global);
    case GPUD_GPU_QUERY_CREATE: {
        unsigned int slot;
        for (slot=0;slot<GPUD_GPU_MAX_QUERIES;slot++) if (!s->queries[slot]) break;
        if (slot==GPUD_GPU_MAX_QUERIES) return -ENOSPC;
        struct drm_syncobj_create create={0};
        int error=call_ioctl(s,DRM_IOCTL_SYNCOBJ_CREATE,&create);
        if (!error) { s->queries[slot]=create.handle; reply->handle=create.handle; }
        return error;
    }
    case GPUD_GPU_QUERY_DESTROY: {
        for (unsigned int i=0;i<GPUD_GPU_MAX_QUERIES;i++) if (s->queries[i] && s->queries[i]==call->args.wait.handle) {
            struct drm_syncobj_destroy destroy={.handle=s->queries[i]};
            int error=call_ioctl(s,DRM_IOCTL_SYNCOBJ_DESTROY,&destroy);
            if (!error) s->queries[i]=0;
            return error;
        }
        return -ENOENT;
    }
    default:return -EOPNOTSUPP;
    }
}
static int gpu_call(void *handle,struct gpud_gpu_call *call,const struct gpud_gpu_surface_ref *surface,const unsigned int *timeline_ports,struct gpud_gpu_result_data *reply)
{
    struct gpu_session *s=handle;
    if (gpud_gpu_device_error()==-EIO) return -EIO;
    if (!s->fault) s->fault=driver_ops()->error(s);
    if (s->fault && call->opcode!=GPUD_GPU_RELEASE_BO) return s->fault;
    if (!broken) broken=gpud_gpu_device_error()?:gpud_gpu_retirement_error();
    if (broken) return broken;
    if (call->opcode==GPUD_GPU_IMPORT_SURFACE && !gpud_v3d_stay_powered()) {
        int error=gpud_gpu_collect(); if (error) return error;
        if (driver_ops()->reclaim && gpud_gpu_reclaim_pressure()) {
            error=gpud_gpu_reclaim(GPUD_GPU_RECLAIM_NS);
            if (error<0) return error;
        }
    }
    if (call->opcode==GPUD_GPU_IMPORT_SURFACE || call->opcode==GPUD_GPU_RELEASE_BO ||
        call->opcode==GPUD_GPU_PANFROST_CREATE_HEAP || call->opcode==GPUD_GPU_PANFROST_SUBMIT ||
        (call->opcode>=GPUD_GPU_SUBMIT_CL && call->opcode<=GPUD_GPU_SUBMIT_CPU)) reclaim_scan=1;
    reply->args=call->args;
    if (call->bo_count>GPUD_GPU_MAX_BOS || call->blob_size>GPUD_GPU_MAX_BLOB) return -E2BIG;
    if ((call->opcode>=GPUD_GPU_SUBMIT_CL && call->opcode<=GPUD_GPU_SUBMIT_CPU) || call->opcode==GPUD_GPU_PANFROST_SUBMIT ||
        (driver_ops()->submit_opcode && call->opcode==driver_ops()->submit_opcode))
        return submit(s,call,timeline_ports,reply);
    switch (call->opcode) {
    case GPUD_GPU_GET_PARAM:
    case GPUD_GPU_PANFROST_GET_PARAM: return driver_ops()->param(s,call,reply);
    case GPUD_GPU_IMPORT_SURFACE: return import_surface(s,call,surface,reply);
    case GPUD_GPU_RELEASE_BO: {
        struct gpu_bo *bo=find_bo(s,call->args.wait.handle);
        if (!bo) return -ENOENT;
        struct drm_gem_close close={.handle=bo->handle};
        int error=driver_ops()->release?driver_ops()->release(s,bo):call_ioctl(s,DRM_IOCTL_GEM_CLOSE,&close);
        if (!error) {
            if (!bo->heap) s->bytes-=bo->size;
            bo_remove(&s->bos,bo);
        }
        return error?:gpud_gpu_retirement_error();
    }
    case GPUD_GPU_PANFROST_CREATE_HEAP: {
        int error=bo_reserve(&s->bos);
        if (error) return error;
        struct gpu_bo heap={0};
        error=driver_ops()->heap(s,call,&heap);
        if (!error) {
            bo_insert(&s->bos,heap);
            reply->handle=heap.handle; reply->address=heap.address; reply->length=heap.size;
        }
        return error;
    }
    default: return driver_ops()->extra(s,call,reply);
    }
}
int gpud_gpu_call(void *handle,struct gpud_gpu_call *call,const struct gpud_gpu_surface_ref *surface,const unsigned int *timeline_ports,struct gpud_gpu_result_data *reply)
{
    int teardown=call->opcode==GPUD_GPU_RELEASE_BO || call->opcode==GPUD_GPU_PERFMON_DESTROY ||
        call->opcode==GPUD_GPU_PERFMON_SET_GLOBAL || call->opcode==GPUD_GPU_QUERY_DESTROY;
    if (teardown) lkpi_darwin_io_begin();
    int error=gpu_call(handle,call,surface,timeline_ports,reply);
    int access_error=teardown?lkpi_darwin_io_end():0;
    if (access_error) {
        gpud_gpu_retirement_fail(access_error);
        broken=access_error; gpud_gpu_state_set(GPUD_GPU_FAILED,access_error);
        return access_error;
    }
    if (!error && call->opcode!=GPUD_GPU_GET_PARAM) gpu_activity();
    return error ?: gpud_gpu_retirement_error();
}
void gpud_gpu_check_inputs(void *handle)
{
    struct gpu_session *s=handle;
    if (gpud_gpu_device_error()) return;
    for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) {
        struct gpu_job *job=&s->jobs[i];
        if (!job->fence || job->reported || !job->dependency || dma_fence_is_signaled(job->dependency)) continue;
        if (input_state(job)) continue;
        if (job->input_deadline && lkpi_darwin_uptime_ns()>=job->input_deadline) {
            pr_warn("GPU job=%llu input not reached in %llu ms; the job keeps waiting until its input is reached or its session closes\n",
                (unsigned long long)job->id,GPUD_GPU_INPUT_REPORT_NS/1000000ULL);
            job->input_deadline=0;
        }
    }
}
int gpud_gpu_poll(void *handle,unsigned long long *id,unsigned long long *cookie,int *result)
{
    struct gpu_session *s=handle;
    for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) {
        struct gpu_job *job=&s->jobs[i];
        if (!job->fence || job->reported) continue;
        int failed=gpud_gpu_device_error();
        if (failed) {
            s->fault=failed; job->reported=1;
            *id=job->id; *cookie=job->cookie; *result=failed;
            dma_fence_remove_callback(job->fence,&job->wake);
            end_timelines(job->timelines,failed<0?failed:-EIO); job->timelines=NULL;
            return 1;
        }
        input_state(job);
        int status=dma_fence_get_status(job->fence);
        if (!status) continue;
        *id=job->id; *cookie=job->cookie; *result=status<0?status:0;
        int resolved=job->timelines?end_timelines(job->timelines,status):job->resolved;
        if (resolved) *result=resolved;
        dma_fence_remove_callback(job->fence,&job->wake);
        dma_fence_put(job->dependency);
        dma_fence_put(job->fence); *job=(struct gpu_job){0};
        reclaim_scan=1;
        return 1;
    }
    return 0;
}
void gpud_gpu_publish_outputs(void *handle)
{
    struct gpu_session *s=handle;
    int failed=gpud_gpu_device_error();
    for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) {
        struct gpu_job *job=&s->jobs[i];
        if (!job->fence || job->reported || !job->timelines) continue;
        int status=failed?(failed<0?failed:-EIO):dma_fence_get_status(job->fence);
        if (!status) continue;
        job->resolved=end_timelines(job->timelines,status); job->timelines=NULL;
    }
}
static void v3d_cancel(struct gpu_session *s)
{
    struct drm_file *file=s->file->private_data;
    struct v3d_file_priv *native=file->driver_priv;
    atomic_set(&native->gpud_cancelled,1);
}
void gpud_gpu_cancel(void *handle)
{
    if (gpud_gpu_device_error()) return;
    struct gpu_session *s=handle;
    driver_ops()->cancel(s);
    for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) {
        struct dma_fence *dependency=s->jobs[i].dependency;
        if (dependency && !dma_fence_is_signaled(dependency)) {
            dma_fence_set_error(dependency,-ECANCELED);
            dma_fence_signal(dependency);
        }
    }
}
int gpud_gpu_idle(void *handle)
{
    struct gpu_session *s=handle;
    for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) if (s->jobs[i].fence && !s->jobs[i].reported) return 0;
    return 1;
}
int gpud_gpu_wait_begin(void *handle,unsigned int bo_handle,void **result)
{
    int failed=gpud_gpu_device_error();
    if (failed) return failed;
    *result=NULL;
    struct gpu_session *s=handle;
    if (!find_bo(s,bo_handle)) return -ENOENT;
    struct drm_gem_object *object=drm_gem_object_lookup(s->file->private_data,bo_handle);
    if (!object) return -ENOENT;
    *result=object;
    return 0;
}
int gpud_gpu_wait_ready(void *handle)
{
    int failed=gpud_gpu_device_error();
    if (failed) return failed;
    struct drm_gem_object *object=handle;
    return dma_resv_test_signaled(object->resv,DMA_RESV_USAGE_READ);
}
void gpud_gpu_wait_end(void *handle) { drm_gem_object_put(handle); }
static void flush_gpu_work(void)
{
    if (gpu) for (unsigned int q=0;q<V3D_MAX_QUEUES;q++) {
        struct drm_gpu_scheduler *sched=&to_v3d_dev(gpu)->queue[q].sched;
        if (sched->ready) {
            gpud_phase("gpu.queue.flush.begin",q,0);
            flush_workqueue(sched->submit_wq);
            gpud_phase("gpu.queue.flush.end",q,0);
        }
    }
    gpud_phase("gpu.exports.flush.begin",0,0);
    gpud_gpu_surface_flush();
    gpud_phase("gpu.exports.flush.end",0,0);
}
static int gpu_collect_pressure(unsigned int held,unsigned long long bytes)
{
    struct gpud_memory_budget budget;
    gpud_memory_budget(&budget);
    unsigned long long now=lkpi_darwin_uptime_ns();
    if (pressure_entries && now-pressure_start>=GPUD_COLLECT_REPORT_NS) {
        pr_info("GPU collection pressure in %llu s entries=%llu\n",(now-pressure_start)/1000000000ULL,pressure_entries);
        pressure_entries=0;
    }
    if (budget.objects>=budget.object_limit-budget.object_limit/4 ||
        budget.bytes>=budget.byte_limit-budget.byte_limit/4 ||
        held>=GPUD_V3D_COLLECT_OBJECTS || bytes>=GPUD_V3D_COLLECT_BYTES) {
        if (!collect_pressure && !pressure_entries++) {
            pressure_start=now;
            pr_info("GPU collection pressure objects=%llu limit=%llu bytes=%llu byte_limit=%llu held=%u held_bytes=%llu; repeats are counted\n",
                budget.objects,budget.object_limit,budget.bytes,budget.byte_limit,held,bytes);
        }
        collect_pressure=1;
    }
    else if (budget.objects<=budget.object_limit/2 && budget.bytes<=budget.byte_limit/2 &&
             held<=GPUD_V3D_COLLECT_LOW_OBJECTS && bytes<=GPUD_V3D_COLLECT_LOW_BYTES)
        collect_pressure=0;
    return collect_pressure;
}
static int gpu_collect_chunks(void)
{
    struct gpud_memory_budget budget;
    gpud_memory_budget(&budget);
    if (budget.objects<budget.object_limit-budget.object_limit/8 && budget.bytes<budget.byte_limit-budget.byte_limit/8) return 1;
    return (int)(budget.object_limit/gpud_gpu_release_chunk())+1;
}
static void gpu_retire_display(unsigned int batches)
{
    while (batches-->1 && gpud_gpu_surface_display_at()!=~0ULL && gpud_gpu_retirement_pending())
        gpud_gpu_retire_batch(gpud_gpu_release_chunk());
}
static int gpu_collect_retained(unsigned int display)
{
    int pending=gpud_gpu_retirement_pending();
    unsigned int held=0;
    unsigned long long bytes=0;
    gpud_gpu_retirement_held(&held,&bytes);
    int force=collect_close || gpu_collect_pressure(held,bytes) || display;
    if (collect_close && !users && gpu && !held && !reclaim_scan) return stop_gpu(0);
    if (!pending && !reclaim_scan) return 0;
    if (!force && gpud_gpu_requests_pending()) { gpu_activity(); return 0; }
    if (!gpu) {
        if (pending) gpud_gpu_retire_batch(gpud_gpu_release_chunk());
        return gpud_gpu_retirement_error();
    }
    int due=gpu_idle_due();
    if (due<0) return due;
    if (!due && !force) return 0;
    v3d_hooks->sched_drain(to_v3d_dev(gpu));
    flush_gpu_work();
    reclaim_scan=v3d_hooks->overflow_trim(to_v3d_dev(gpu),gpu_collect_chunks()*gpud_gpu_release_chunk());
    int error=gpud_gpu_retirement_error();
    if (error) { broken=error; gpud_gpu_state_set(GPUD_GPU_FAILED,error); return error; }
    if (!gpud_gpu_retirement_pending()) { gpu_activity(); return 0; }
    if (!force && gpud_gpu_requests_pending()) { gpu_activity(); return 0; }
    lkpi_darwin_io_begin();
    gpud_phase("gpu.collect.retained.begin",held,bytes);
    if (!force && gpud_gpu_requests_pending()) {
        error=lkpi_darwin_io_end();
        gpu_activity();
        gpud_phase("gpu.collect.retained.end",held,error);
        return error;
    }
    gpud_gpu_state_set(GPUD_GPU_QUIESCING,0);
    error=v3d_hooks->collect_pause(to_v3d_dev(gpu));
    if (!error) error=gpu_retire_power();
    if (!error) {
        int chunks=gpu_collect_chunks();
        for (int i=0;i<chunks && (!i || gpud_gpu_retirement_pending());i++) gpud_gpu_retire_batch(gpud_gpu_release_chunk());
        gpu_retire_display(display);
    }
    if (!error) error=gpud_gpu_retirement_error();
    if (!error) {
        gpud_gpu_mmu_active();
        error=lkpi_darwin_v3d_power(GPUD_POWER_RELEASE,NULL);
    }
    if (error) gpud_gpu_retirement_fail(error);
    int restored=v3d_hooks->collect_resume(to_v3d_dev(gpu));
    if (!error) error=restored;
    int access_error=lkpi_darwin_io_end();
    if (!error) error=access_error ?: gpud_gpu_retirement_error();
    gpud_gpu_state_set(GPUD_GPU_RUNNING,error);
    gpu_activity();
    gpud_phase("gpu.collect.retained.end",held,error);
    if (error) {
        gpud_gpu_retirement_fail(error);
        broken=error; gpud_gpu_state_set(GPUD_GPU_FAILED,error);
        int stopped=gpu_power_off();
        pr_err("GPU retained collection result=%d containment=%d expected=0,0; backing retained and GPU backend disabled until restart\n",error,stopped);
    }
    return error;
}
static int gpu_collect_cycled(unsigned int display)
{
    int pending=gpud_gpu_retirement_pending();
    unsigned int held=0;
    unsigned long long bytes=0;
    gpud_gpu_retirement_held(&held,&bytes);
    int pressure=gpu_collect_pressure(held,bytes);
    int force=(pressure || display) && (pending || reclaim_scan);
    if (!force && gpud_gpu_requests_pending()) { gpu_activity(); return 0; }
    int due=gpu_idle_due();
    if (due<0) return due;
    if (force && gpud_gpu_requests_pending()) due=0;
    if (gpu && force && !due && !suspended) return gpu_collect_retained(display);
    if (!gpu && !due && !pending) return 0;
    if (gpu && !due && !force) return 0;
    if (gpu && (reclaim_scan || pending || !suspended)) {
        v3d_hooks->sched_drain(to_v3d_dev(gpu));
        flush_gpu_work();
        reclaim_scan=v3d_hooks->overflow_trim(to_v3d_dev(gpu),UINT_MAX);
        int pending_error=gpud_gpu_retirement_error();
        if (pending_error) { broken=pending_error; return pending_error; }
        pending=gpud_gpu_retirement_pending();
    }
    if (gpud_gpu_requests_pending()) {
        if (!force) { gpu_activity(); return 0; }
        due=0;
    }
    if (gpu && !due && !pending) return 0;
    if (gpu && force && !due && !suspended) return gpu_collect_retained(display);
    lkpi_darwin_io_begin();
    int error=0;
    if (gpu && !suspended) {
        gpud_phase("gpu.collect.quiesce.begin",users,0);
        gpud_gpu_state_set(GPUD_GPU_QUIESCING,0);
        error=v3d_hooks->power_quiesce(to_v3d_dev(gpu));
        gpud_phase("gpu.collect.quiesce.end",users,error);
        if (error) gpud_gpu_retirement_fail(error);
        int power_error=error ? gpu_power_off() : gpu_retire_power();
        if (!error) error=power_error;
        if (!error) { suspended=1; gpud_gpu_state_set(GPUD_GPU_SUSPENDED,0); }
    }
    if (!error && due) error=gpu_power_off();
    if (!error) {
        gpud_phase("gpu.collect.backing.begin",users,0);
        if (gpu && !due) { gpud_gpu_retire_batch(gpud_gpu_release_chunk()); gpu_retire_display(display); }
        else if (gpu || due) gpud_gpu_retire_buffers();
        else gpud_gpu_retry_buffers();
        gpud_phase("gpu.collect.backing.end",users,0);
    }
    int access_error=lkpi_darwin_io_end();
    if (!error) error=access_error ?: gpud_gpu_retirement_error();
    gpud_phase("gpu.collect.suspend.end",users,error);
    if (error) {
        pr_err("GPU collection result=%d expected=0; backing retained and GPU backend disabled until restart\n",error);
        gpud_gpu_retirement_fail(error);
        broken=error; gpud_gpu_state_set(GPUD_GPU_FAILED,error);
    }
    return error;
}
static int v3d_collect(void)
{
    if (!broken) broken=gpud_gpu_device_error()?:gpud_gpu_retirement_error();
    if (broken) return broken;
    struct gpu_session *s;
    list_for_each_entry(s,&sessions,link) if (!gpud_gpu_idle(s)) { gpu_activity(); return 0; }
    unsigned int held=0;
    unsigned long long bytes=0;
    gpud_gpu_retirement_held(&held,&bytes);
    unsigned int display=held?gpud_gpu_surface_display_due():0;
    int error=gpud_v3d_stay_powered()?gpu_collect_retained(display):gpu_collect_cycled(display);
    if (display) gpud_gpu_surface_display_tried();
    return error;
}
unsigned long long gpud_gpu_input_due(void)
{
    unsigned long long due=~0ULL;
    struct gpu_session *s;
    list_for_each_entry(s,&sessions,link) for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) {
        struct gpu_job *job=&s->jobs[i];
        if (job->fence && job->dependency && job->input_deadline && !dma_fence_is_signaled(job->dependency) && job->input_deadline<due) due=job->input_deadline;
    }
    return due;
}
int gpud_gpu_quiet(void)
{
    if (gpud_gpu_device_error()) return 0;
    struct gpu_session *s;
    list_for_each_entry(s,&sessions,link) if (!gpud_gpu_idle(s)) return 0;
    return 1;
}
unsigned long long gpud_gpu_maintenance_due(unsigned long long now)
{
    if (!gpud_gpu_quiet()) return now;
    const struct gpud_gpu_driver_ops *ops=driver_ops();
    return ops->due?ops->due(now):now;
}
static unsigned long long v3d_due(unsigned long long now)
{
    unsigned long long due=gpud_v3d_maintenance_due(reclaim_scan || collect_close || gpud_gpu_retirement_pending(),
        retained_power,gpud_v3d_stay_powered(),idle_armed,idle_since,now);
    unsigned int held=0;
    unsigned long long bytes=0;
    gpud_gpu_retirement_held(&held,&bytes);
    unsigned long long display=held && !broken?gpud_gpu_surface_display_at():~0ULL;
    return display<due?display:due;
}
int gpud_gpu_collect(void)
{
    int failed=gpud_gpu_device_error();
    if (failed) return failed;
    struct gpu_session *s;
    list_for_each_entry(s,&sessions,link) if (!gpud_gpu_idle(s)) return 0;
    return driver_ops()->collect();
}
static int v3d_closed(int error)
{
    int retained=gpud_v3d_stay_powered();
    if (retained) reclaim_scan=1;
    else { flush_gpu_work(); reclaim_scan=gpu && v3d_hooks->overflow_trim(to_v3d_dev(gpu),0); }
    if (!error) error=gpud_gpu_retirement_error();
    if (!users) {
        if (retained && !error && !broken) {
            collect_close=1;
            gpu_activity();
            return 0;
        }
        int stopped=stop_gpu(!!(error || broken));
        if (error || stopped) return error ?: stopped;
        return gpud_gpu_collect();
    }
    if (error) { broken=error; gpud_gpu_state_set(GPUD_GPU_FAILED,error); return error; }
    gpu_activity();
    return retained?0:gpud_gpu_collect();
}
static void v3d_close(struct gpu_session *s) { lkpi_file_put(s->file); }
int gpud_gpu_close(void *handle)
{
    struct gpu_session *s=handle;
    if (!gpud_gpu_idle(s)) return -EBUSY;
    kfree(s->bos.slots);
    s->bos=(struct gpu_bo_table){0};
    int failed=gpud_gpu_device_error();
    if (failed) {
        list_del(&s->link); list_add_tail(&s->link,&failed_sessions); users--;
        return failed;
    }
    lkpi_darwin_io_begin();
    gpud_phase("gpu.close.file.begin",users,0);
    driver_ops()->close(s);
    gpud_gpu_account_release(s->budget);
    list_del(&s->link); kfree(s); users--;
    int error=lkpi_darwin_io_end();
    if (error) gpud_gpu_retirement_fail(error);
    gpud_phase("gpu.close.file.end",users,error);
    return driver_ops()->closed(error);
}

static void v3d_stats(struct gpud_gpu_stats *stats)
{
    if (gpu) {
        struct v3d_dev *v=to_v3d_dev(gpu);
        mutex_lock(&v->bo_lock); stats->ptes=v->bo_stats.pages_allocated; mutex_unlock(&v->bo_lock);
    }
}
void gpud_gpu_stats(struct gpud_gpu_stats *stats)
{
    memset(stats,0,sizeof(*stats));
    stats->sessions=users;
    struct gpu_session *s;
    list_for_each_entry(s,&sessions,link) {
        stats->bos+=s->bos.count;
        for (unsigned int i=0;i<GPUD_GPU_MAX_JOBS;i++) stats->jobs+=!!s->jobs[i].fence;
    }
    driver_ops()->stats(stats);
}

static int v3d_heap(struct gpu_session *s,struct gpud_gpu_call *call,struct gpu_bo *bo)
{ (void)s; (void)call; (void)bo; return -EOPNOTSUPP; }
static int v3d_session_error(struct gpu_session *s) { (void)s; return 0; }
static const struct gpud_gpu_driver_ops v3d_ops={
    .error=v3d_session_error,
    .initialize=v3d_initialize,.due=v3d_due,.start=start_gpu,.stop=stop_gpu,.open=v3d_open,.close=v3d_close,.closed=v3d_closed,
    .check_import=v3d_check_import,.import=v3d_import,.check=v3d_check,.submit=v3d_submit,.param=gpu_get_param,.heap=v3d_heap,.extra=v3d_extra,
    .collect=v3d_collect,.cancel=v3d_cancel,.stats=v3d_stats
};

