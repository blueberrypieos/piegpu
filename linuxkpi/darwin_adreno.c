/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "lkpi/darwin.h"
#include "lkpi/adreno.h"

#define FIRMWARE_DIRECTORY "/usr/share/firmware/"
#define FIRMWARE_LIMIT (4U << 20)

#define ZAP_SHADER "qcom/sm8250/a650_zap.mbn"

_Static_assert((int)LKPI_ADRENO_DRIVER == (int)GPUD_GPU_TABLE_DRIVER &&
    (int)LKPI_ADRENO_CLIENT == (int)GPUD_GPU_TABLE_CLIENT &&
    (int)LKPI_ADRENO_GMU == (int)GPUD_GPU_TABLE_GMU, "address space numbers");

int lkpi_adreno_ready(void)
{
    struct gpud_gpu_hardware hardware;
    int error = gpud_platform_gpu_hardware(&hardware);
    if (!error && hardware.firmware == GPUD_GPU_FIRMWARE_REFUSED) error = -EPERM;
    return lkpi_errno_from_bsd(error);
}
int lkpi_adreno_zap_start(void)
{
    struct gpud_gpu_hardware hardware;
    int error = gpud_platform_gpu_hardware(&hardware);
    if (error) return lkpi_errno_from_bsd(error);
    if (hardware.firmware == GPUD_GPU_FIRMWARE_ACTIVE) return 0;
    if (hardware.firmware != GPUD_GPU_FIRMWARE_NONE) return lkpi_errno_from_bsd(-EPERM);
    void *image;
    unsigned long size;
    error = lkpi_adreno_firmware(ZAP_SHADER, &image, &size);
    if (error) {
        fprintf(stderr, "pie-gpud: zap shader " FIRMWARE_DIRECTORY ZAP_SHADER " result=%d\n", error);
        return error;
    }
    error = gpud_platform_gpu_firmware(image, size);
    lkpi_darwin_free(image, size);
    return lkpi_errno_from_bsd(error);
}
void lkpi_adreno_report_fault(void)
{
    static unsigned int reported;
    struct gpud_gpu_hardware hardware;
    if (gpud_platform_gpu_hardware(&hardware)) return;
    if (__atomic_exchange_n(&reported, hardware.fault_count, __ATOMIC_RELAXED) == hardware.fault_count) return;
    fprintf(stderr, "pie-gpud: Adreno translation faults=%u source=%u status=%#x address=%#llx syndrome=%#x stream=%#x table=%#llx\n",
        hardware.fault_count, hardware.fault_source, hardware.fault_status, (unsigned long long)hardware.fault_address,
        hardware.fault_syndrome, hardware.fault_stream, (unsigned long long)hardware.fault_table);
}
int lkpi_adreno_power(int on)
{
    return lkpi_errno_from_bsd(gpud_platform_gpu_power(on ? GPUD_POWER_ON : GPUD_POWER_OFF, NULL));
}
int lkpi_adreno_table_set(enum lkpi_adreno_space space, unsigned long long table)
{
    return lkpi_errno_from_bsd(gpud_platform_gpu_table_set(space, table));
}
int lkpi_adreno_table_flush(enum lkpi_adreno_space space)
{
    return lkpi_errno_from_bsd(gpud_platform_gpu_table_flush(space));
}

static int name_valid(const char *name)
{
    if (!name || !*name || *name == '/') return 0;
    for (const char *part = name; part; part = strchr(part, '/')) {
        if (*part == '/') part++;
        if (!*part || *part == '/' || *part == '.') return 0;
    }
    return 1;
}
static int read_all(int file, char *data, size_t size)
{
    for (size_t done = 0; done < size;) {
        ssize_t count = read(file, data + done, size - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return count ? -errno : -EIO;
        done += (size_t)count;
    }
    return 0;
}
int lkpi_adreno_firmware(const char *name, void **data, unsigned long *size)
{
    char path[256];
    struct stat status;
    *data = NULL;
    *size = 0;
    if (!name_valid(name)) return lkpi_errno_from_bsd(-EINVAL);
    int length = snprintf(path, sizeof(path), FIRMWARE_DIRECTORY "%s", name);
    if (length < 0 || (size_t)length >= sizeof(path)) return lkpi_errno_from_bsd(-ENAMETOOLONG);
    int file = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (file < 0) return lkpi_errno_from_bsd(-errno);
    int error = 0;
    void *memory = NULL;
    if (fstat(file, &status)) error = -errno;
    else if (!S_ISREG(status.st_mode) || status.st_size <= 0) error = -EINVAL;
    else if (status.st_size > (off_t)FIRMWARE_LIMIT) error = -EFBIG;
    else if (!(memory = lkpi_darwin_malloc((lkpi_size_t)status.st_size, 0))) error = -ENOMEM;
    else error = read_all(file, memory, (size_t)status.st_size);
    close(file);
    if (error) {
        if (memory) lkpi_darwin_free(memory, (lkpi_size_t)status.st_size);
        return lkpi_errno_from_bsd(error);
    }
    *data = memory;
    *size = (unsigned long)status.st_size;
    return 0;
}
