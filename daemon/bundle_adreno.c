/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <errno.h>
#include <string.h>
#include <PIEGfx.h>
#include "lkpi/darwin.h"
#include "gpud.h"
#include "gpud_gpu_backend.h"
#include "gpud_gpu_lifecycle.h"
#include "gpud_gpu_suspend.h"
#include "piegpu_adreno.h"
#include "piegpu_bundle.h"

#define NAME "piegpu-adreno"
static int probe(unsigned int role)
{
    if (role != GPUD_DRIVER_ROLE_GPU || !piegpu_target_ready(kPIEGfxTargetAdreno)) return 0;
    void *root = lkpi_darwin_of_root();
    if (!root) return 0;
    int found = 0, length;
    const void *data;
    char name[256];
    for (int i = 0; !lkpi_darwin_of_prop(root, i, name, sizeof(name), &data, &length); i++) {
        if (strcmp(name, "compatible")) continue;
        for (int offset = 0; offset < length;) {
            const char *item = (const char *)data + offset;
            size_t size = strnlen(item, length - offset);
            if (size == (size_t)(length - offset)) break;
            if (!strcmp(item, "qcom,sm8250")) { found = 1; break; }
            offset += (int)size + 1;
        }
        break;
    }
    lkpi_darwin_of_put(root);
    return found;
}
static int gpu_info(struct gpud_driver_gpu_info *info)
{
    memset(info, 0, sizeof(*info));
    info->target = kPIEGfxTargetAdreno;
    if (!probe(GPUD_DRIVER_ROLE_GPU)) return -ENODEV;
    piegpu_gpu_use_adreno(&gpud_adreno_ops);
    info->backend.driver = GPUD_GPU_DRIVER_VENDOR;
    info->backend.major = 1;
    return 0;
}
static int zero(const void *data, size_t size)
{
    const unsigned char *byte = data;
    while (size--) if (*byte++) return 0;
    return 1;
}
#define ARGS_ZERO_AFTER(call, type) \
    zero((call)->args.bytes + sizeof(type), sizeof((call)->args) - sizeof(type))
static int private_check(const struct gpud_gpu_call *call)
{
    if (call->flags) return GPUD_GPU_INVALID;
    if (call->opcode == PIEGPU_ADRENO_SUBMIT) {
        struct piegpu_adreno_submit submit;
        memcpy(&submit, &call->args, sizeof(submit));
        if (submit.command_count > PIEGPU_ADRENO_MAX_COMMANDS) return GPUD_GPU_BIG;
        if (!submit.command_count || submit.reserved || !ARGS_ZERO_AFTER(call, submit) ||
            call->blob_size != submit.command_count * sizeof(struct piegpu_adreno_command)) return GPUD_GPU_INVALID;
        return GPUD_GPU_OK;
    }
    if (call->opcode == PIEGPU_ADRENO_GET_PARAM) {
        struct piegpu_adreno_get_param query;
        memcpy(&query, &call->args, sizeof(query));
        return query.reserved || query.value || !ARGS_ZERO_AFTER(call, query) || call->bo_count || call->blob_size ||
            call->in_fence_count || call->out_fence_count || call->cookie ? GPUD_GPU_INVALID : GPUD_GPU_OK;
    }
    return GPUD_GPU_NOTSUP;
}
static int runtime_start(void) { return piegpu_runtime_start(PIEGPU_USER_ADRENO); }
static int runtime_stop(void) { return piegpu_runtime_stop(PIEGPU_USER_ADRENO); }
static int graphics_start(void) { return piegpu_graphics_start(PIEGPU_USER_ADRENO); }
static int graphics_stop(void) { return piegpu_graphics_stop(PIEGPU_USER_ADRENO); }
static int command_check(int argc, char **argv) { return piegpu_command_check(NAME, NULL, argc, argv); }
static int command(int argc, char **argv) { return piegpu_command(NAME, NULL, argc, argv); }

static const struct gpud_driver_gpu gpu = { PIEGPU_GPU_CALLS(gpu_info), .private_check = private_check };
static const struct gpud_driver driver = {
    .abi = GPUD_DRIVER_ABI_VERSION, .size = sizeof(struct gpud_driver), .name = NAME,
    .roles = GPUD_DRIVER_ROLE_GPU, .priority = 0, .probe = probe,
    .runtime_start = runtime_start, .runtime_stop = runtime_stop,
    .graphics_start = graphics_start, .graphics_stop = graphics_stop,
    .graphics_ready = gpud_graphics_ready, .thread_exit = lkpi_darwin_thread_done, .error = lkpi_errno_to_bsd,
    .command = command, .gpu = &gpu, .command_check = command_check, .group = PIEGPU_GROUP,
    .minor = GPUD_DRIVER_ABI_MINOR,
};

const struct gpud_driver *gpud_driver_entry(unsigned int abi)
{
    return abi == GPUD_DRIVER_ABI_VERSION ? &driver : NULL;
}
