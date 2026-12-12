/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include <linux/slab.h>
#include <linux/mutex.h>
#include <drm/drm_client.h>
#include <drm/drm_connector.h>
#include <drm/drm_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem.h>
#include <drm/drm_gem_dma_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_modeset_helper.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_atomic.h>
#include <drm/drm_modeset_lock.h>
#include <drm/drm_modes.h>
#include <drm/clients/drm_client_setup.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <lkpi/darwin.h>
#include "gpud.h"
#include "gpud_console_budget.h"
#include "gpud_trace.h"
#include "gpud_display_backend.h"
#include <pie/gpud_display.h>

struct process_console {
    struct drm_client_dev client;
    struct mutex lock;
    struct drm_framebuffer *fb;
    struct gpud_framebuffer canvas;
    unsigned long long canvas_bus;
    unsigned int width, height, outputs;
    int status;
    u64 short_since, probe_ns, copy_ns, commit_ns;
    unsigned int limit, probes;
    struct work_struct work;
    bool shown, stopping, paused, waited, pending;
};
static struct process_console *console;
static bool console_deferring;
static unsigned long long console_short_count;
static DEFINE_MUTEX(kept_lock);
static struct { unsigned int connector; struct gpud_display_mode mode; } kept_modes[GPUD_DISPLAY_MAX_OUTPUTS];
static unsigned int kept_count;
static void console_gem_free(struct drm_gem_object *object)
{
    drm_gem_object_release(object);
    kfree(to_drm_gem_dma_obj(object));
}
static const struct drm_gem_object_funcs console_gem_funcs = { .free = console_gem_free };
static const struct drm_framebuffer_funcs console_fb_funcs = {
    .destroy = drm_gem_fb_destroy,
    .create_handle = drm_gem_fb_create_handle,
};
static struct drm_framebuffer *console_wrap(struct process_console *c, const struct gpud_framebuffer *memory, unsigned long long bus)
{
    struct drm_gem_dma_object *object = kzalloc(sizeof(*object), GFP_KERNEL);
    struct drm_framebuffer *fb = kzalloc(sizeof(*fb), GFP_KERNEL);
    if (!object || !fb) { kfree(object); kfree(fb); return ERR_PTR(-ENOMEM); }
    drm_gem_private_object_init(c->client.dev, &object->base, memory->length);
    object->base.funcs = &console_gem_funcs;
    object->vaddr = memory->pixels;
    object->dma_addr = bus;
    struct drm_mode_fb_cmd2 command = { .width = memory->width, .height = memory->height,
        .pixel_format = DRM_FORMAT_XRGB8888, .pitches = {memory->stride} };
    drm_helper_mode_fill_fb_struct(c->client.dev, fb, drm_format_info(DRM_FORMAT_XRGB8888), &command);
    fb->obj[0] = &object->base;
    int error = drm_framebuffer_init(c->client.dev, fb, &console_fb_funcs);
    if (error) { drm_gem_object_put(&object->base); kfree(fb); return ERR_PTR(error); }
    c->canvas = *memory;
    c->canvas_bus = bus;
    return fb;
}
static struct drm_framebuffer *console_framebuffer(struct process_console *c, unsigned int width, unsigned int height)
{
    struct gpud_framebuffer memory;
    unsigned long long bus;
    int error = lkpi_errno_from_bsd(gpud_console_canvas(width, height, 0, &memory, &bus));
    if (error) return ERR_PTR(error == -EBUSY || error == -ENOMEM ? error : -EIO);
    return console_wrap(c, &memory, bus);
}
static int console_wait(struct process_console *c)
{
    struct drm_mode_set *modeset;
    int error = 0;
    mutex_lock(&c->client.modeset_mutex);
    drm_client_for_each_modeset(modeset, &c->client) {
        if (!modeset->mode) continue;
        drm_modeset_lock_all(c->client.dev);
        struct drm_crtc_commit *commit = modeset->crtc->state->commit;
        if (commit) drm_crtc_commit_get(commit);
        drm_modeset_unlock_all(c->client.dev);
        int result = commit ? drm_crtc_commit_wait(commit) : -EIO;
        if (commit) drm_crtc_commit_put(commit);
        if (result) {
            pr_err("console: retired commit CRTC=%u result=%d expected=0\n", modeset->crtc->base.id, result);
            error = result;
        }
    }
    mutex_unlock(&c->client.modeset_mutex);
    if (!error) gpud_vc4_finish_takeover(c->client.dev);
    return error;
}
static void console_set_framebuffer(struct process_console *c, struct drm_framebuffer *fb)
{
    struct drm_mode_set *modeset;
    mutex_lock(&c->client.modeset_mutex);
    drm_client_for_each_modeset(modeset, &c->client) modeset->fb = modeset->mode ? fb : NULL;
    mutex_unlock(&c->client.modeset_mutex);
}
static int console_copy(struct drm_client_buffer *to, struct drm_framebuffer *from)
{
    struct iosys_map map;
    int error = drm_client_buffer_vmap(to, &map);
    if (error) return error;
    void *pixels = to_drm_gem_dma_obj(from->obj[0])->vaddr;
    unsigned int width = to->fb->width, height = to->fb->height;
    u32 *columns = kmalloc_array(width, sizeof(*columns), GFP_KERNEL);
    u32 *row = kmalloc_array(from->width, sizeof(*row), GFP_KERNEL);
    if (columns && row) {
        for (unsigned int x = 0; x < width; x++) columns[x] = (u32)((u64)x * from->width / width);
        u64 cached = ~0ULL;
        for (unsigned int y = 0; y < height; y++) {
            u32 *destination = (void *)((u8 *)map.vaddr + (size_t)y * to->pitch);
            u64 line = (u64)y * from->height / height;
            if (line != cached) {
                memcpy(row, (u8 *)pixels + (size_t)line * from->pitches[0], (size_t)from->width * sizeof(*row));
                cached = line;
            }
            if (width == from->width) memcpy(destination, row, (size_t)width * sizeof(*row));
            else for (unsigned int x = 0; x < width; x++) destination[x] = row[columns[x]];
        }
    } else {
        for (unsigned int y = 0; y < height; y++) {
            u32 *destination = (void *)((u8 *)map.vaddr + (size_t)y * to->pitch);
            const u32 *source = (void *)((u8 *)pixels + (size_t)((u64)y * from->height / height) * from->pitches[0]);
            for (unsigned int x = 0; x < width; x++)
                destination[x] = source[(u64)x * from->width / width];
        }
    }
    kfree(columns);
    kfree(row);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    drm_client_buffer_vunmap(to);
    return 0;
}
static int console_commit(struct process_console *c, unsigned int width, unsigned int height)
{
    struct drm_client_dev *client = &c->client;
    struct drm_client_buffer **temporary = NULL;
    unsigned int count = 0;
    int error = 0;
    c->shown = false;
    if (!c->fb) {
        struct drm_framebuffer *fb = console_framebuffer(c, width, height);
        if (IS_ERR(fb) && PTR_ERR(fb) == -EBUSY) {
            struct gpud_framebuffer live;
            unsigned long long bus;
            pr_info("console: selected canvas %ux%u needs the previous live console to retire first\n", width, height);
            error = gpud_console_canvas(0, 0, GPUD_CONSOLE_LIVE, &live, &bus);
            if (error) { error = -EIO; goto fail; }
            fb = console_wrap(c, &live, bus);
            if (IS_ERR(fb)) { error = PTR_ERR(fb); goto fail; }
            c->fb = fb;
            c->width = live.width;
            c->height = live.height;
            return -EAGAIN;
        }
        if (IS_ERR(fb)) { error = PTR_ERR(fb); goto fail; }
        c->fb = fb;
        c->width = width;
        c->height = height;
    }
    bool replace = c->width != width || c->height != height;
    if (replace) {
        temporary = kcalloc(client->dev->mode_config.num_crtc, sizeof(*temporary), GFP_KERNEL);
        if (!temporary) return -ENOMEM;
        struct drm_mode_set *modeset;
        mutex_lock(&client->modeset_mutex);
        drm_client_for_each_modeset(modeset, client) {
            if (!modeset->mode) { modeset->fb = NULL; continue; }
            struct drm_client_buffer *buffer = drm_client_framebuffer_create(client,
                modeset->mode->hdisplay, modeset->mode->vdisplay, DRM_FORMAT_XRGB8888);
            if (IS_ERR(buffer)) { error = PTR_ERR(buffer); break; }
            temporary[count++] = buffer;
            u64 copy_began = lkpi_darwin_uptime_ns();
            gpud_phase("console.copy.begin", buffer->fb->width, buffer->fb->height);
            error = console_copy(buffer, c->fb);
            gpud_phase("console.copy.end", buffer->fb->base.id, error);
            c->copy_ns += lkpi_darwin_uptime_ns() - copy_began;
            if (error) break;
            modeset->fb = buffer->fb;
            pr_info("console: temporary CRTC=%u fb=%u %ux%u bytes=%zu copied_from=%ux%u\n",
                modeset->crtc->base.id, buffer->fb->base.id, buffer->fb->width, buffer->fb->height,
                buffer->gem->size, c->width, c->height);
        }
        mutex_unlock(&client->modeset_mutex);
        if (error) goto fail;
        error = drm_client_modeset_commit(client);
        if (!error) error = console_wait(c);
        if (error) goto fail;
        pr_info("console: temporary scan-out retired outputs=%u before canvas %ux%u -> %ux%u\n",
            count, c->width, c->height, width, height);
        gpud_console_set_shown(0);
        drm_framebuffer_put(c->fb);
        c->fb = NULL;
        c->width = c->height = 0;
    }
    if (!c->fb || replace) {
        struct drm_framebuffer *fb = console_framebuffer(c, width, height);
        if (IS_ERR(fb)) { error = PTR_ERR(fb); goto fail; }
        if (c->fb) drm_framebuffer_put(c->fb);
        c->fb = fb;
        c->width = width;
        c->height = height;
    }
    console_set_framebuffer(c, c->fb);
    error = drm_client_modeset_commit(client);
    if (!error) error = console_wait(c);
    if (!error) error = lkpi_errno_from_bsd(gpud_console_set_shown(1));
    if (error) goto fail;
    c->shown = true;
    c->waited = false;
    goto finish;
fail:
    pr_err("console: canvas %ux%u result=%d expected=0 temporary_outputs=%u\n", width, height, error, count);
    if (temporary) {
        gpud_console_set_shown(0);
        drm_atomic_helper_shutdown(client->dev);
        console_set_framebuffer(c, c->fb);
    }
finish:
    for (unsigned int i = 0; i < count; i++) drm_client_framebuffer_delete(temporary[i]);
    kfree(temporary);
    return error;
}
static void console_keep_modes(struct drm_client_dev *client)
{
    struct drm_mode_set *modeset;
    unsigned int count = 0;
    mutex_lock(&kept_lock);
    drm_client_for_each_modeset(modeset, client) {
        if (!modeset->mode) continue;
        for (unsigned int i = 0; i < modeset->num_connectors && count < ARRAY_SIZE(kept_modes); i++) {
            kept_modes[count].connector = modeset->connectors[i]->base.id;
            drm_mode_convert_to_umode((struct drm_mode_modeinfo *)&kept_modes[count].mode, modeset->mode);
            count++;
        }
    }
    kept_count = count;
    mutex_unlock(&kept_lock);
}
int gpud_console_kept_mode(unsigned int connector, struct gpud_display_mode *mode)
{
    int error = -ENOENT;
    mutex_lock(&kept_lock);
    for (unsigned int i = 0; i < kept_count; i++)
        if (kept_modes[i].connector == connector) {
            *mode = kept_modes[i].mode;
            error = 0;
            break;
        }
    mutex_unlock(&kept_lock);
    return error;
}
static u64 console_bytes(unsigned int width, unsigned int height)
{
    return ALIGN(ALIGN((u64)width * 4, 64) * height, 16384);
}
static int console_probe(struct process_console *c, bool reuse)
{
    static const struct { unsigned int width, height; } limits[] = {
        {0, 0}, {3840, 2160}, {2560, 1440}, {1920, 1080},
        {1280, 720}, {1024, 768}, {800, 600}, {640, 480},
    };
    struct drm_client_dev *client = &c->client;
    if (c->limit >= ARRAY_SIZE(limits)) reuse = false;
    for (unsigned int limit = reuse ? c->limit : 0; limit < ARRAY_SIZE(limits); limit++) {
        if (!reuse) {
            u64 probe_began = lkpi_darwin_uptime_ns();
            gpud_phase("console.probe.begin", limits[limit].width, limits[limit].height);
            int error = drm_client_modeset_probe(client, limits[limit].width, limits[limit].height);
            gpud_phase("console.probe.end", limit, error);
            c->probe_ns += lkpi_darwin_uptime_ns() - probe_began;
            c->probes++;
            if (error) return error;
        }
        reuse = false;
        c->limit = limit;
        struct drm_mode_set *modeset;
        unsigned int width = 0, height = 0, outputs = 0;
        u64 output_bytes = 0;
        mutex_lock(&client->modeset_mutex);
        drm_client_for_each_modeset(modeset, client) {
            if (!modeset->mode) continue;
            width = max_t(unsigned int, width, modeset->mode->hdisplay);
            height = max_t(unsigned int, height, modeset->mode->vdisplay);
            output_bytes += console_bytes(modeset->mode->hdisplay, modeset->mode->vdisplay);
            outputs++;
        }
        console_keep_modes(client);
        mutex_unlock(&client->modeset_mutex);
        if (!outputs) return limit ? -ENOSPC : 0;
        u64 canvas = console_bytes(width, height);
        u64 required = canvas + 2 * output_bytes, needed = canvas;
        if (c->fb && (c->width != width || c->height != height)) {
            needed = c->fb->obj[0]->size + output_bytes + canvas;
            required = max_t(u64, required, needed);
        }
        struct gpud_display_memory memory;
        u64 available, capacity, began = lkpi_darwin_uptime_ns();
        int decision;
        for (;;) {
            gpud_display_memory(&memory);
            available = capacity = memory.client_limit;
            if (memory.pool_capacity) capacity = min(capacity, memory.pool_capacity);
            if (memory.pool_stats)
                available = min(available, memory.pool_free + memory.console_bytes);
            else if (memory.pool_capacity)
                available = min(available, memory.pool_capacity);
            u64 waited = lkpi_darwin_uptime_ns() - began;
            decision = gpud_console_budget(required, needed, available, capacity, memory.retained_count,
                !c->waited && waited < GPUD_CONSOLE_RETAINED_WAIT_NS);
            if (decision != GPUD_CONSOLE_WAIT) break;
            if (!waited)
                pr_info("console: waiting up to %llu ms for retained display memory %ux%u required_bytes=%llu available_bytes=%llu retained_count=%llu retained_bytes=%llu\n",
                    GPUD_CONSOLE_RETAINED_WAIT_NS / 1000000, width, height, required, available,
                    memory.retained_count, memory.retained_bytes);
            msleep(GPUD_CONSOLE_RETAINED_POLL_MS);
        }
        u64 waited = lkpi_darwin_uptime_ns() - began;
        c->waited = true;
        if (waited >= GPUD_CONSOLE_RETAINED_POLL_MS * 1000000ULL) {
            pr_info("console: retained display memory wait elapsed_ms=%llu available_bytes=%llu retained_count=%llu retained_bytes=%llu fits=%d\n",
                waited / 1000000, available, memory.retained_count, memory.retained_bytes, decision == GPUD_CONSOLE_FITS);
        }
        if (!c->short_since || decision != GPUD_CONSOLE_SHORT)
            pr_info("console: memory budget %ux%u outputs=%u console_bytes=%llu two_scanout_bytes=%llu required_bytes=%llu available_bytes=%llu pool_capacity_bytes=%llu pool_stats=%u largest_free_bytes=%llu retained_stats=%u retained_count=%llu retained_bytes=%llu\n",
                width, height, outputs, canvas, 2 * output_bytes, required, available,
                memory.pool_capacity, memory.pool_stats, memory.largest_free,
                memory.retained_stats, memory.retained_count, memory.retained_bytes);
        if (decision != GPUD_CONSOLE_SHORT && c->short_since) {
            pr_info("console: display memory for %ux%u available after %llu ms\n", width, height,
                (lkpi_darwin_uptime_ns() - c->short_since) / 1000000);
            c->short_since = 0;
        }
        if (decision == GPUD_CONSOLE_FITS) return 0;
        if (decision == GPUD_CONSOLE_CANVAS_ONLY) {
            pr_warn("console: keeping %ux%u without the client scan-out reserve required_bytes=%llu canvas_bytes=%llu available_bytes=%llu\n",
                width, height, required, needed, available);
            return 0;
        }
        if (decision == GPUD_CONSOLE_SHORT) {
            __atomic_add_fetch(&console_short_count, 1, __ATOMIC_RELAXED);
            if (!c->short_since) {
                c->short_since = max_t(u64, lkpi_darwin_uptime_ns(), 1);
                pr_warn("console: display memory short for %ux%u canvas_bytes=%llu available_bytes=%llu retained_count=%llu retained_bytes=%llu; keeping the current mode, console unavailable until memory is released, display still offered to an owner\n",
                    width, height, needed, available, memory.retained_count, memory.retained_bytes);
            }
            return -ENOSPC;
        }
        pr_warn("console: %ux%u needs required_bytes=%llu above the display memory capacity_bytes=%llu; selecting modes within a smaller size limit\n",
            width, height, required, capacity);
        while (limit + 1 < ARRAY_SIZE(limits) && limits[limit + 1].width >= width && limits[limit + 1].height >= height)
            limit++;
    }
    return -ENOSPC;
}
static int console_configure(struct process_console *c, bool reuse)
{
    struct drm_client_dev *client = &c->client;
    struct drm_mode_set *modeset;
    c->shown = false;
    if (READ_ONCE(client->dev->master)) return -EBUSY;
    int error;
retry:
    error = console_probe(c, reuse);
    if (error) return error;
    unsigned int width = 0, height = 0, outputs = 0;
    mutex_lock(&client->modeset_mutex);
    drm_client_for_each_modeset(modeset, client) {
        if (!modeset->mode) continue;
        width = max_t(unsigned int, width, modeset->mode->hdisplay);
        height = max_t(unsigned int, height, modeset->mode->vdisplay);
        outputs++;
        pr_info("console: CRTC=%u mode=%s %ux%u@%u connectors=%u\n", modeset->crtc->base.id,
            modeset->mode->name, modeset->mode->hdisplay, modeset->mode->vdisplay,
            drm_mode_vrefresh(modeset->mode), modeset->num_connectors);
        for (unsigned int i = 0; i < modeset->num_connectors; i++)
            pr_info("console: output=%s connector=%u CRTC=%u %ux%u@%u preferred=%u probe_order=%u\n", modeset->connectors[i]->name,
                modeset->connectors[i]->base.id, modeset->crtc->base.id, modeset->mode->hdisplay,
                modeset->mode->vdisplay, drm_mode_vrefresh(modeset->mode),
                !!(modeset->mode->type & DRM_MODE_TYPE_PREFERRED), modeset->mode->gpud_probe_order);
    }
    mutex_unlock(&client->modeset_mutex);
    c->outputs = outputs;
    if (!outputs) {
        gpud_console_set_shown(0);
        drm_atomic_helper_shutdown(client->dev);
        gpud_vc4_finish_takeover(client->dev);
        pr_info("console: no connected outputs; ConsoleShown not applicable\n");
        return 0;
    }
    u64 commit_began = lkpi_darwin_uptime_ns();
    gpud_phase("console.commit.begin", width, height);
    error = console_commit(c, width, height);
    gpud_phase("console.commit.end", outputs, error);
    c->commit_ns += lkpi_darwin_uptime_ns() - commit_began;
    if (error == -EAGAIN) { reuse = true; goto retry; }
    return error;
}
static int console_setup(struct process_console *c, bool reuse)
{
    u64 began = lkpi_darwin_uptime_ns();
    c->probe_ns = c->copy_ns = c->commit_ns = 0;
    c->probes = 0;
    gpud_phase("console.setup.begin", 0, 0);
    int error = console_configure(c, reuse);
    gpud_phase("console.setup.end", c->outputs, error);
    if (error != -EBUSY && (!c->short_since || error != -ENOSPC))
        pr_info("console: setup %ux%u result=%d elapsed_ms=%llu probes=%u probe_ms=%llu commit_ms=%llu copy_ms=%llu\n",
            c->width, c->height, error, (lkpi_darwin_uptime_ns() - began) / 1000000, c->probes,
            c->probe_ns / 1000000, c->commit_ns / 1000000, c->copy_ns / 1000000);
    return error;
}
static int console_run(struct process_console *c)
{
    WRITE_ONCE(c->pending, false);
    if (c->stopping || c->paused || gpud_should_stop()) return 0;
    int error = c->status == -ETIMEDOUT ? c->status : console_setup(c, false);
    if (error != -EBUSY) WRITE_ONCE(c->status, error);
    if (error && error != -EBUSY && !gpud_console_memory_short(error)) pr_err("console: setup result=%d expected=0\n", error);
    return error;
}
static int console_event(struct drm_client_dev *client)
{
    struct process_console *c = container_of(client, struct process_console, client);
    if (READ_ONCE(c->pending) && READ_ONCE(console_deferring)) return 0;
    mutex_lock(&c->lock);
    int error = console_run(c);
    mutex_unlock(&c->lock);
    return error;
}
static void console_deferred(struct work_struct *work)
{
    struct process_console *c = container_of(work, struct process_console, work);
    mutex_lock(&c->lock);
    if (c->pending) console_run(c);
    mutex_unlock(&c->lock);
}
static void console_unregister(struct drm_client_dev *client)
{
    struct process_console *c = container_of(client, struct process_console, client);
    c->stopping = true;
    cancel_work_sync(&c->work);
    if (c->fb) drm_framebuffer_put(c->fb);
    gpud_console_full_canvas_set(NULL);
    console = NULL;
    mutex_lock(&kept_lock);
    kept_count = 0;
    mutex_unlock(&kept_lock);
    drm_client_release(client);
    kfree(c);
}
static int console_hotplug(struct drm_client_dev *client)
{
    gpud_display_hotplug();
    return console_event(client);
}
static const struct drm_client_funcs console_funcs = {
    .owner = THIS_MODULE, .hotplug = console_hotplug, .restore = console_event, .unregister = console_unregister,
};
void drm_client_setup_with_fourcc(struct drm_device *dev, u32 fourcc)
{
    (void)fourcc;
    if (strcmp(dev->driver->name, "vc4")) return;
    struct process_console *c = kzalloc(sizeof(*c), GFP_KERNEL);
    if (!c) return;
    mutex_init(&c->lock);
    INIT_WORK(&c->work, console_deferred);
    c->pending = READ_ONCE(console_deferring);
    int error = drm_client_init(dev, &c->client, "pie-console", &console_funcs);
    if (error) { pr_err("console: client init result=%d expected=0\n", error); kfree(c); return; }
    console = c;
    gpud_console_full_canvas_set(&c->client);
    drm_client_register(&c->client);
}
void drm_client_setup(struct drm_device *dev, const struct drm_format_info *format)
{
    drm_client_setup_with_fourcc(dev, format ? format->format : DRM_FORMAT_XRGB8888);
}
int gpud_console_restore(void)
{
    if (!console) return -ENODEV;
    mutex_lock(&console->lock);
    console->paused = false;
    mutex_unlock(&console->lock);
    return console_event(&console->client);
}
int gpud_console_status(unsigned int *outputs)
{
    if (!console) { *outputs = 0; return -ENODEV; }
    mutex_lock(&console->lock);
    *outputs = console->outputs;
    int error = console->status;
    if (console->outputs && !console->shown && !error) error = -EIO;
    mutex_unlock(&console->lock);
    return error;
}
void gpud_console_defer(int defer)
{
    WRITE_ONCE(console_deferring, defer != 0);
    if (!defer && console && READ_ONCE(console->pending)) queue_work(system_unbound_wq, &console->work);
}
int gpud_console_pending(void)
{
    return console && READ_ONCE(console->pending);
}
int gpud_console_check(unsigned int *outputs)
{
    *outputs = 0;
    if (!console) return -ENODEV;
    if (READ_ONCE(console->pending) || !mutex_trylock(&console->lock)) return GPUD_CONSOLE_SETUP_PENDING;
    if (gpud_console_memory_short(console->status) && !console->paused && !console->stopping && !gpud_should_stop()) {
        int error = console_setup(console, console->short_since != 0);
        if (error != -EBUSY) WRITE_ONCE(console->status, error);
    }
    *outputs = console->outputs;
    int error = console->status;
    if (console->outputs && !console->shown && !error) error = -EIO;
    mutex_unlock(&console->lock);
    return error;
}
int gpud_console_waiting(void)
{
    return console && gpud_console_memory_short(READ_ONCE(console->status));
}
unsigned long long gpud_console_short_count(void)
{
    return __atomic_load_n(&console_short_count, __ATOMIC_RELAXED);
}
static void console_blank(struct process_console *c)
{
    c->shown = false;
    gpud_console_set_shown(0);
    drm_atomic_helper_shutdown(c->client.dev);
}

void gpud_console_quiesce(void)
{
    if (!console) return;
    mutex_lock(&console->lock);
    WRITE_ONCE(console->pending, false);
    console->paused = true;
    console->shown = false;
    gpud_console_set_shown(0);
    drm_atomic_helper_shutdown(console->client.dev);
    mutex_unlock(&console->lock);
}

int gpud_console_freeze(unsigned int *outputs)
{
    if (!console) { *outputs = 0; return -ENODEV; }
    mutex_lock(&console->lock);
    WRITE_ONCE(console->pending, false);
    console->stopping = true;
    *outputs = console->outputs;
    int error = console->status;
    if (console->outputs && !console->shown && !error) error = -EIO;
    mutex_unlock(&console->lock);
    return error;
}

int gpud_console_current(struct gpud_framebuffer *fb, unsigned long long *bus)
{
    if (!console) return -ENODEV;
    mutex_lock(&console->lock);
    int error = console->fb ? 0 : -ENODEV;
    if (!error) {
        *fb = console->canvas;
        *bus = console->canvas_bus;
    }
    mutex_unlock(&console->lock);
    return error;
}
int gpud_console_test_reuse(void)
{
    if (!console) return -ENODEV;
    struct process_console *c = console;
    mutex_lock(&c->lock);
    int error = 0;
    if (!c->outputs) {
        pr_info("console: same canvas reuse test not applicable with zero outputs\n");
        goto finish;
    }
    struct gpud_framebuffer before = c->canvas, after = {0};
    unsigned long long before_bus = c->canvas_bus, after_bus = 0;
    error = c->fb ? lkpi_errno_from_bsd(gpud_console_canvas(c->width, c->height, 0, &after, &after_bus)) : -ENODEV;
    bool same = !error && before.pixels == after.pixels && before.address == after.address &&
        before.length == after.length && before.stride == after.stride && before_bus == after_bus;
    pr_info("console: live canvas reuse result=%d expected=0 mapping=%p expected=%p address=%#llx expected=%#llx bytes=%llu expected=%llu stride=%u expected=%u bus=%#llx expected=%#llx\n",
        error, after.pixels, before.pixels, after.address, before.address, after.length, before.length,
        after.stride, before.stride, after_bus, before_bus);
    if (!same) error = error ? error : -EIO;
    if (!error) error = lkpi_errno_from_bsd(gpud_console_set_shown(1));
    c->status = error;
finish:
    mutex_unlock(&c->lock);
    return error;
}
int gpud_console_test_resize(void)
{
    if (!console) return -ENODEV;
    struct process_console *c = console;
    mutex_lock(&c->lock);
    int error = 0;
    if (!c->outputs) {
        pr_info("console: temporary canvas migration test not applicable with zero outputs\n");
        goto finish;
    }
    unsigned int width = c->width, height = c->height;
    unsigned int alternate = width > 128 ? width - 64 : width + 64;
    unsigned int alternate_height = height > 64 ? height - 32 : height + 32;
    struct gpud_display_memory before, after;
    gpud_display_memory(&before);
    error = console_commit(c, alternate, alternate_height);
    if (!error) {
        drm_framebuffer_put(c->fb);
        c->fb = NULL;
        c->width = c->height = 0;
        error = console_setup(c, false);
    }
    gpud_display_memory(&after);
    bool released = before.buffer_bytes == after.buffer_bytes;
    bool restored = c->width == width && c->height == height;
    pr_info("console: temporary migration and fresh live acquisition %ux%u -> %ux%u -> %ux%u expected=%ux%u result=%d expected=0 buffer_bytes=%llu expected=%llu\n",
        width, height, alternate, alternate_height, c->width, c->height, width, height, error, after.buffer_bytes, before.buffer_bytes);
    if (!released && !error) error = -EBUSY;
    if (!restored && !error) error = -EIO;
    c->status = error;
finish:
    mutex_unlock(&c->lock);
    return error;
}

int gpud_console_pause(void)
{
    if (!console) return -ENODEV;
    mutex_lock(&console->lock);
    if (console->pending) console_run(console);
    int error = console->stopping || gpud_should_stop() ? -EBUSY : console->status;
    if (gpud_console_memory_short(error)) {
        pr_warn("console: canvas unavailable result=%d; display given to its owner without a console canvas\n", error);
        error = 0;
    }
    if (!error) console->paused = true;
    mutex_unlock(&console->lock);
    return error;
}
void gpud_console_display_owned(void)
{
    if (!console) return;
    mutex_lock(&console->lock);
    console->shown = false;
    mutex_unlock(&console->lock);
}
int gpud_console_reclaim(void)
{
    if (!console) return -ENODEV;
    mutex_lock(&console->lock);
    int error = console->stopping ? -EBUSY : console->status;
    if (!error || gpud_console_memory_short(error)) {
        console->paused = false;
        error = console_setup(console, false);
        WRITE_ONCE(console->status, error);
        if (gpud_console_memory_short(error)) {
            console_blank(console);
            pr_warn("console: canvas unavailable result=%d after the display owner left; outputs blanked, console retried every second\n", error);
        }
    }
    mutex_unlock(&console->lock);
    return error;
}
