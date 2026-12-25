/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/xarray.h>
#include <linux/workqueue.h>
#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_atomic_uapi.h>
#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_encoder.h>
#include <drm/drm_file.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem_dma_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_modes.h>
#include <drm/drm_modeset_lock.h>
#include <drm/drm_plane.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_property.h>
#include <drm/drm_vblank.h>
#include <lkpi/darwin.h>
#include <lkpi/file.h>
#include "drm_crtc_internal.h"
#include "vc4/vc4_drv.h"
#include "gpud.h"
#include "gpud_abi_compat.h"
#include "gpud_console_budget.h"
#include "gpud_display_modes.h"
#include "gpud_display_backend.h"
#include "gpud_hud.h"
#include "gpud_timeline.h"
#include "gpud_loop.h"
struct surface_gem {
    struct drm_gem_dma_object dma;
    void *import;
};
struct display_route {
    u32 id;
    struct drm_crtc *crtc;
    struct gpud_display_mode mode;
    bool pending, vblank, enabled, hud_pending;
    u64 hud_sequence, hud_time;
    struct drm_framebuffer *hud_fbs[2];
    u64 cookie, last_sequence;
    bool primary, direct;
    u64 presented;
    struct drm_plane *primary_plane, *overlay_plane, *hud_plane;
};
static struct display_route routes[GPUD_DISPLAY_MAX_OUTPUTS];
static unsigned long long route_refresh_ns(const struct display_route *route)
{
    const struct drm_display_mode *a=route->crtc && route->crtc->state && route->crtc->state->enable?&route->crtc->state->adjusted_mode:NULL;
    if (a && a->clock) return (u64)a->htotal*a->vtotal*1000000ULL/a->clock;
    const struct gpud_display_mode *m=&route->mode;
    return m->clock?(u64)m->htotal*m->vtotal*1000000ULL/m->clock:0;
}
static unsigned int route_count;
struct plane_binding {
    u32 id;
    struct drm_crtc *crtc;
    struct drm_plane *planes[3];
    u32 properties[3][12];
    bool mutable_zpos[3];
};
static struct plane_binding bindings[GPUD_DISPLAY_MAX_OUTPUTS];
static unsigned int binding_count;
static u64 binding_generation;
static int bind_planes(void);
static struct file *display_file;
static wait_queue_entry_t event_wait;
static struct { wait_queue_entry_t wait; wait_queue_head_t *head; } vblank_waits[GPUD_DISPLAY_MAX_OUTPUTS];
static u64 vblank_targets[GPUD_DISPLAY_MAX_OUTPUTS][3];
static atomic_t hotplug = ATOMIC_INIT(1);
static u64 generation = 1, reported_generation;
_Static_assert(sizeof(struct gpud_display_mode) == sizeof(struct drm_mode_modeinfo), "DRM mode layout");

void gpud_display_hotplug(void) { atomic_inc(&hotplug); gpud_loop_wake(GPUD_LOOP_DISPLAY, GPUD_WAKE_DISPLAY); }
static int display_wake(wait_queue_entry_t *entry, unsigned int mode, int flags, void *key)
{
    (void)entry; (void)mode; (void)flags; (void)key;
    gpud_loop_wake(GPUD_LOOP_DISPLAY, GPUD_WAKE_DISPLAY);
    return 0;
}
static struct drm_device *device(void) { return gpud_vc4_device(); }
int gpud_vc4_display_available(void) { return device()!=NULL; }
static int refresh_outputs(void)
{
    struct drm_device *dev = device();
    if (!dev) return -ENODEV;
    if (!atomic_xchg(&hotplug, 0)) return 0;
    mutex_lock(&dev->mode_config.mutex);
    struct drm_connector_list_iter iterator;
    struct drm_connector *connector;
    drm_connector_list_iter_begin(dev, &iterator);
    drm_for_each_connector_iter(connector, &iterator) {
        if (connector->connector_type == DRM_MODE_CONNECTOR_WRITEBACK) continue;
        connector->funcs->fill_modes(connector, dev->mode_config.max_width, dev->mode_config.max_height);
    }
    drm_connector_list_iter_end(&iterator);
    mutex_unlock(&dev->mode_config.mutex);
    generation++;
    return 1;
}
unsigned long long gpud_vc4_display_generation(void)
{
    if (device()) refresh_outputs();
    return generation;
}
static void output_modes(struct gpud_display_output *output, struct drm_connector *connector)
{
    const struct drm_display_mode *preferred = gpud_connector_fallback_mode(connector, 0, 0);
    struct drm_display_mode *mode;
    list_for_each_entry(mode, &connector->modes, head) {
        if (mode->status != MODE_OK) continue;
        if (output->mode_count < GPUD_DISPLAY_MAX_MODES) {
            drm_mode_convert_to_umode((struct drm_mode_modeinfo *)&output->modes[output->mode_count], mode);
            gpud_display_mode_preferred(&output->modes[output->mode_count], mode == preferred);
        }
        output->mode_count++;
    }
}
int gpud_vc4_display_outputs(unsigned int index, struct gpud_display_output *output,
    unsigned int *count, unsigned long long *current_generation)
{
    memset(output, 0, sizeof(*output));
    *count = 0;
    *current_generation = generation;
    struct drm_device *dev = device();
    if (!dev) return index ? -ENOENT : 0;
    int error = refresh_outputs();
    if (error < 0) return error;
    error = -ENOENT;
    drm_modeset_lock_all(dev);
    struct drm_connector_list_iter iterator;
    struct drm_connector *connector;
    drm_connector_list_iter_begin(dev, &iterator);
    drm_for_each_connector_iter(connector, &iterator) {
        if (connector->connector_type == DRM_MODE_CONNECTOR_WRITEBACK) continue;
        if (connector->status!=connector_status_connected && !(connector->state && connector->state->crtc)) continue;
        unsigned int number = (*count)++;
        if (number != index) continue;
        output->id = connector->base.id;
        output->connection = connector->status;
        strscpy(output->name, connector->name, sizeof(output->name));
        output_modes(output, connector);
        if (connector->state && connector->state->crtc) {
            struct drm_crtc_state *state = connector->state->crtc->state;
            if (state && state->active) {
                output->enabled = 1;
                drm_mode_convert_to_umode((struct drm_mode_modeinfo *)&output->current_mode, &state->mode);
            }
        }
        struct gpud_display_mode kept;
        if (!output->enabled && !gpud_console_kept_mode(connector->base.id, &kept))
            gpud_display_output_kept(output, &kept);
        if (connector->edid_blob_ptr) {
            output->edid_length = connector->edid_blob_ptr->length;
            memcpy(output->edid, connector->edid_blob_ptr->data, min_t(size_t, sizeof(output->edid), output->edid_length));
        }
        error = output->mode_count > GPUD_DISPLAY_MAX_MODES || output->edid_length > GPUD_DISPLAY_MAX_EDID ? -ENOSPC : 0;
    }
    drm_connector_list_iter_end(&iterator);
    drm_modeset_unlock_all(dev);
    *current_generation = generation;
    if (*count > GPUD_DISPLAY_MAX_OUTPUTS) return -E2BIG;
    return error;
}
static void surface_free(struct drm_gem_object *object)
{
    struct surface_gem *gem = container_of(to_drm_gem_dma_obj(object), struct surface_gem, dma);
    if (gem->import) gpud_platform_memory_free(gem->import);
    drm_gem_object_release(object);
    kfree(gem);
}
static const struct drm_gem_object_funcs surface_funcs = { .free = surface_free };
static const struct drm_framebuffer_funcs fb_funcs = { .destroy = drm_gem_fb_destroy, .create_handle = drm_gem_fb_create_handle };
static int framebuffer_for_surface(const struct gpud_surface *source,const struct gpud_surface_layout *layout,bool owned,struct drm_framebuffer **result)
{
    struct gpud_surface info=*source;
    int error;
    const struct drm_format_info *format = drm_format_info(info.format);
    if (!format || format->num_planes != layout->plane_count) {
        if (owned) gpud_platform_memory_free(info.handle);
        return -EINVAL;
    }
    struct surface_gem *gem = kzalloc(sizeof(*gem), GFP_KERNEL);
    struct drm_framebuffer *fb = kzalloc(sizeof(*fb), GFP_KERNEL);
    if (!gem || !fb) {
        kfree(gem); kfree(fb); if (owned) gpud_platform_memory_free(info.handle); return -ENOMEM;
    }
    drm_gem_private_object_init(device(), &gem->dma.base, info.length);
    gem->dma.base.funcs = &surface_funcs;
    gem->dma.dma_addr = info.bus;
    gem->import = owned ? info.handle : NULL;
    struct drm_mode_fb_cmd2 command = { .width = info.width, .height = info.height,
        .pixel_format = info.format, .flags = DRM_MODE_FB_MODIFIERS };
    for (unsigned int i=0;i<format->num_planes;i++) {
        command.offsets[i] = layout->offsets[i];
        command.pitches[i] = layout->pitches[i];
        command.modifier[i] = layout->modifier;
        if (i) drm_gem_object_get(&gem->dma.base);
        fb->obj[i] = &gem->dma.base;
    }
    drm_helper_mode_fill_fb_struct(device(), fb, format, &command);
    error = drm_framebuffer_init(device(), fb, &fb_funcs);
    if (error) {
        for (unsigned int i=0;i<format->num_planes;i++) drm_gem_object_put(&gem->dma.base);
        kfree(fb); return error;
    }
    *result=fb; return 0;
}
static bool vc4_prepared_hud(struct display_route *);
static dma_addr_t hud_address(struct drm_framebuffer *fb)
{
    return to_drm_gem_dma_obj(fb->obj[0])->dma_addr+fb->offsets[0];
}
static bool hud_pair_swappable(struct drm_framebuffer *fbs[2])
{
    if (to_vc4_dev(device())->gen<VC4_GEN_6_C) return true;
    return (upper_32_bits(hud_address(fbs[0]))&0xff)==(upper_32_bits(hud_address(fbs[1]))&0xff);
}
static bool worker_busy(struct display_route *route)
{
    struct drm_crtc_commit *commit=route->crtc->state?route->crtc->state->commit:NULL;
    return route->pending || (commit && !try_wait_for_completion(&commit->hw_done));
}
static u64 native_serial;
static const struct drm_mode_config_funcs *native_funcs;
static struct drm_mode_config_funcs guarded_funcs;
static struct drm_atomic_state *hud_submission;
static struct display_route *hud_route;
static int checked_commit(struct drm_device *dev,struct drm_atomic_state *state,bool nonblock)
{
    if (state==READ_ONCE(hud_submission)) {
        if (WARN_ON_ONCE(worker_busy(hud_route))) return -EBUSY;
        if (!state->async_update) return -EINVAL;
    }
    struct drm_plane *plane; struct drm_plane_state *ps; int i;
    for_each_new_plane_in_state(state,plane,ps,i) {
        struct vc4_plane_state *vs=to_vc4_plane_state(ps);
        if (WARN_ON_ONCE(ps->crtc && ps->fb && ps->visible && (!vs->dlist_initialized || !vs->dlist_count))) return -EINVAL;
    }
    int error=native_funcs->atomic_commit(dev,state,nonblock);
    if (!error && !state->async_update) __atomic_add_fetch(&native_serial,1,__ATOMIC_RELEASE);
    return error;
}
static unsigned int hud_latched(struct display_route *route,u64 sequence,u64 timestamp)
{
    if (!route->hud_pending || sequence<=route->hud_sequence+1 || timestamp<route->hud_time) return 0;
    route->hud_pending=false; return 1;
}
static int open_file(void)
{
    if (display_file) return 0;
    struct drm_minor *minor = device() ? gpud_find_minor(device(), NULL, DRM_MINOR_PRIMARY) : NULL;
    if (!minor) return -ENODEV;
    int error = gpud_drm_file_open(minor, (void **)&display_file);
    if (!error) {
        native_funcs=device()->mode_config.funcs;
        guarded_funcs=*native_funcs; guarded_funcs.atomic_commit=checked_commit;
        device()->mode_config.funcs=&guarded_funcs;
        struct drm_file *file = display_file->private_data;
        init_waitqueue_func_entry(&event_wait, display_wake);
        add_wait_queue(&file->event_wait, &event_wait);
    }
    return error;
}
static bool same_mode(const struct gpud_display_mode *requested, const struct drm_display_mode *mode)
{
    struct drm_mode_modeinfo candidate;
    drm_mode_convert_to_umode(&candidate, mode);
    return requested->clock == candidate.clock && requested->hdisplay == candidate.hdisplay &&
        requested->hsync_start == candidate.hsync_start && requested->hsync_end == candidate.hsync_end &&
        requested->htotal == candidate.htotal && requested->hskew == candidate.hskew &&
        requested->vdisplay == candidate.vdisplay && requested->vsync_start == candidate.vsync_start &&
        requested->vsync_end == candidate.vsync_end && requested->vtotal == candidate.vtotal &&
        requested->vscan == candidate.vscan && requested->flags == candidate.flags;
}
static u64 route_due(unsigned int i)
{
    u64 due = 0;
    for (unsigned int j = 0; j < 3; j++) if (vblank_targets[i][j] && (!due || vblank_targets[i][j] < due)) due = vblank_targets[i][j];
    return due;
}
static void hold_vblank(unsigned int i, bool hold)
{
    struct display_route *route = &routes[i];
    bool active = route->crtc && route->crtc->state && route->crtc->state->active;
    if (hold && active && !route->vblank && !drm_crtc_vblank_get(route->crtc)) {
        route->vblank = true;
        vblank_waits[i].head = &device()->vblank[drm_crtc_index(route->crtc)].queue;
        init_waitqueue_func_entry(&vblank_waits[i].wait, display_wake);
        add_wait_queue(vblank_waits[i].head, &vblank_waits[i].wait);
    }
    if ((!hold || !active) && route->vblank) {
        if (vblank_waits[i].head) remove_wait_queue(vblank_waits[i].head, &vblank_waits[i].wait);
        vblank_waits[i].head = NULL;
        drm_crtc_vblank_put(route->crtc);
        route->vblank = false;
    }
}
static void drop_vblank_refs(void)
{
    memset(vblank_targets, 0, sizeof(vblank_targets));
    for (unsigned int i = 0; i < route_count; i++) {
        if (vblank_waits[i].head) {
            remove_wait_queue(vblank_waits[i].head, &vblank_waits[i].wait);
            vblank_waits[i].head = NULL;
        }
        if (routes[i].vblank) { drm_crtc_vblank_put(routes[i].crtc); routes[i].vblank = false; }
    }
}

int gpud_vc4_display_poll(struct gpud_display_update *update)
{
    memset(update, 0, sizeof(*update));
    if (!device()) return 0;
    int error = refresh_outputs();
    if (error < 0) return error;
    if (generation != reported_generation) {
        reported_generation = generation;
        update->kind = GPUD_DISPLAY_HOTPLUG; update->generation = generation; return 1;
    }
    if (!display_file) return 0;
    struct drm_event_vblank event = {0};
    long size = drm_read(display_file, (char *)&event, sizeof(event), &display_file->f_pos);
    if (size != -EAGAIN) {
        if (size != sizeof(event) || event.base.length != sizeof(event) || event.base.type != DRM_EVENT_FLIP_COMPLETE)
            return -EIO;
        for (unsigned int i = 0; i < route_count; i++) {
            struct display_route *route = &routes[i];
            if (event.user_data != route->id || !route->pending || (event.crtc_id && event.crtc_id != route->crtc->base.id)) continue;
            route->pending = false;
            hold_vblank(i, route_due(i) != 0);
            update->kind = GPUD_DISPLAY_PRESENTED;
            update->output_id = route->id;
            update->cookie = route->cookie; update->direct=route->direct;
            update->refresh_ns = route_refresh_ns(route);
            u64 observed_sequence=drm_crtc_vblank_count(route->crtc);
            update->sequence=(observed_sequence&~0xffffffffULL)|event.sequence;
            if (update->sequence>observed_sequence && update->sequence>0xffffffffULL) update->sequence-=1ULL<<32;
            update->timestamp_ns = (u64)event.tv_sec * 1000000000 + (u64)event.tv_usec * 1000;
            update->hud_latched=hud_latched(route,update->sequence,update->timestamp_ns);
            route->presented = update->timestamp_ns;
            gpud_vc4_finish_takeover(device());
            return 1;
        }
        return -EIO;
    }
    for (unsigned int i = 0; i < route_count; i++) {
        struct display_route *route = &routes[i];
        u64 due = route_due(i);
        if (!route->vblank || !due) continue;
        ktime_t time;
        u64 sequence = drm_crtc_vblank_count_and_time(route->crtc, &time);
        if (sequence == route->last_sequence || sequence < due) continue;
        route->last_sequence = sequence;
        update->kind = GPUD_DISPLAY_VBLANK;
        update->output_id = route->id;
        update->sequence = sequence;
        update->timestamp_ns = time;
        update->hud_latched=hud_latched(route,sequence,time);
        return 1;
    }
    return 0;
}
static void vc4_drop_prepared(void);
int gpud_vc4_display_close(void)
{
    vc4_drop_prepared();
    drop_vblank_refs();
    int drop_error = 0;
    if (display_file) {
        struct drm_file *file = display_file->private_data;
        remove_wait_queue(&file->event_wait, &event_wait);
        drop_error = drm_ioctl(display_file, DRM_IOCTL_DROP_MASTER, 0);
        lkpi_file_put(display_file);
        display_file = NULL;
    }
    int error = gpud_console_reclaim();
    unsigned int outputs;
    int status = gpud_console_status(&outputs);
    if (!error) error = status;
    if (error && !gpud_console_memory_short(error)) gpud_console_quiesce();
    flush_workqueue(system_unbound_wq);
    flush_workqueue(system_wq);
    if (native_funcs) { device()->mode_config.funcs=native_funcs; native_funcs=NULL; }
    binding_count=0; binding_generation=0; memset(bindings,0,sizeof(bindings));
    gpud_display_hotplug();
    for (unsigned int i=0;i<route_count;i++) for (unsigned int j=0;j<2;j++)
        if (routes[i].hud_fbs[j]) drm_framebuffer_put(routes[i].hud_fbs[j]);
    memset(routes, 0, sizeof(routes)); route_count=0;
    return error ? error : drop_error;
}
static int bind_planes(void)
{
    if (binding_count && binding_generation==generation) return 0;
    struct drm_device *dev = device();
    if (!dev) return -ENODEV;
    int error = refresh_outputs();
    if (error < 0) return error;
    struct plane_binding next[GPUD_DISPLAY_MAX_OUTPUTS] = {0};
    unsigned int count = 0;
    u32 used = 0;
    drm_modeset_lock_all(dev);
    struct drm_connector_list_iter iterator;
    struct drm_connector *connector;
    drm_connector_list_iter_begin(dev, &iterator);
    drm_for_each_connector_iter(connector, &iterator) {
        if (connector->connector_type == DRM_MODE_CONNECTOR_WRITEBACK) continue;
        if (connector->status!=connector_status_connected && !(connector->state && connector->state->crtc)) continue;
        u32 possible = 0;
        struct drm_encoder *encoder;
        drm_connector_for_each_possible_encoder(connector, encoder) possible |= encoder->possible_crtcs;
        struct drm_crtc *crtc = connector->state ? connector->state->crtc : NULL;
        if (!crtc || (used & drm_crtc_mask(crtc))) {
            crtc = NULL;
            struct drm_crtc *candidate;
            drm_for_each_crtc(candidate, dev) if ((possible & drm_crtc_mask(candidate)) && !(used & drm_crtc_mask(candidate))) {
                crtc = candidate; break;
            }
        }
        if (!crtc) continue;
        if (count == GPUD_DISPLAY_MAX_OUTPUTS) { error = -ENOSPC; break; }
        next[count].id = connector->base.id;
        next[count].crtc = crtc;
        next[count].planes[0] = crtc->primary;
        used |= drm_crtc_mask(crtc);
        struct drm_plane *plane;
        for (unsigned int pass = 0; pass < 2; pass++) {
            unsigned int role=pass?1:2;
            drm_for_each_plane(plane, dev) {
                if (plane->type != DRM_PLANE_TYPE_OVERLAY || !(plane->possible_crtcs & drm_crtc_mask(crtc))) continue;
                bool taken = false;
                for (unsigned int i = 0; i <= count; i++) for (unsigned int j = 0; j < 3; j++)
                    if (next[i].planes[j] == plane) taken = true;
                if (!taken) { next[count].planes[role] = plane; break; }
            }
        }
        if (error < 0) break;
        const char *names[12]={"FB_ID","CRTC_ID","SRC_X","SRC_Y","SRC_W","SRC_H","CRTC_X","CRTC_Y","CRTC_W","CRTC_H","zpos","alpha"};
        for (unsigned int role=0;role<3;role++) if (next[count].planes[role]) {
            struct drm_object_properties *properties=next[count].planes[role]->base.properties;
            for (unsigned int k=0;k<properties->count;k++) {
                struct drm_property *property=properties->properties[k];
                for (unsigned int n=0;n<12;n++) if (!strcmp(property->name,names[n]) && !(property->flags&DRM_MODE_PROP_IMMUTABLE))
                    next[count].properties[role][n]=property->base.id;
            }
            next[count].mutable_zpos[role]=next[count].properties[role][10]!=0;
        }
        count++;
    }
    drm_connector_list_iter_end(&iterator);
    drm_modeset_unlock_all(dev);
    if (error < 0) return error;
    memcpy(bindings, next, sizeof(bindings));
    binding_count = count; binding_generation=generation;
    return 0;
}
static const u32 plane_formats[] = {
    DRM_FORMAT_XRGB8888, DRM_FORMAT_ARGB8888, DRM_FORMAT_XBGR8888, DRM_FORMAT_ABGR8888, DRM_FORMAT_RGB565,
    DRM_FORMAT_XRGB2101010, DRM_FORMAT_ARGB2101010, DRM_FORMAT_XBGR2101010, DRM_FORMAT_ABGR2101010,
    DRM_FORMAT_NV12, DRM_FORMAT_NV16, DRM_FORMAT_YUV420, DRM_FORMAT_P010,
};
_Static_assert(ARRAY_SIZE(plane_formats) <= GPUD_DISPLAY_MAX_FORMATS, "plane format list");
static bool format_always_listed(u32 format)
{ return format==DRM_FORMAT_XRGB8888 || format==DRM_FORMAT_ARGB8888 || format==DRM_FORMAT_RGB565; }
static void list_formats(const struct drm_plane *plane, bool hud, struct gpud_display_plane *out)
{
    bool all=piegpu_plane_formats();
    for (unsigned int i=0;i<ARRAY_SIZE(plane_formats);i++) {
        if (hud && plane_formats[i]!=DRM_FORMAT_ARGB8888) continue;
        if (!all && !format_always_listed(plane_formats[i])) continue;
        for (unsigned int f=0;f<plane->format_count;f++) if (plane->format_types[f]==plane_formats[i]) {
            out->formats[out->format_count++]=(struct gpud_display_format){.fourcc=plane_formats[i],.modifier=DRM_FORMAT_MOD_LINEAR};
            break;
        }
    }
}
static void set_colour(struct drm_plane_state *ps, u32 flags)
{
    u32 matrix=flags&GPUD_DISPLAY_STATE_MATRIX_MASK;
    ps->color_encoding=matrix==GPUD_DISPLAY_STATE_MATRIX_BT601?DRM_COLOR_YCBCR_BT601:
        matrix==GPUD_DISPLAY_STATE_MATRIX_BT2020?DRM_COLOR_YCBCR_BT2020:DRM_COLOR_YCBCR_BT709;
    ps->color_range=flags&GPUD_DISPLAY_STATE_RANGE_FULL?DRM_COLOR_YCBCR_FULL_RANGE:DRM_COLOR_YCBCR_LIMITED_RANGE;
}
int gpud_vc4_display_planes(unsigned int first, struct gpud_display_plane *planes, unsigned int *count)
{
    *count = 0;
    if (!device()) return 0;
    int error = bind_planes();
    if (error) return error;
    for (unsigned int i = 0; i < binding_count; i++) for (unsigned int j = 0; j < 3; j++) {
        struct drm_plane *plane = bindings[i].planes[j];
        if (!plane) continue;
        unsigned int index = (*count)++;
        if (index<first || index-first>=GPUD_DISPLAY_MAX_PLANES) continue;
        index-=first;
        planes[index]=(struct gpud_display_plane){.id=plane->base.id,.output_count=1,.type=j+1,
            .flags=GPUD_DISPLAY_PLANE_CAN_SCALE | (plane->alpha_property?GPUD_DISPLAY_PLANE_CAN_ALPHA:0) |
                (j==2?GPUD_DISPLAY_PLANE_RESERVED:0),
            .max_width=device()->mode_config.max_width,.max_height=device()->mode_config.max_height,.zpos=j,
            .min_scale=8192,.max_scale=524288,.min_alpha=plane->alpha_property?0:65535,.max_alpha=65535};
        planes[index].possible_outputs[0]=bindings[i].id;
        list_formats(plane, j==2, &planes[index]);
        snprintf(planes[index].name, sizeof(planes[index].name), "vc4-%s", j == 0 ? "primary" : j == 1 ? "overlay" : "HUD");
    }
    return first>*count?-EINVAL:0;
}

int gpud_vc4_display_hud(unsigned int id, unsigned int index)
{
    if (!display_file || index>1) return -ENODEV;
    for (unsigned int i=0;i<route_count;i++) {
        struct display_route *route=&routes[i];
        if (route->id!=id) continue;
        drm_modeset_lock_all(device());
        if (worker_busy(route) || vc4_prepared_hud(route)) { drm_modeset_unlock_all(device()); return GPUD_HUD_DEFERRED; }
        if (!route->enabled || !route->hud_plane || !route->hud_fbs[index]) { drm_modeset_unlock_all(device()); return -ENOENT; }
        struct drm_atomic_state *state=drm_atomic_state_alloc(device());
        if (!state) { drm_modeset_unlock_all(device()); return -ENOMEM; }
        state->acquire_ctx=device()->mode_config.acquire_ctx;
        struct drm_plane_state *plane=drm_atomic_get_plane_state(state,route->hud_plane);
        int error;
        if (IS_ERR(plane)) error=PTR_ERR(plane);
        else {
            drm_atomic_set_fb_for_plane(plane,route->hud_fbs[index]);
            state->legacy_cursor_update=true;
            hud_route=route; WRITE_ONCE(hud_submission,state);
            error=drm_atomic_nonblocking_commit(state);
            WRITE_ONCE(hud_submission,NULL); hud_route=NULL;
            if (!error) {
                route->hud_sequence=drm_crtc_vblank_count(route->crtc);
                route->hud_time=ktime_get(); route->hud_pending=true;
            }
        }
        drm_atomic_state_put(state);
        drm_modeset_unlock_all(device());
        return error;
    }
    return -ENOENT;
}

struct vc4_prepared {
    struct vc4_prepared *next;
    u64 serial,generation;
    struct drm_atomic_state *state;
    struct drm_framebuffer *hud_fbs[2];
    struct drm_crtc *crtc;
    struct drm_plane *planes[3];
    bool modeset;
};
static struct vc4_prepared *prepared_states;
static bool vc4_prepared_hud(struct display_route *route)
{
    for (struct vc4_prepared *p=prepared_states;p;p=p->next) if (p->crtc==route->crtc) return true;
    return false;
}
static void vc4_release_prepared(struct vc4_prepared *prepared)
{
    if (prepared->state) drm_atomic_state_put(prepared->state);
    prepared->state=NULL;
    for (unsigned int i=0;i<2;i++) if (prepared->hud_fbs[i]) { drm_framebuffer_put(prepared->hud_fbs[i]); prepared->hud_fbs[i]=NULL; }
}
static void vc4_discard_state(void *handle)
{
    struct vc4_prepared *prepared=handle;
    if (!prepared) return;
    struct vc4_prepared **p=&prepared_states;
    while (*p && *p!=prepared) p=&(*p)->next;
    if (*p) *p=prepared->next;
    vc4_release_prepared(prepared); kfree(prepared);
}
static void vc4_drop_prepared(void)
{
    while (prepared_states) {
        struct vc4_prepared *prepared=prepared_states;
        prepared_states=prepared->next; prepared->next=NULL;
        vc4_release_prepared(prepared);
    }
}
static int vc4_prepared_current(struct drm_atomic_state *state)
{
    struct drm_plane *plane; struct drm_plane_state *ps;
    struct drm_crtc *crtc; struct drm_crtc_state *cs;
    struct drm_connector *connector; struct drm_connector_state *conn;
    struct drm_private_obj *object; struct drm_private_state *private;
    int i;
    for_each_old_plane_in_state(state,plane,ps,i) if (plane->state!=ps) return -ESTALE;
    for_each_old_crtc_in_state(state,crtc,cs,i) if (crtc->state!=cs) return -ESTALE;
    for_each_old_connector_in_state(state,connector,conn,i) if (connector->state!=conn) return -ESTALE;
    for_each_old_private_obj_in_state(state,object,private,i) if (object->state!=private) return -ESTALE;
    return 0;
}
static int vc4_check_state(const struct gpud_display_state *request,void **result)
{
    *result=NULL;
    int error=bind_planes(); if (error) return error;
    struct plane_binding *binding=NULL;
    for (unsigned int i=0;i<binding_count;i++) if (bindings[i].id==request->output_id) binding=&bindings[i];
    if (!binding) return -ENOENT;
    struct display_route *route=NULL;
    for (unsigned int i=0;i<route_count;i++) if (routes[i].id==request->output_id) route=&routes[i];
    bool modeset=!route || !route->crtc || !!request->enabled!=route->enabled ||
        memcmp(&route->mode,&request->mode,sizeof(request->mode));
    if (modeset && !(request->flags&GPUD_DISPLAY_ALLOW_MODESET)) return -EINVAL;
    if (route && route->pending && !(request->flags&GPUD_DISPLAY_TEST_ONLY)) return -EBUSY;
    if (!route && route_count==GPUD_DISPLAY_MAX_OUTPUTS) return -ENOSPC;
    if (request->count>GPUD_DISPLAY_MAX_PLANES) return -EINVAL;
    struct gpud_surface info[GPUD_DISPLAY_MAX_PLANES];
    struct gpud_surface_layout layout[GPUD_DISPLAY_MAX_PLANES];
    for (unsigned int i=0;i<request->count;i++) {
        const struct gpud_display_plane_state *p=&request->planes[i];
        struct drm_plane *plane=NULL;
        for (unsigned int j=0;j<2;j++) if (binding->planes[j] && binding->planes[j]->base.id==p->plane_id) plane=binding->planes[j];
        if (!plane || !p->src_w || !p->src_h || !p->dst_w || !p->dst_h || p->dst_w>INT_MAX || p->dst_h>INT_MAX ||
            (s64)p->dst_x+p->dst_w>INT_MAX || (s64)p->dst_y+p->dst_h>INT_MAX ||
            p->output_id!=request->output_id || p->alpha>65535 || (!plane->alpha_property && p->alpha!=65535)) return -EINVAL;
        info[i]=request->surfaces[i];
        if (p->src_x>info[i].width || p->src_w>info[i].width-p->src_x || p->src_y>info[i].height ||
            p->src_h>info[i].height-p->src_y) return -EINVAL;
        error=lkpi_errno_from_bsd(gpud_surface_layout(request->ports[i],&layout[i])); if (error) return error;
    }
    error=open_file(); if (error) return error;
    struct drm_device *dev=device();
    struct vc4_prepared *prepared=kzalloc(sizeof(*prepared),GFP_KERNEL);
    if (!prepared) return -ENOMEM;
    struct drm_atomic_state *state=drm_atomic_state_alloc(dev);
    if (!state) { kfree(prepared); return -ENOMEM; }
    struct drm_framebuffer *fbs[GPUD_DISPLAY_MAX_PLANES]={0};
    const struct gpud_display_hud *hud=request->hud;
    int hud_result=modeset?GPUD_DISPLAY_HUD_NONE:0;
    struct drm_framebuffer *hud_fbs[2]={0};
    struct drm_modeset_acquire_ctx ctx;
    mutex_lock(&dev->mode_config.mutex); drm_modeset_acquire_init(&ctx,0); state->acquire_ctx=&ctx;
retry:
    error=drm_modeset_lock_all_ctx(dev,&ctx); if (error) goto done;
    struct drm_crtc_state *cs=drm_atomic_get_crtc_state(state,binding->crtc);
    if (IS_ERR(cs)) { error=PTR_ERR(cs); goto done; }
    state->allow_modeset=!!(request->flags&GPUD_DISPLAY_ALLOW_MODESET);
    if (modeset) {
        struct drm_connector_list_iter iterator; struct drm_connector *connector=NULL,*candidate;
        drm_connector_list_iter_begin(dev,&iterator);
        drm_for_each_connector_iter(candidate,&iterator) if (candidate->base.id==request->output_id) { connector=candidate; break; }
        if (!connector) error=-ENOENT;
        else {
            struct drm_connector_state *conn=drm_atomic_get_connector_state(state,connector);
            if (IS_ERR(conn)) error=PTR_ERR(conn);
            else error=drm_atomic_set_crtc_for_connector(conn,request->enabled?binding->crtc:NULL);
            struct drm_display_mode *mode=NULL,*m;
            if (request->enabled) list_for_each_entry(m,&connector->modes,head)
                if (m->status==MODE_OK && same_mode(&request->mode,m)) { mode=m; break; }
            if (!error && request->enabled && (!mode || connector->status!=connector_status_connected)) error=-EINVAL;
            if (!error) error=drm_atomic_set_mode_for_crtc(cs,mode);
            if (!error) cs->active=!!request->enabled;
        }
        drm_connector_list_iter_end(&iterator);
        if (error) goto done;
    }
    for (unsigned int role=0;role<(modeset?3U:2U);role++) {
        struct drm_plane *plane=binding->planes[role]; if (!plane) continue;
        struct drm_plane_state *ps=drm_atomic_get_plane_state(state,plane);
        if (IS_ERR(ps)) { error=PTR_ERR(ps); goto done; }
        struct drm_framebuffer *fb=NULL;
        const struct gpud_display_plane_state *p=NULL;
        if (role<2) {
            for (unsigned int i=0;i<request->count;i++) if (request->planes[i].plane_id==plane->base.id) {
                p=&request->planes[i];
                if (!fbs[i]) { error=framebuffer_for_surface(&info[i],&layout[i],false,&fbs[i]); if (error) goto done; }
                fb=fbs[i];
            }
        } else if (request->enabled && hud && hud->front<2) {
            unsigned int w=hud->width,h=hud->height;
            for (unsigned int j=0;j<2;j++) if (!hud_fbs[j]) {
                struct gpud_surface surface; struct gpud_surface_layout planes;
                error=lkpi_errno_from_bsd(gpud_surface_layout(hud->ports[j],&planes)); if (error) goto done;
                error=lkpi_errno_from_bsd(gpud_surface_pin(hud->ports[j],&surface)); if (error) goto done;
                error=framebuffer_for_surface(&surface,&planes,true,&hud_fbs[j]); if (error) goto done;
            }
            if (!hud_pair_swappable(hud_fbs)) {
                pr_warn("vc4: HUD output=%u buffers 0x%llx and 0x%llx differ in the upper address word; no HUD on this output\n",
                    request->output_id,(unsigned long long)hud_address(hud_fbs[0]),(unsigned long long)hud_address(hud_fbs[1]));
                for (unsigned int j=0;j<2;j++) { drm_framebuffer_put(hud_fbs[j]); hud_fbs[j]=NULL; }
            } else {
                fb=hud_fbs[hud->front];
                ps->src_x=ps->src_y=0; ps->src_w=w<<16; ps->src_h=h<<16;
                ps->crtc_x=request->mode.hdisplay-w; ps->crtc_y=0; ps->crtc_w=w; ps->crtc_h=h; ps->alpha=65535;
                hud_result=GPUD_DISPLAY_HUD_SHOWN;
            }
        }
        drm_atomic_set_fb_for_plane(ps,fb);
        error=drm_atomic_set_crtc_for_plane(ps,fb?binding->crtc:NULL); if (error) goto done;
        if (p) {
            ps->src_x=p->src_x<<16; ps->src_y=p->src_y<<16; ps->src_w=p->src_w<<16; ps->src_h=p->src_h<<16;
            ps->crtc_x=p->dst_x; ps->crtc_y=p->dst_y; ps->crtc_w=p->dst_w; ps->crtc_h=p->dst_h; ps->alpha=p->alpha;
            set_colour(ps,p->flags);
        }
        if (binding->mutable_zpos[role]) ps->zpos=role;
    }
    error=drm_atomic_check_only(state);
done:
    if (error==-EDEADLK) { drm_atomic_state_clear(state); error=drm_modeset_backoff(&ctx); if (!error) goto retry; }
    state->acquire_ctx=NULL;
    if (!error) {
        prepared->serial=__atomic_load_n(&native_serial,__ATOMIC_ACQUIRE); prepared->generation=generation;
        prepared->state=state;
        prepared->crtc=binding->crtc; prepared->modeset=modeset;
        memcpy(prepared->planes,binding->planes,sizeof(prepared->planes));
        for (unsigned int i=0;i<2;i++) { prepared->hud_fbs[i]=hud_fbs[i]; hud_fbs[i]=NULL; }
        if (!(request->flags&GPUD_DISPLAY_TEST_ONLY)) { prepared->next=prepared_states; prepared_states=prepared; }
        *result=prepared;
    } else { drm_atomic_state_put(state); kfree(prepared); }
    drm_modeset_drop_locks(&ctx); drm_modeset_acquire_fini(&ctx); mutex_unlock(&dev->mode_config.mutex);
    for (unsigned int i=0;i<request->count;i++) if (fbs[i]) drm_framebuffer_put(fbs[i]);
    for (unsigned int i=0;i<2;i++) if (hud_fbs[i]) drm_framebuffer_put(hud_fbs[i]);
    return error?error:hud_result;
}
static int vc4_commit_state(const struct gpud_display_state *request,void *handle)
{
    struct vc4_prepared *prepared=handle;
    if (!prepared || !prepared->state) return -EINVAL;
    struct drm_device *dev=device();
    struct drm_atomic_state *state=prepared->state;
    struct drm_modeset_acquire_ctx ctx;
    struct display_route *route=NULL;
    struct drm_pending_vblank_event *event=NULL;
    int error;
    mutex_lock(&dev->mode_config.mutex); drm_modeset_acquire_init(&ctx,0); state->acquire_ctx=&ctx;
retry:
    error=drm_modeset_lock_all_ctx(dev,&ctx);
    if (error==-EDEADLK) { error=drm_modeset_backoff(&ctx); if (!error) goto retry; }
    if (error) goto done;
    if (prepared->generation!=generation || atomic_read(&hotplug)) { error=-ESTALE; goto done; }
    if (prepared->serial!=__atomic_load_n(&native_serial,__ATOMIC_ACQUIRE) || vc4_prepared_current(state)) { error=-EAGAIN; goto done; }
    for (unsigned int i=0;i<route_count;i++) if (routes[i].id==request->output_id) route=&routes[i];
    if (route && route->pending) { error=-EBUSY; goto done; }
    if (!route && route_count==GPUD_DISPLAY_MAX_OUTPUTS) { error=-ENOSPC; goto done; }
    struct drm_crtc_state *cs=drm_atomic_get_new_crtc_state(state,prepared->crtc);
    if (!cs) { error=-EINVAL; goto done; }
    event=kzalloc(sizeof(*event),GFP_KERNEL); if (!event) { error=-ENOMEM; goto done; }
    event->event.base.type=DRM_EVENT_FLIP_COMPLETE; event->event.base.length=sizeof(event->event.vbl);
    event->pipe=drm_crtc_index(prepared->crtc);
    event->event.vbl.user_data=request->output_id; event->event.vbl.crtc_id=prepared->crtc->base.id;
    error=drm_event_reserve_init(dev,display_file->private_data,&event->base,&event->event.base);
    if (error) { kfree(event); event=NULL; goto done; }
    cs->event=event;
    error=dev->mode_config.funcs->atomic_commit(dev,state,true);
    if (error) { cs->event=NULL; drm_event_cancel_free(dev,&event->base); goto done; }
    if (!route) route=&routes[route_count++];
    route->id=request->output_id; route->crtc=prepared->crtc; route->mode=request->mode;
    route->primary_plane=prepared->planes[0]; route->overlay_plane=prepared->planes[1]; route->hud_plane=prepared->planes[2];
    route->enabled=!!request->enabled;
    if (prepared->modeset) {
        for (unsigned int j=0;j<2;j++) {
            if (route->hud_fbs[j]) drm_framebuffer_put(route->hud_fbs[j]);
            route->hud_fbs[j]=prepared->hud_fbs[j]; prepared->hud_fbs[j]=NULL;
        }
    }
    route->pending=true; route->cookie=request->cookie; route->primary=request->count!=0;
    route->direct=false;
    for (unsigned int i=0;i<request->count;i++)
        if (prepared->planes[0] && request->planes[i].plane_id==prepared->planes[0]->base.id)
            route->direct=!!(request->planes[i].flags&GPUD_DISPLAY_STATE_DIRECT);
done:
    state->acquire_ctx=NULL;
    drm_modeset_drop_locks(&ctx); drm_modeset_acquire_fini(&ctx); mutex_unlock(&dev->mode_config.mutex);
    return error;
}
static int vc4_vblank(unsigned int id,unsigned long long *sequence,unsigned long long *timestamp,unsigned long long *refresh)
{
    for (unsigned int i=0;i<route_count;i++) if (routes[i].id==id && routes[i].crtc) {
        bool refresh_count=!routes[i].vblank && routes[i].crtc->state && routes[i].crtc->state->active &&
            !drm_crtc_vblank_get(routes[i].crtc);
        ktime_t time; *sequence=drm_crtc_vblank_count_and_time(routes[i].crtc,&time); *timestamp=time;
        if (refresh_count) drm_crtc_vblank_put(routes[i].crtc);
        *refresh=route_refresh_ns(&routes[i]); return 0;
    }
    return -ENOENT;
}
static int vc4_vblank_arm(unsigned int id,unsigned long long target,unsigned int source)
{
    if (source>=3) return -EINVAL;
    for (unsigned int i=0;i<route_count;i++) if (routes[i].id==id && routes[i].crtc) {
        vblank_targets[i][source]=target;
        hold_vblank(i,route_due(i)!=0);
        if (target && routes[i].vblank && drm_crtc_vblank_count(routes[i].crtc)>=target)
            gpud_loop_wake(GPUD_LOOP_DISPLAY,GPUD_WAKE_DISPLAY);
        return 0;
    }
    return -ENOENT;
}
static int vc4_acquire(unsigned int flags)
{
    int error = gpud_console_pause();
    if (error && (flags & GPUD_DISPLAY_ACQUIRE_UNRECOVERED)) gpud_console_quiesce();
    else if (error) return error;
    return 0;
}
static void vc4_owned(void) { gpud_console_display_owned(); gpud_console_set_shown(0); }
const struct gpud_display_ops gpud_vc4_display_ops = {
    .name = "vc4", .generation=gpud_vc4_display_generation, .vblank=vc4_vblank, .vblank_arm=vc4_vblank_arm, .outputs = gpud_vc4_display_outputs, .planes = gpud_vc4_display_planes,
    .check = vc4_check_state, .discard = vc4_discard_state, .commit = vc4_commit_state, .hud_swap = gpud_vc4_display_hud,
    .poll = gpud_vc4_display_poll, .close = gpud_vc4_display_close,
    .acquire = vc4_acquire, .owned = vc4_owned
};
