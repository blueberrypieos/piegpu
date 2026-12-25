/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <errno.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <crt_externs.h>
#include <mach-o/dyld.h>
#include <PIEGfx.h>
#include "gpud.h"
#include "piegpu_bundle.h"

_Static_assert(PIEGPU_TARGET_REACH_VERIFIED == kPIEGfxTargetReachVerified, "target flag");
_Static_assert(PIEGPU_TARGET_HVS == kPIEGfxTargetHVS, "display target");
int piegpu_target_ready(unsigned int target)
{
    const unsigned int ready = kPIEGfxTargetAvailable | kPIEGfxTargetRetirementReady;
    struct gpud_target_info info;
    return !gpud_platform_target(target, &info) && (info.flags & ready) == ready;
}
static int usage(const char *driver, const struct piegpu_command *extra)
{
    if (extra) fprintf(stderr, "usage: pie-gpud driver %s selftest-lkpi|dt|%s [SECONDS]\n", driver, extra->name);
    else fprintf(stderr, "usage: pie-gpud driver %s selftest-lkpi|dt\n", driver);
    return 64;
}
static int arguments(const char *driver, const struct piegpu_command *extra, int argc, char **argv, unsigned int *seconds)
{
    const char *name = argv[0];
    *seconds = 10;
    if (extra && argc == 2 && !strcmp(name, extra->name)) {
        char *end;
        errno = 0;
        unsigned long value = strtoul(argv[1], &end, 10);
        if (errno || !argv[1][0] || *end || value < 1 || value > 3600) {
            fprintf(stderr, "pie-gpud: duration=%s expected integer 1..3600 seconds\n", argv[1]);
            return 64;
        }
        *seconds = (unsigned int)value;
        return 0;
    }
    if (argc != 1 || (strcmp(name, "selftest-lkpi") && strcmp(name, "dt") && (!extra || strcmp(name, extra->name))))
        return usage(driver, extra);
    return 0;
}
int piegpu_command_check(const char *driver, const struct piegpu_command *extra, int argc, char **argv)
{
    unsigned int seconds;
    return arguments(driver, extra, argc, argv, &seconds);
}
static int host_selftest(const char *name)
{
    char path[1024];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size)) return 1;
    char program[] = "pie-gpud", *argv[] = { program, (char *)name, NULL };
    pid_t child;
    int error = posix_spawn(&child, path, NULL, NULL, argv, *_NSGetEnviron());
    if (error) {
        fprintf(stderr, "pie-gpud: %s not started errno=%d\n", name, error);
        return 1;
    }
    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) return 1;
    }
    return !WIFEXITED(status) || WEXITSTATUS(status);
}
int piegpu_command(const char *driver, const struct piegpu_command *extra, int argc, char **argv)
{
    unsigned int seconds;
    const char *name = argv[0];
    int status = arguments(driver, extra, argc, argv, &seconds);
    if (status) return status;
    int host = 0;
    if (!strcmp(name, "selftest-lkpi")) host = host_selftest("selftest-shutdown") | host_selftest("selftest-queue");
    if (piegpu_runtime_start(PIEGPU_USER_COMMAND)) {
        fprintf(stderr, "pie-gpud: LinuxKPI start failed\n");
        return 1;
    }
    status = extra && !strcmp(name, extra->name) ? extra->run(seconds) :
        !strcmp(name, "selftest-lkpi") ? gpud_selftest_lkpi() : gpud_dt();
    if (piegpu_runtime_stop(PIEGPU_USER_COMMAND)) {
        fprintf(stderr, "pie-gpud: LinuxKPI did not stop cleanly\n");
        status = 1;
    }
    return status || host;
}
