/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include "gpud_device.h"
#include <linux/kernel.h>
#include <linux/dma-buf.h>
#include <linux/dma-fence.h>
#include <linux/dma-resv.h>
#include <linux/fs.h>
#include <linux/pm_runtime.h>
#include <linux/rcupdate.h>
#include <linux/slab.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <lkpi/adreno.h>
#include <lkpi/darwin.h>
#include <lkpi/file.h>
#include <lkpi/lkpi.h>
#include <lkpi/pie_adreno.h>
#include "uapi/drm/msm_drm.h"
#include "gpud.h"
#include "gpud_gpu_backend.h"
#include "gpud_gpu_driver.h"
#include "gpud_gpu_lifecycle.h"
#include "gpud_gpu_memory.h"
#include "piegpu_adreno.h"

#define SAME(name) _Static_assert((int)PIEGPU_ADRENO_PARAM_##name == (int)MSM_PARAM_##name, "MSM parameter")
SAME(GPU_ID); SAME(GMEM_SIZE); SAME(CHIP_ID); SAME(MAX_FREQ); SAME(GMEM_BASE); SAME(FAULTS); SAME(SUSPENDS);
SAME(VA_START); SAME(VA_SIZE); SAME(HIGHEST_BANK_BIT); SAME(UBWC_SWIZZLE); SAME(MACROTILE_MODE); SAME(UCHE_TRAP_BASE);
_Static_assert((unsigned int)PIEGPU_ADRENO_SUBMIT == GPUD_GPU_DRIVER_FIRST, "private opcodes");
_Static_assert(PIEGPU_ADRENO_MAX_COMMANDS * sizeof(struct piegpu_adreno_command) == GPUD_GPU_MAX_BLOB, "command list");
_Static_assert(PIE_ADRENO_JOB_WORDS(PIEGPU_ADRENO_MAX_COMMANDS) <= PIE_ADRENO_RING_LIMIT, "the largest job fits in the ring");

int lkpi_module_init_drm_sched_fence_slab_init(void);
void lkpi_module_exit_drm_sched_fence_slab_fini(void);
int lkpi_module_init_msm_drm_register(void);
void lkpi_module_exit_msm_drm_unregister(void);

struct parked {
	struct list_head link;
	struct gpu_session *session;
	u32 handle;
};
enum { STOPPED, SURFACES, FENCES, REGISTERED };
static struct drm_minor *render;
static unsigned int stage;
static int failure;
static bool suspending;
static unsigned long long stop_retry;
static LIST_HEAD(parked_handles);

static int adreno_ioctl(struct gpu_session *s, unsigned int op, void *data)
{ return drm_ioctl(s->file, op, (unsigned long)data); }

static int handle_idle(struct gpu_session *s, u32 handle)
{
	struct drm_gem_object *object = drm_gem_object_lookup(s->file->private_data, handle);
	if (!object)
		return 1;
	int idle = dma_resv_test_signaled(object->resv, DMA_RESV_USAGE_BOOKKEEP);
	drm_gem_object_put(object);
	return idle;
}
static int handle_close(struct gpu_session *s, u32 handle)
{
	struct drm_gem_close close = { .handle = handle };
	return adreno_ioctl(s, DRM_IOCTL_GEM_CLOSE, &close);
}
static void parked_close(struct gpu_session *s)
{
	struct parked *entry, *next;
	list_for_each_entry_safe(entry, next, &parked_handles, link) {
		if ((s && entry->session != s) || !handle_idle(entry->session, entry->handle))
			continue;
		int error = handle_close(entry->session, entry->handle);
		if (error && error != -EINVAL)
			pr_err("Adreno close of a released handle=%u result=%d\n", entry->handle, error);
		list_del(&entry->link);
		kfree(entry);
	}
}
static void parked_drop(struct gpu_session *s, u32 handle)
{
	struct parked *entry, *next;
	list_for_each_entry_safe(entry, next, &parked_handles, link) {
		if (entry->session != s || (handle && entry->handle != handle))
			continue;
		list_del(&entry->link);
		kfree(entry);
	}
}
static int adreno_release(struct gpu_session *s, struct gpu_bo *bo)
{
	parked_close(s);
	if (handle_idle(s, bo->handle))
		return handle_close(s, bo->handle);
	struct parked *entry = kzalloc(sizeof(*entry), GFP_KERNEL);
	if (!entry)
		return -ENOMEM;
	entry->session = s;
	entry->handle = bo->handle;
	list_add_tail(&entry->link, &parked_handles);
	return 0;
}

static int adreno_stop(int force)
{
	if (gpud_gpu_device_error())
		return -EIO;
	if (suspending || gpud_gpu_session_count())
		return -EBUSY;
	stop_retry = 0;
	if (render) {
		unsigned long long now = lkpi_darwin_uptime_ns();
		int error = pie_adreno_quiesce(render->dev, now + (force > 1 ? GPUD_ADRENO_STOP_DRAIN_MS * 1000000ULL : 0));
		if (error == -ETIMEDOUT || error == -EBUSY) {
			if (force > 1)
				pr_err("Adreno stop after %u ms: jobs still run\n", GPUD_ADRENO_STOP_DRAIN_MS);
			stop_retry = now + GPUD_ADRENO_IDLE_MS * 1000000ULL;
			return force ? -EBUSY : 0;
		}
		if (error)
			return failure = error;
	}
	if (stage >= REGISTERED) {
		gpud_gpu_surface_flush();
		rcu_barrier();
		gpud_minors_lock();
		lkpi_module_exit_msm_drm_unregister();
		gpud_minors_unlock();
	}
	render = NULL;
	if (stage >= FENCES)
		lkpi_module_exit_drm_sched_fence_slab_fini();
	if (stage >= SURFACES)
		gpud_gpu_surface_fini();
	int error = stage ? lkpi_adreno_power(0) : 0;
	if (!error)
		lkpi_adreno_domains_free();
	if (error) {
		gpud_gpu_retirement_fail(error);
		failure = error;
	} else {
		gpud_gpu_retire_buffers();
	}
	stage = STOPPED;
	gpud_gpu_state_set(GPUD_GPU_SUSPENDED, error);
	return error;
}
static int adreno_start(void)
{
	if (gpud_gpu_device_error())
		return -EIO;
	if (failure || gpud_gpu_retirement_error())
		return failure ?: gpud_gpu_retirement_error();
	if (render) {
		stop_retry = 0;
		return 0;
	}
	if (!gpud_graphics_ready())
		return -ENODEV;
	int error = lkpi_adreno_ready();
	if (error)
		return error;
	error = gpud_gpu_surface_init();
	if (error)
		return error;
	stage = SURFACES;
	error = lkpi_module_init_drm_sched_fence_slab_init();
	if (!error) {
		int registered = 0;
		stage = FENCES;
		render = lkpi_gpu_bind(lkpi_module_init_msm_drm_register, "msm", &registered, &error);
		if (registered)
			stage = REGISTERED;
		if (!error && !render)
			error = -ENODEV;
	}
	if (!error) {
		struct device *gmu = pie_adreno_gmu(render->dev);
		if (gmu)
			lkpi_irq_gpu_owned(gmu);
		pm_runtime_set_autosuspend_delay(render->dev->dev, GPUD_ADRENO_IDLE_MS);
		return 0;
	}
	int stopped = adreno_stop(1);
	if (stopped)
		pr_err("Adreno stop after a failed start result=%d start=%d\n", stopped, error);
	return error;
}
static int adreno_initialize(void) { return lkpi_adreno_ready(); }
static int adreno_open(struct gpu_session *s)
{
	if (!render)
		return -ENODEV;
	lkpi_darwin_io_begin();
	int error = gpud_drm_file_open(render, (void **)&s->file);
	int access_error = lkpi_darwin_io_end();
	if (error)
		return error;
	error = access_error ?: pie_adreno_file_setup(render->dev, s->file->private_data);
	if (error) {
		lkpi_file_put(s->file);
		s->file = NULL;
		lkpi_adreno_report_fault();
	}
	return error;
}
static void adreno_close(struct gpu_session *s)
{
	parked_drop(s, 0);
	lkpi_file_put(s->file);
}
static int adreno_closed(int error)
{
	gpud_gpu_surface_flush();
	rcu_barrier();
	return error || gpud_gpu_session_count() || suspending ? error : adreno_stop(0);
}
static int adreno_session_error(struct gpu_session *s) { return pie_adreno_session_error(s->file->private_data); }
static int adreno_check_import(unsigned int flags, unsigned long long size)
{ (void)size; return flags ? -EOPNOTSUPP : 0; }
static int adreno_import(struct gpu_session *s, struct dma_buf *buffer, unsigned int flags, struct gpu_bo *bo)
{
	if (flags)
		return -EOPNOTSUPP;
	parked_close(s);
	u32 handle = 0;
	u64 address = 0;
	int error = pie_adreno_import(render->dev, s->file->private_data, buffer, &handle, &address);
	if (error)
		return error;
	parked_drop(s, handle);
	bo->handle = handle;
	bo->address = address;
	return 0;
}
static int adreno_check(struct gpu_session *s, struct gpud_gpu_call *call, unsigned int *command,
    struct gpud_gpu_extension **cpu)
{
	(void)cpu;
	if (call->opcode != PIEGPU_ADRENO_SUBMIT)
		return -EOPNOTSUPP;
	const struct piegpu_adreno_submit *args = (const void *)&call->args;
	const struct piegpu_adreno_command *commands = (const void *)call->blob;
	for (unsigned int i = 0; i < call->bo_count; i++)
		if (!gpud_gpu_find_bo(s, call->bos[i]))
			return -ENOENT;
	if (!args->command_count || args->command_count > PIEGPU_ADRENO_MAX_COMMANDS)
		return -EINVAL;
	for (unsigned int i = 0; i < args->command_count; i++) {
		const struct piegpu_adreno_command *c = &commands[i];
		if (c->reserved || !c->size || ((c->offset | c->size) & 3))
			return -EINVAL;
		const struct gpu_bo *bo = gpud_gpu_find_bo(s, c->bo);
		if (!bo)
			return -ENOENT;
		if ((u64)c->offset + c->size > bo->size)
			return -EINVAL;
	}
	*command = DRM_IOCTL_MSM_GEM_SUBMIT;
	return 0;
}
#define JOB_BOS (GPUD_GPU_MAX_BOS + PIEGPU_ADRENO_MAX_COMMANDS)
#define JOB_SLOTS 4096U
struct adreno_job {
	struct drm_msm_gem_submit_cmd cmds[PIEGPU_ADRENO_MAX_COMMANDS];
	struct drm_msm_gem_submit_bo bos[JOB_BOS];
	u16 slots[JOB_SLOTS];
	unsigned int count;
};
_Static_assert(JOB_SLOTS >= 2 * JOB_BOS && !(JOB_SLOTS & (JOB_SLOTS - 1)), "a slot is always free");
static unsigned int job_bo(struct adreno_job *job, u32 handle)
{
	unsigned int slot = handle * 2654435761U >> 20;
	_Static_assert(JOB_SLOTS == 1U << (32 - 20), "the hash covers the slots");
	for (; job->slots[slot]; slot = (slot + 1) % JOB_SLOTS)
		if (job->bos[job->slots[slot] - 1].handle == handle)
			return job->slots[slot] - 1;
	job->bos[job->count].flags = MSM_SUBMIT_BO_READ | MSM_SUBMIT_BO_WRITE;
	job->bos[job->count].handle = handle;
	job->slots[slot] = ++job->count;
	return job->count - 1;
}
static int adreno_submit(struct gpu_session *s, struct gpud_gpu_call *call, unsigned int command,
    struct gpud_gpu_extension *cpu, unsigned int input, unsigned int output)
{
	(void)cpu;
	const struct piegpu_adreno_submit *args = (const void *)&call->args;
	const struct piegpu_adreno_command *commands = (const void *)call->blob;
	struct drm_msm_syncobj wait = { .handle = input }, signal = { .handle = output };
	struct adreno_job *job = kzalloc(sizeof(*job), GFP_KERNEL);
	int error = job ? 0 : -ENOMEM;
	if (!error) {
		parked_close(s);
		for (unsigned int i = 0; i < args->command_count; i++) {
			job->cmds[i].type = MSM_SUBMIT_CMD_BUF;
			job->cmds[i].submit_idx = job_bo(job, commands[i].bo);
			job->cmds[i].submit_offset = commands[i].offset;
			job->cmds[i].size = commands[i].size;
		}
		for (unsigned int i = 0; i < call->bo_count; i++)
			job_bo(job, call->bos[i]);
		struct drm_msm_gem_submit submit = {
			.flags = MSM_PIPE_3D0 | MSM_SUBMIT_NO_IMPLICIT | MSM_SUBMIT_SYNCOBJ_OUT | (input ? MSM_SUBMIT_SYNCOBJ_IN : 0),
			.nr_bos = job->count, .nr_cmds = args->command_count,
			.bos = (uintptr_t)job->bos, .cmds = (uintptr_t)job->cmds,
			.in_syncobjs = input ? (uintptr_t)&wait : 0, .nr_in_syncobjs = !!input,
			.out_syncobjs = (uintptr_t)&signal, .nr_out_syncobjs = 1, .syncobj_stride = sizeof(signal),
		};
		lkpi_darwin_cache_flush_phys(0, 0);
		error = adreno_ioctl(s, command, &submit);
	}
	kfree(job);
	unsigned long long dropped;
	if (error && lkpi_log_due(&s->log_limit, lkpi_darwin_uptime_ns(), &dropped))
		pr_err("Adreno submit session=%llu result=%d dropped=%llu\n", (unsigned long long)call->session, error, dropped);
	return error;
}
static int adreno_param(struct gpu_session *s, struct gpud_gpu_call *call, struct gpud_gpu_result_data *reply)
{ (void)s; (void)call; (void)reply; return -EOPNOTSUPP; }
static int adreno_heap(struct gpu_session *s, struct gpud_gpu_call *call, struct gpu_bo *bo)
{ (void)s; (void)call; (void)bo; return -EOPNOTSUPP; }
static int adreno_extra(struct gpu_session *s, struct gpud_gpu_call *call, struct gpud_gpu_result_data *reply)
{
	if (call->opcode != PIEGPU_ADRENO_GET_PARAM)
		return -EOPNOTSUPP;
	struct piegpu_adreno_get_param *query = (void *)&reply->args;
	struct drm_msm_param param = { .pipe = MSM_PIPE_3D0, .param = query->param };
	switch (query->param) {
	case PIEGPU_ADRENO_PARAM_GPU_ID: case PIEGPU_ADRENO_PARAM_GMEM_SIZE: case PIEGPU_ADRENO_PARAM_CHIP_ID:
	case PIEGPU_ADRENO_PARAM_MAX_FREQ: case PIEGPU_ADRENO_PARAM_GMEM_BASE: case PIEGPU_ADRENO_PARAM_FAULTS:
	case PIEGPU_ADRENO_PARAM_SUSPENDS: case PIEGPU_ADRENO_PARAM_VA_START: case PIEGPU_ADRENO_PARAM_VA_SIZE:
	case PIEGPU_ADRENO_PARAM_HIGHEST_BANK_BIT: case PIEGPU_ADRENO_PARAM_UBWC_SWIZZLE:
	case PIEGPU_ADRENO_PARAM_MACROTILE_MODE: case PIEGPU_ADRENO_PARAM_UCHE_TRAP_BASE:
		break;
	default:
		return -EINVAL;
	}
	int error = adreno_ioctl(s, DRM_IOCTL_MSM_GET_PARAM, &param);
	if (!error)
		query->value = param.value;
	return error;
}
static void adreno_cancel(struct gpu_session *s) { pie_adreno_cancel(s->file->private_data); }
static void adreno_stats(struct gpud_gpu_stats *stats) { (void)stats; }
static unsigned long long adreno_due(unsigned long long now)
{
	if (!render || suspending)
		return ~0ULL;
	unsigned long long due = pie_adreno_due(render->dev, now);
	if (due == ~0ULL && gpud_gpu_retirement_pending())
		return now;
	if (stop_retry && stop_retry < due)
		due = stop_retry;
	if (!list_empty(&parked_handles) && now + GPUD_ADRENO_PARK_MS * 1000000ULL < due)
		due = now + GPUD_ADRENO_PARK_MS * 1000000ULL;
	return due;
}
static int adreno_collect(void)
{
	if (gpud_gpu_device_error())
		return -EIO;
	if (failure)
		return failure;
	if (stop_retry && !suspending && lkpi_darwin_uptime_ns() >= stop_retry) {
		int error = adreno_stop(0);
		if (error)
			return error;
	}
	if (render) {
		parked_close(NULL);
		gpud_gpu_surface_flush();
		rcu_barrier();
		int error = pie_adreno_collect(render->dev);
		if (error)
			return error;
		if (pm_runtime_status_suspended(render->dev->dev) && !gpud_gpu_retirement_error())
			gpud_gpu_retire_buffers();
	}
	return gpud_gpu_retirement_error();
}
static int adreno_reclaim(unsigned long long deadline)
{
	(void)deadline;
	return adreno_collect();
}
static int adreno_suspend(unsigned long long deadline)
{
	if (failure || gpud_gpu_retirement_error() || gpud_gpu_device_error()) {
		int released = lkpi_adreno_power_end();
		pr_info("Adreno suspend after a GPU failure: power off result=%d\n", released);
		return 0;
	}
	if (!render)
		return 0;
	int error = pie_adreno_quiesce(render->dev, deadline);
	suspending = !error;
	return error;
}
static int adreno_resume(unsigned int flags)
{
	if (!suspending)
		return 0;
	suspending = false;
	int error = pie_adreno_unquiesce(render->dev);
	if (flags & GPUD_GPU_RESUME_LOST)
		error = -EIO;
	if (error || gpud_gpu_session_count())
		return error;
	return adreno_stop(0);
}
const struct gpud_gpu_driver_ops gpud_adreno_ops = {
	.error = adreno_session_error, .initialize = adreno_initialize, .due = adreno_due,
	.start = adreno_start, .stop = adreno_stop, .open = adreno_open, .close = adreno_close, .closed = adreno_closed,
	.check_import = adreno_check_import, .import = adreno_import, .check = adreno_check, .submit = adreno_submit,
	.param = adreno_param, .heap = adreno_heap, .extra = adreno_extra, .collect = adreno_collect,
	.cancel = adreno_cancel, .stats = adreno_stats, .reclaim = adreno_reclaim,
	.suspend = adreno_suspend, .resume = adreno_resume, .release = adreno_release,
	.submit_opcode = PIEGPU_ADRENO_SUBMIT,
};
