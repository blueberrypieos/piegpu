/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/rcupdate.h>
#include <linux/iosys-map.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <drm/drm_device.h>
#include <drm/drm_connector.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_property.h>
#include <drm/drm_modes.h>
#include <lkpi/file.h>
#include <lkpi/darwin.h>
#include "gpud.h"
#include "gpud_gpu_backend.h"
#include "gpud_display_backend.h"
#include "selftest.h"
static struct selftest test = { .suite = "selftest-vc4" };
#define check(name, ok, ...) test_check(&test, name, ok, __VA_ARGS__)
struct test_mapping { struct drm_gem_object *object; struct iosys_map map; };
static void *gpud_test_gem_memory(void *file, unsigned int handle, unsigned long long *length, void **cookie)
{
    *cookie = NULL;
    *length = 0;
    struct drm_gem_object *object = drm_gem_object_lookup(((struct file *)file)->private_data, handle);
    if (!object) {
        pr_err("test GEM memory: handle=%u object=%p expected non-NULL\n", handle, object);
        return NULL;
    }
    struct test_mapping *mapping = kzalloc(sizeof(*mapping), GFP_KERNEL);
    if (!mapping) {
        pr_err("test GEM memory: mapping=%p expected non-NULL handle=%u\n", mapping, handle);
        drm_gem_object_put(object);
        return NULL;
    }
    mapping->object = object;
    int error = drm_gem_vmap(object, &mapping->map);
    if (error || mapping->map.is_iomem || iosys_map_is_null(&mapping->map)) {
        pr_err("test GEM memory: handle=%u vmap_result=%d expected=0 iomem=%u expected=0 address=%p expected non-NULL\n",
            handle, error, mapping->map.is_iomem, mapping->map.vaddr);
        if (!error)
            drm_gem_vunmap(object, &mapping->map);
        drm_gem_object_put(object);
        kfree(mapping);
        return NULL;
    }
    *cookie = mapping;
    *length = object->size;
    return mapping->map.vaddr;
}
static void gpud_test_gem_put(void *cookie)
{
    struct test_mapping *mapping = cookie;
    if (mapping) {
        drm_gem_vunmap(mapping->object, &mapping->map);
        drm_gem_object_put(mapping->object);
        kfree(mapping);
    }
}
#define MAX_OUTPUTS 8
struct scan_buffer {
    struct drm_mode_create_dumb dumb;
    struct drm_mode_fb_cmd2 fb;
    u32 *pixels;
    void *mapping;
};
struct output {
    u32 connector, crtc;
    struct drm_mode_modeinfo mode;
    struct scan_buffer buffers[2];
    unsigned int front, queued, number, refresh;
    bool pending;
    u64 frame, cookie, submitted, retired, last_time, minimum, maximum, sum, intervals, missed;
    u32 last_sequence;
};
struct display_test {
    struct file *file;
    struct drm_device *dev;
    struct output outputs[MAX_OUTPUTS];
    unsigned int count;
};
static bool call(struct file *file, unsigned int command, void *argument, const char *name)
{
    long error = drm_ioctl(file, command, (unsigned long)argument);
    return check(name, error == 0, "command=%#x result=%ld expected=0", command, error);
}
static void edid_summary(struct display_test *run, u32 id)
{
    struct drm_connector *connector = drm_connector_lookup(run->dev, run->file->private_data, id);
    if (!connector) { check("EDID connector lookup", false, "id=%u connector=%p expected non-NULL", id, connector); return; }
    mutex_lock(&run->dev->mode_config.mutex);
    struct drm_property_blob *blob = connector->edid_blob_ptr;
    if (blob && blob->length >= 128) {
        const u8 *bytes = blob->data;
        unsigned int manufacturer = (bytes[8] << 8) | bytes[9];
        char vendor[4] = { ((manufacturer >> 10) & 31) + 'A' - 1,
            ((manufacturer >> 5) & 31) + 'A' - 1, (manufacturer & 31) + 'A' - 1, 0 };
        unsigned int bad = 0;
        for (size_t start = 0; start + 128 <= blob->length; start += 128) {
            u8 sum = 0;
            for (unsigned int i = 0; i < 128; i++) sum += bytes[start + i];
            bad += sum != 0;
        }
        pr_info("vc4: connector=%u EDID vendor=%s product=%#x serial=%#x version=%u.%u bytes=%zu extensions=%u checksum_errors=%u\n",
            id, vendor, bytes[10] | (bytes[11] << 8), bytes[12] | (bytes[13] << 8) | (bytes[14] << 16) | ((u32)bytes[15] << 24),
            bytes[18], bytes[19], blob->length, bytes[126], bad);
        pr_info("vc4: connector=%u EDID features=%#x preferred_timing=%u\n", id, bytes[24], !!(bytes[24] & 2));
        for (size_t offset = 0; offset < blob->length; offset += 16) {
            char hex[49];
            size_t count = min_t(size_t, 16, blob->length - offset);
            for (size_t i = 0; i < count; i++) snprintf(hex + i * 3, sizeof(hex) - i * 3, "%02x ", bytes[offset + i]);
            hex[count * 3] = 0;
            pr_info("vc4: EDID connector=%u offset=%zu %s\n", id, offset, hex);
        }
        check("EDID block checksums", !bad && !(blob->length % 128),
            "connector=%u bad_blocks=%u expected=0 bytes=%zu remainder=%zu expected=0", id, bad, blob->length, blob->length % 128);
    } else {
        pr_info("vc4: connector=%u EDID absent bytes=%zu; modes come from the connector probe\n", id, blob ? blob->length : 0);
    }
    mutex_unlock(&run->dev->mode_config.mutex);
    drm_connector_put(connector);
}
static unsigned int mode_refresh(const struct drm_mode_modeinfo *mode, bool ceiling)
{
    u64 denominator = (u64)mode->htotal * mode->vtotal;
    u64 numerator = (u64)mode->clock * 1000;
    if (mode->flags & DRM_MODE_FLAG_INTERLACE) numerator *= 2;
    if (mode->flags & DRM_MODE_FLAG_DBLSCAN) denominator *= 2;
    if (mode->vscan > 1) denominator *= mode->vscan;
    return denominator ? (numerator + (ceiling ? denominator - 1 : denominator / 2)) / denominator : 0;
}
static unsigned int refresh(const struct drm_mode_modeinfo *mode)
{
    return mode_refresh(mode, false);
}
static bool list_outputs(struct display_test *run)
{
    u32 connectors[16] = {0}, encoders[16] = {0}, crtcs[16] = {0};
    struct drm_mode_card_res resources = { .connector_id_ptr = (uintptr_t)connectors,
        .encoder_id_ptr = (uintptr_t)encoders, .crtc_id_ptr = (uintptr_t)crtcs,
        .count_connectors = ARRAY_SIZE(connectors), .count_encoders = ARRAY_SIZE(encoders), .count_crtcs = ARRAY_SIZE(crtcs) };
    if (!call(run->file, DRM_IOCTL_MODE_GETRESOURCES, &resources, "GETRESOURCES")) return false;
    if (!check("resource capacities", resources.count_connectors <= ARRAY_SIZE(connectors) &&
        resources.count_encoders <= ARRAY_SIZE(encoders) && resources.count_crtcs <= ARRAY_SIZE(crtcs),
        "connectors=%u encoders=%u crtcs=%u maximum=16 each", resources.count_connectors, resources.count_encoders, resources.count_crtcs)) return false;
    for (unsigned int i = 0; i < resources.count_connectors; i++) {
        struct drm_mode_modeinfo current_mode;
        struct drm_mode_get_connector connector = { .connector_id = connectors[i], .count_modes = 1,
            .modes_ptr = (uintptr_t)&current_mode };
        if (!call(run->file, DRM_IOCTL_MODE_GETCONNECTOR, &connector, "GETCONNECTOR counts after console probe")) return false;
        struct drm_mode_modeinfo modes[128] = {0};
        u32 props[64] = {0}, possible[16] = {0};
        u64 values[64] = {0};
        if (!check("connector capacities", connector.count_modes <= ARRAY_SIZE(modes) &&
            connector.count_props <= ARRAY_SIZE(props) && connector.count_encoders <= ARRAY_SIZE(possible),
            "connector=%u modes=%u maximum=128 props=%u maximum=64 encoders=%u maximum=16", connectors[i], connector.count_modes,
            connector.count_props, connector.count_encoders)) return false;
        u32 capacity = connector.count_modes;
        connector.modes_ptr = (uintptr_t)modes;
        connector.props_ptr = (uintptr_t)props;
        connector.prop_values_ptr = (uintptr_t)values;
        connector.encoders_ptr = (uintptr_t)possible;
        if (!call(run->file, DRM_IOCTL_MODE_GETCONNECTOR, &connector, "GETCONNECTOR fill")) return false;
        if (!check("connector counts fit returned arrays", connector.count_modes <= capacity &&
            connector.count_encoders <= ARRAY_SIZE(possible) && connector.count_props <= ARRAY_SIZE(props),
            "connector=%u modes=%u capacity=%u encoders=%u maximum=%zu props=%u maximum=%zu", connectors[i],
            connector.count_modes, capacity, connector.count_encoders, ARRAY_SIZE(possible), connector.count_props, ARRAY_SIZE(props))) return false;
        pr_info("vc4: connector=%u type=%u instance=%u status=%u modes=%u\n", connectors[i], connector.connector_type,
            connector.connector_type_id, connector.connection, connector.count_modes);
        for (unsigned int j = 0; j < connector.count_modes; j++) {
            pr_info("vc4: connector=%u mode=%s %ux%u@%u clock_khz=%u preferred=%u\n", connectors[i], modes[j].name,
                modes[j].hdisplay, modes[j].vdisplay, refresh(&modes[j]), modes[j].clock, !!(modes[j].type & DRM_MODE_TYPE_PREFERRED));
        }
        edid_summary(run, connectors[i]);
        if (connector.connection != connector_status_connected || connector.connector_type == DRM_MODE_CONNECTOR_WRITEBACK) continue;
        if (!check("connected output has a mode", connector.count_modes && run->count < MAX_OUTPUTS,
            "connector=%u modes=%u expected positive outputs=%u maximum=%u", connectors[i], connector.count_modes, run->count, MAX_OUTPUTS)) return false;
        struct output *output = &run->outputs[run->count];
        output->number = run->count + 1;
        run->count++;
        output->connector = connectors[i];
    }
    pr_info("vc4: %u connected outputs; zero outputs is supported\n", run->count);
    return true;
}
static bool match_console_crtcs(struct display_test *run)
{
    for (unsigned int i = 0; i < run->count; i++) {
        struct output *output = &run->outputs[i];
        struct drm_mode_modeinfo unused;
        struct drm_mode_get_connector connector = { .connector_id = output->connector,
            .count_modes = 1, .modes_ptr = (uintptr_t)&unused };
        if (!call(run->file, DRM_IOCTL_MODE_GETCONNECTOR, &connector, "current GETCONNECTOR")) return false;
        if (!check("console connector is active", connector.connection == connector_status_connected && connector.encoder_id,
            "output=%u connector=%u status=%u expected=%u encoder=%u expected nonzero", output->number,
            output->connector, connector.connection, connector_status_connected, connector.encoder_id)) return false;
        struct drm_mode_get_encoder encoder = { .encoder_id = connector.encoder_id };
        if (!call(run->file, DRM_IOCTL_MODE_GETENCODER, &encoder, "current GETENCODER")) return false;
        unsigned int conflict = 0;
        for (unsigned int j = 0; j < i; j++)
            if (run->outputs[j].crtc == encoder.crtc_id) conflict = j + 1;
        if (!check("retain console CRTC routing", encoder.crtc_id && !conflict,
            "output=%u encoder=%u crtc=%u expected nonzero conflicting_output=%u expected=0",
            output->number, encoder.encoder_id, encoder.crtc_id, conflict)) return false;
        output->crtc = encoder.crtc_id;
        struct drm_mode_crtc crtc = { .crtc_id = output->crtc };
        if (!call(run->file, DRM_IOCTL_MODE_GETCRTC, &crtc, "console GETCRTC")) return false;
        struct drm_connector *source = drm_connector_lookup(run->dev, run->file->private_data, output->connector);
        bool advertised = false;
        unsigned int order = 0;
        if (source) {
            struct drm_display_mode *mode;
            mutex_lock(&run->dev->mode_config.mutex);
            list_for_each_entry(mode, &source->modes, head) {
                struct drm_mode_modeinfo candidate;
                drm_mode_convert_to_umode(&candidate, mode);
                if (candidate.clock == crtc.mode.clock && candidate.hdisplay == crtc.mode.hdisplay &&
                    candidate.vdisplay == crtc.mode.vdisplay && candidate.htotal == crtc.mode.htotal &&
                    candidate.vtotal == crtc.mode.vtotal && candidate.flags == crtc.mode.flags) {
                    advertised = true;
                    order = mode->gpud_probe_order;
                }
            }
            mutex_unlock(&run->dev->mode_config.mutex);
            drm_connector_put(source);
        }
        if (!check("console selected an advertised mode", crtc.mode_valid && advertised && refresh(&crtc.mode),
            "output=%u active=%u expected=1 advertised=%u expected=1 mode=%ux%u clock=%u htotal=%u vtotal=%u flags=%#x refresh=%u expected positive",
            output->number, crtc.mode_valid, advertised, crtc.mode.hdisplay, crtc.mode.vdisplay, crtc.mode.clock,
            crtc.mode.htotal, crtc.mode.vtotal, crtc.mode.flags, refresh(&crtc.mode))) return false;
        output->mode = crtc.mode;
        output->refresh = refresh(&output->mode);
        pr_info("vc4: output=%u uses DRM client choice %ux%u@%u preferred=%u probe_order=%u\n", output->number,
            output->mode.hdisplay, output->mode.vdisplay, output->refresh,
            !!(output->mode.type & DRM_MODE_TYPE_PREFERRED), order);
    }
    return true;
}
struct glyph { char character; u8 rows[7]; };
static const struct glyph font[] = {
    {'P',{30,17,17,30,16,16,16}}, {'I',{31,4,4,4,4,4,31}}, {'E',{31,16,16,30,16,16,31}},
    {'G',{14,17,16,23,17,17,14}}, {'U',{17,17,17,17,17,17,14}}, {'D',{30,17,17,17,17,17,30}},
    {'O',{14,17,17,17,17,17,14}}, {'T',{31,4,4,4,4,4,4}}, {'W',{17,17,17,21,21,21,10}},
    {'X',{17,17,10,4,10,17,17}}, {'H',{17,17,17,31,17,17,17}}, {'R',{30,17,17,30,20,18,17}},
    {'F',{31,16,16,30,16,16,16}}, {'A',{14,17,17,31,17,17,17}}, {'M',{17,27,21,21,17,17,17}},
    {'0',{14,17,19,21,25,17,14}}, {'1',{4,12,4,4,4,4,14}}, {'2',{14,17,1,2,4,8,31}},
    {'3',{30,1,1,14,1,1,30}}, {'4',{2,6,10,18,31,2,2}}, {'5',{31,16,16,30,1,1,30}},
    {'6',{14,16,16,30,17,17,14}}, {'7',{31,1,2,4,8,8,8}}, {'8',{14,17,17,14,17,17,14}},
    {'9',{14,17,17,15,1,1,14}}, {'-',{0,0,0,31,0,0,0}}, {'@',{14,17,23,21,23,16,14}},
};
static void text(struct scan_buffer *buffer, unsigned int top, const char *line, unsigned int scale)
{
    for (unsigned int character = 0; line[character]; character++) {
        char c = line[character];
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        const u8 *rows = NULL;
        for (unsigned int i = 0; i < ARRAY_SIZE(font); i++) if (font[i].character == c) rows = font[i].rows;
        for (unsigned int y = 0; y < 8 * scale; y++) {
            unsigned int py = top + y;
            if (py >= buffer->dumb.height) continue;
            u32 *pixels = (u32 *)((u8 *)buffer->pixels + (size_t)py * buffer->dumb.pitch);
            for (unsigned int x = 0; x < 6 * scale; x++) {
                unsigned int px = 16 + character * 6 * scale + x;
                if (px >= buffer->dumb.width) continue;
                bool ink = rows && y / scale < 7 && x / scale < 5 && (rows[y / scale] & BIT(4 - x / scale));
                pixels[px] = ink ? 0x00ffffff : 0;
            }
        }
    }
}
static void paint(struct output *output, unsigned int index, bool background)
{
    struct scan_buffer *buffer = &output->buffers[index];
    if (background) {
        for (unsigned int y = 0; y < buffer->dumb.height; y++) {
            u32 *row = (u32 *)((u8 *)buffer->pixels + (size_t)y * buffer->dumb.pitch);
            for (unsigned int x = 0; x < buffer->dumb.width; x++)
                row[x] = (((x + output->number * 71) & 255) << 16) |
                    (((y + output->number * 43) & 255) << 8) | (((x / 32 ^ y / 32 ^ output->number) & 1) ? 255 : 32);
        }
    }
    unsigned int scale = min_t(unsigned int, 8, max_t(unsigned int, 1, (max_t(unsigned int, 33, output->mode.hdisplay) - 32) / (24 * 6)));
    char line[96];
    snprintf(line, sizeof(line), "PIE-GPUD OUTPUT %u", output->number);
    text(buffer, 24, line, scale);
    snprintf(line, sizeof(line), "%ux%u@%u", output->mode.hdisplay, output->mode.vdisplay, output->refresh);
    text(buffer, 24 + 10 * scale, line, scale);
    snprintf(line, sizeof(line), "FRAME %llu          ", output->frame);
    text(buffer, 24 + 20 * scale, line, scale);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}
static bool make_buffer(struct display_test *run, struct output *output, unsigned int index)
{
    struct scan_buffer *buffer = &output->buffers[index];
    buffer->dumb = (struct drm_mode_create_dumb){ .width = output->mode.hdisplay, .height = output->mode.vdisplay, .bpp = 32 };
    struct gpud_display_memory memory;
    gpud_display_memory(&memory);
    long error = drm_ioctl(run->file, DRM_IOCTL_MODE_CREATE_DUMB, (unsigned long)&buffer->dumb);
    if (!check("CREATE_DUMB", !error,
        "result=%ld expected=0 output=%u buffer=%u width=%u height=%u bpp=32 requested_bytes=%llu pool_capacity_bytes=%llu pool_stats=%u free_bytes=%llu largest_free_bytes=%llu buffer_bytes=%llu retained_console_bytes=%llu",
        error, output->number, index, output->mode.hdisplay, output->mode.vdisplay,
        (u64)output->mode.hdisplay * output->mode.vdisplay * 4, memory.pool_capacity, memory.pool_stats,
        memory.pool_free, memory.largest_free, memory.buffer_bytes, memory.console_bytes)) return false;
    pr_info("vc4: output=%u buffer=%u GEM_handle=%u pitch=%u allocation_bytes=%llu\n", output->number, index,
        buffer->dumb.handle, buffer->dumb.pitch, buffer->dumb.size);
    u64 minimum = (u64)buffer->dumb.pitch * output->mode.vdisplay;
    if (!check("scan-out buffer layout", buffer->dumb.handle && buffer->dumb.width == output->mode.hdisplay && buffer->dumb.height == output->mode.vdisplay &&
        buffer->dumb.pitch >= output->mode.hdisplay * 4 &&
        buffer->dumb.size >= minimum,
        "output=%u buffer=%u width=%u expected=%u height=%u expected=%u handle=%u expected nonzero pitch=%u minimum=%u size=%llu minimum=%llu", output->number, index,
        buffer->dumb.width, output->mode.hdisplay, buffer->dumb.height, output->mode.vdisplay, buffer->dumb.handle, buffer->dumb.pitch, output->mode.hdisplay * 4, buffer->dumb.size, minimum)) return false;
    unsigned long long length;
    buffer->pixels = gpud_test_gem_memory(run->file, buffer->dumb.handle, &length, &buffer->mapping);
    if (!check("scan-out buffer mapping", buffer->pixels && length >= minimum,
        "output=%u buffer=%u pixels=%p expected non-NULL length=%llu minimum=%llu", output->number, index, buffer->pixels, length, minimum)) return false;
    paint(output, index, true);
    buffer->fb = (struct drm_mode_fb_cmd2){ .width = output->mode.hdisplay, .height = output->mode.vdisplay,
        .pixel_format = DRM_FORMAT_XRGB8888, .handles = {buffer->dumb.handle}, .pitches = {buffer->dumb.pitch} };
    return call(run->file, DRM_IOCTL_MODE_ADDFB2, &buffer->fb, "ADDFB2");
}
static bool modeset(struct display_test *run, struct output *output)
{
    struct drm_mode_crtc crtc = { .crtc_id = output->crtc, .fb_id = output->buffers[0].fb.fb_id,
        .set_connectors_ptr = (uintptr_t)&output->connector, .count_connectors = 1, .mode_valid = 1, .mode = output->mode };
    if (!call(run->file, DRM_IOCTL_MODE_SETCRTC, &crtc, "preferred SETCRTC")) return false;
    struct drm_mode_crtc actual = { .crtc_id = output->crtc };
    if (!call(run->file, DRM_IOCTL_MODE_GETCRTC, &actual, "GETCRTC")) return false;
    pr_info("vc4: PIE-GPUD OUTPUT %u %ux%u@%u FRAME 0 connector=%u crtc=%u\n", output->number,
        output->mode.hdisplay, output->mode.vdisplay, output->refresh, output->connector, output->crtc);
    return check("CRTC displays preferred mode", actual.mode_valid && actual.fb_id == output->buffers[0].fb.fb_id &&
        actual.mode.hdisplay == output->mode.hdisplay && actual.mode.vdisplay == output->mode.vdisplay,
        "output=%u active=%u expected=1 fb=%u expected=%u width=%u expected=%u height=%u expected=%u", output->number,
        actual.mode_valid, actual.fb_id, output->buffers[0].fb.fb_id, actual.mode.hdisplay, output->mode.hdisplay,
        actual.mode.vdisplay, output->mode.vdisplay);
}
static bool queue_flip(struct display_test *run, struct output *output)
{
    output->queued = output->front ^ 1;
    output->frame++;
    output->cookie = (output->frame << 8) | output->number;
    paint(output, output->queued, false);
    struct drm_mode_crtc_page_flip flip = { .crtc_id = output->crtc, .fb_id = output->buffers[output->queued].fb.fb_id,
        .flags = DRM_MODE_PAGE_FLIP_EVENT, .user_data = output->cookie };
    long error = drm_ioctl(run->file, DRM_IOCTL_MODE_PAGE_FLIP, (unsigned long)&flip);
    if (error) return check("PAGE_FLIP", false, "output=%u frame=%llu crtc=%u fb=%u result=%ld expected=0",
        output->number, output->frame, output->crtc, flip.fb_id, error);
    output->pending = true;
    output->submitted++;
    return true;
}
static int read_event(struct display_test *run)
{
    struct drm_event_vblank event = {0};
    long length = drm_read(run->file, (char *)&event, sizeof(event), &run->file->f_pos);
    if (length == -EAGAIN) return 0;
    unsigned int number = event.user_data & 255;
    if (!(length == sizeof(event) && event.base.length == sizeof(event) &&
        event.base.type == DRM_EVENT_FLIP_COMPLETE && number > 0 && number <= run->count)) {
        check("flip event layout", false,
        "bytes=%ld expected=%zu length=%u expected=%zu type=%u expected=%u output=%u range=1..%u cookie=%#llx",
        length, sizeof(event), event.base.length, sizeof(event), event.base.type, DRM_EVENT_FLIP_COMPLETE,
        number, run->count, event.user_data);
        return -1;
    }
    struct output *output = &run->outputs[number - 1];
    if (!(output->pending && event.user_data == output->cookie &&
        (!event.crtc_id || event.crtc_id == output->crtc))) {
        check("flip event identity", false,
        "output=%u pending=%u expected=1 cookie=%#llx expected=%#llx crtc=%u expected=0|%u", number,
        output->pending, event.user_data, output->cookie, event.crtc_id, output->crtc);
        return -1;
    }
    u64 now = (u64)event.tv_sec * 1000000000 + (u64)event.tv_usec * 1000;
    if (output->retired) {
        u64 interval = now - output->last_time;
        if (!output->intervals || interval < output->minimum) output->minimum = interval;
        output->maximum = max(output->maximum, interval);
        output->sum += interval;
        output->intervals++;
        u32 frames = event.sequence - output->last_sequence;
        if (frames > 1) output->missed += frames - 1;
    }
    output->last_sequence = event.sequence;
    output->last_time = now;
    output->retired++;
    output->pending = false;
    output->front = output->queued;
    gpud_gpu_retire(GPUD_GPU_RETIRE_DISPLAY, 0);
    return 1;
}
static bool pending(struct display_test *run)
{
    for (unsigned int i = 0; i < run->count; i++) if (run->outputs[i].pending) return true;
    return false;
}
static void flip_outputs(struct display_test *run, unsigned int seconds)
{
    if (!run->count) { pr_info("vc4: no outputs; pattern and flip tests skipped\n"); return; }
    u64 end = lkpi_darwin_uptime_ns() + (u64)seconds * 1000000000;
    while (lkpi_darwin_uptime_ns() < end + 3000000000ULL) {
        u64 now = lkpi_darwin_uptime_ns();
        if (now < end && !gpud_should_stop()) {
            for (unsigned int i = 0; i < run->count; i++)
                if (!run->outputs[i].pending && !queue_flip(run, &run->outputs[i])) return;
        } else if (!pending(run)) break;
        int result = read_event(run);
        if (result < 0) return;
        if (!result) usleep_range(200, 400);
    }
    for (unsigned int i = 0; i < run->count; i++) {
        struct output *output = &run->outputs[i];
        pr_info("vc4: output=%u flips=%llu submitted=%llu interval_ns min=%llu mean=%llu max=%llu samples=%llu missed_vblanks=%llu\n",
            output->number, output->retired, output->submitted, output->minimum,
            output->intervals ? output->sum / output->intervals : 0, output->maximum, output->intervals, output->missed);
        check("all flip events retired", output->retired && !output->pending && output->retired == output->submitted,
            "output=%u retired=%llu expected positive submitted=%llu pending=%u expected=0", output->number,
            output->retired, output->submitted, output->pending);
    }
}
static void flip_test(struct display_test *run, unsigned int seconds)
{
    struct gpud_hvs_irqs before = {0}, after = {0};
    u64 start = lkpi_darwin_uptime_ns();
    int before_error = gpud_vc4_hvs_irq_stats(run->dev, &before);
    flip_outputs(run, seconds);
    int after_error = gpud_vc4_hvs_irq_stats(run->dev, &after);
    u64 end = lkpi_darwin_uptime_ns();
    bool valid = check("HVS IRQ counters before flips", !before_error, "result=%d expected=0", before_error);
    valid &= check("HVS IRQ counters after flips", !after_error, "result=%d expected=0", after_error);
    if (!valid) return;
    if (!check("HVS IRQ counters and clock are monotonic", end >= start && after.calls >= before.calls &&
        after.unhandled >= before.unhandled && after.eof >= before.eof && after.short_frames >= before.short_frames,
        "end_ns=%llu minimum=%llu calls=%llu minimum=%llu unhandled=%llu minimum=%llu eof=%llu minimum=%llu short_frames=%llu minimum=%llu",
        end, start, after.calls, before.calls, after.unhandled, before.unhandled, after.eof, before.eof,
        after.short_frames, before.short_frames)) return;
    u64 elapsed = end - start, frames = 0, rate = 0;
    for (unsigned int i = 0; i < run->count; i++) {
        const struct drm_mode_modeinfo *mode = &run->outputs[i].mode;
        unsigned int hz = mode_refresh(mode, true);
        valid &= check("HVS IRQ budget has a refresh rate", hz > 0,
            "output=%u refresh_ceiling_hz=%u expected positive clock_khz=%u htotal=%u vtotal=%u flags=%#x vscan=%u",
            run->outputs[i].number, hz, mode->clock, mode->htotal, mode->vtotal, mode->flags, mode->vscan);
        rate += hz;
        frames += elapsed / 1000000000 * hz + ((elapsed % 1000000000) * hz + 999999999) / 1000000000;
    }
    if (!valid) return;
    u64 calls = after.calls - before.calls, unhandled = after.unhandled - before.unhandled;
    u64 limit = 2 * frames + 4 * run->count, unhandled_limit = 2 * run->count;
    u64 minimum = run->count ? 1 : 0;
    pr_info("vc4: HVS IRQ window calls=%llu minimum=%llu maximum=%llu elapsed_ns=%llu outputs=%u refresh_ceiling_sum_hz=%llu eof=%llu short_frames=%llu unhandled=%llu unhandled_maximum=%llu\n",
        calls, minimum, limit, elapsed, run->count, rate, after.eof - before.eof,
        after.short_frames - before.short_frames, unhandled, unhandled_limit);
    check("HVS IRQ count within frame budget", calls >= minimum && calls <= limit,
        "calls=%llu minimum=%llu maximum=%llu elapsed_ns=%llu outputs=%u refresh_ceiling_sum_hz=%llu frames=%llu eof=%llu short_frames=%llu unhandled=%llu",
        calls, minimum, limit, elapsed, run->count, rate, frames, after.eof - before.eof,
        after.short_frames - before.short_frames, unhandled);
    check("HVS unhandled IRQs limited to window boundaries", unhandled <= unhandled_limit,
        "unhandled=%llu maximum=%llu calls=%llu elapsed_ns=%llu outputs=%u eof=%llu short_frames=%llu",
        unhandled, unhandled_limit, calls, elapsed, run->count, after.eof - before.eof,
        after.short_frames - before.short_frames);
}
static void free_buffers(struct display_test *run)
{
    for (unsigned int i = 0; i < run->count; i++) {
        for (unsigned int j = 0; j < 2; j++) {
            struct scan_buffer *buffer = &run->outputs[i].buffers[j];
            gpud_test_gem_put(buffer->mapping);
            buffer->mapping = NULL;
            if (buffer->fb.fb_id) call(run->file, DRM_IOCTL_MODE_RMFB, &buffer->fb.fb_id, "RMFB");
            if (buffer->dumb.handle) {
                struct drm_mode_destroy_dumb destroy = { .handle = buffer->dumb.handle };
                call(run->file, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy, "DESTROY_DUMB");
            }
        }
    }
}
static int resource_check(const struct gpud_counts *before)
{
    rcu_barrier();
    struct gpud_counts after;
    after = selftest_counters().counts;
    for (unsigned int i = 0; i < 200 && after.threads != before->threads; i++) {
        usleep_range(1000, 2000);
        after = selftest_counters().counts;
    }
    return check("vc4 resources released except retained console storage", after.allocations == before->allocations &&
        after.buffers == before->buffers && after.mappings == before->mappings &&
        after.threads == before->threads && after.handles == before->handles,
        "allocations=%llu expected=%llu buffers=%llu expected=%llu mappings=%llu expected=%llu threads=%llu expected=%llu handles=%llu expected=%llu",
        after.allocations, before->allocations, after.buffers, before->buffers, after.mappings, before->mappings,
        after.threads, before->threads, after.handles, before->handles);
}
extern struct xarray drm_minors_xa;
static int interrupt_latency_ok(const struct gpud_latency *latency)
{
    return latency->samples && latency->maximum < GPUD_IRQ_LATENCY_LIMIT_NS &&
        latency->masked_maximum < GPUD_IRQ_LATENCY_LIMIT_NS;
}
static int stop_vc4(void)
{
    int error = gpud_vc4_stop();
    if (!error) gpud_gpu_retire(GPUD_GPU_RETIRE_DISPLAY, 0);
    return error == GPUD_DRIVER_SCANOUT_KEPT ? 0 : error;
}
int gpud_selftest_vc4(unsigned int seconds)
{
    test.passed = test.failed = 0;
    struct gpud_counts before;
    before = selftest_counters().counts;
    struct display_test run = {0};
    struct gpud_latency inherited_latency = {0};
    unsigned int latency_outputs = 0;
    int error = gpud_vc4_start();
    if (!check("bind vc4", !error, "result=%d expected=0", error)) goto finish;
    run.dev = gpud_vc4_device();
    error = gpud_console_restore();
    if (!check("initial console snapshot", !error, "restore=%d expected=0; no outputs needs no snapshot", error)) goto finish;
    error = gpud_console_test_reuse();
    if (!check("reuse live console storage", !error, "result=%d expected=0; zero outputs is not applicable", error)) goto finish;
    error = gpud_console_test_resize();
    if (!check("replace console through retired temporary buffers", !error,
        "result=%d expected=0; zero outputs is not applicable", error)) goto finish;
    struct gpud_framebuffer inherited = {0};
    unsigned long long inherited_bus = 0;
    unsigned int previous_outputs = 0;
    error = gpud_console_status(&previous_outputs);
    if (!check("console verified before driver restart", !error,
        "status=%d expected=0 outputs=%u", error, previous_outputs)) goto finish;
    int inherited_result = gpud_console_current(&inherited, &inherited_bus);
    if (!check("console storage available before driver restart", !previous_outputs || !inherited_result,
        "outputs=%u result=%d expected=0 when outputs are present", previous_outputs, inherited_result)) goto finish;
    inherited_latency = selftest_counters().interrupt_latency;
    latency_outputs = previous_outputs;
    error = stop_vc4();
    run.dev = NULL;
    if (!check("unbind before inheriting live pipeline", !error, "result=%d expected=0", error)) goto finish;
    if (!resource_check(&before)) goto finish;
    error = gpud_vc4_start();
    if (!check("rebind over retained console pipeline", !error, "result=%d expected=0", error)) goto finish;
    run.dev = gpud_vc4_device();
    unsigned int inherited_outputs = 0;
    error = gpud_console_status(&inherited_outputs);
    if (!check("inherited pipeline reaches ConsoleShown", !error && inherited_outputs == previous_outputs,
        "status=%d expected=0 outputs=%u expected=%u; zero outputs needs no snapshot",
        error, inherited_outputs, previous_outputs)) goto finish;
    if (!inherited_result && inherited_outputs) {
        struct gpud_framebuffer rebound = {0};
        unsigned long long current_bus = 0;
        error = gpud_console_current(&rebound, &current_bus);
        pr_info("console storage across rebind bus=%#llx expected=%#llx bytes=%llu expected=%llu width=%u expected=%u height=%u expected=%u stride=%u expected=%u result=%d expected=0\n",
            current_bus, inherited_bus, rebound.length, inherited.length, rebound.width, inherited.width,
            rebound.height, inherited.height, rebound.stride, inherited.stride, error);
        if (!check("rebind retains the same console storage", !error &&
            current_bus == inherited_bus && rebound.length == inherited.length &&
            rebound.width == inherited.width && rebound.height == inherited.height && rebound.stride == inherited.stride,
            "result=%d expected=0 bus=%#llx expected=%#llx bytes=%llu expected=%llu width=%u expected=%u height=%u expected=%u stride=%u expected=%u",
            error, current_bus, inherited_bus, rebound.length, inherited.length, rebound.width, inherited.width,
            rebound.height, inherited.height, rebound.stride, inherited.stride)) goto finish;
    }
    struct drm_minor *minor = NULL, *candidate;
    unsigned long index;
    xa_for_each(&drm_minors_xa, index, candidate)
        if (candidate->dev == run.dev && candidate->type == DRM_MINOR_PRIMARY) { minor = candidate; break; }
    error = minor ? gpud_drm_file_open(minor, (void **)&run.file) : -ENODEV;
    if (!check("open vc4 DRM file", !error && run.file, "result=%d expected=0 minor=%p file=%p expected non-NULL", error, minor, run.file)) goto finish;
    if (!list_outputs(&run)) goto handoff;
    if (!match_console_crtcs(&run)) goto handoff;
    for (unsigned int i = 0; i < run.count; i++) {
        struct output *output = &run.outputs[i];
        if (!make_buffer(&run, output, 0) || !make_buffer(&run, output, 1) || !modeset(&run, output)) goto handoff;
    }
    flip_test(&run, seconds);
handoff:
    if (run.file) {
        call(run.file, DRM_IOCTL_DROP_MASTER, NULL, "DROP_MASTER before console handoff");
        error = gpud_console_restore();
        unsigned int outputs = 0;
        int status = gpud_console_status(&outputs);
        check("console handoff and ConsoleShown", !error && !status,
            "restore=%d status=%d expected=0,0 outputs=%u; zero outputs needs no snapshot", error, status, outputs);
        if (error || status) gpud_console_quiesce();
        free_buffers(&run);
        lkpi_file_put(run.file);
        run.file = NULL;
    }
finish:
    if (run.dev || inherited_latency.samples || inherited_latency.masked_maximum) {
        struct gpud_latency latency = {0};
        if (run.dev) latency = selftest_counters().interrupt_latency;
        if (inherited_latency.masked_maximum > latency.masked_maximum)
            latency.masked_maximum = inherited_latency.masked_maximum;
        if (inherited_latency.samples) {
            if (!latency.samples || inherited_latency.minimum < latency.minimum)
                latency.minimum = inherited_latency.minimum;
            if (inherited_latency.maximum > latency.maximum)
                latency.maximum = inherited_latency.maximum;
            latency.samples += inherited_latency.samples;
            latency.total += inherited_latency.total;
            latency.at_least_1ms += inherited_latency.at_least_1ms;
        }
        pr_info("vc4: interrupt entry and masked limits are provisional, measured on the serial dispatch path; revisit under GPU load and with a compositor\n");
        pr_info("vc4: interrupt latency_ns samples=%llu min=%llu mean=%llu max=%llu masked_max=%llu target<%llu provisional=1 reference<%llu at_least_1ms=%llu\n",
            latency.samples, latency.minimum, latency.samples ? latency.total / latency.samples : 0, latency.maximum, latency.masked_maximum,
            GPUD_IRQ_LATENCY_LIMIT_NS, GPUD_IRQ_LATENCY_REFERENCE_NS, latency.at_least_1ms);
        if (run.count || latency_outputs)
            check("interrupt entry and masked time under provisional 1.25 ms", interrupt_latency_ok(&latency),
                "samples=%llu expected positive maximum_ns=%llu masked_maximum_ns=%llu maximum_allowed=%llu", latency.samples, latency.maximum,
                latency.masked_maximum,
                GPUD_IRQ_LATENCY_LIMIT_NS - 1);
    }
    error = stop_vc4();
    check("unbind vc4", !error, "result=%d expected=0", error);
    check("no hardware bridge errors", !selftest_counters().memory_errors && !selftest_counters().interrupt_errors && !selftest_counters().scheduling_errors,
        "memory_errors=%u interrupt_errors=%u policy_errors=%u expected=0,0,0", selftest_counters().memory_errors, selftest_counters().interrupt_errors, selftest_counters().scheduling_errors);
    resource_check(&before);
    pr_info("selftest-vc4: %u passed, %u failed\n", test.passed, test.failed);
    return test.failed ? 1 : 0;
}
