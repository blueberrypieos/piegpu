# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The Blueberry Pie OS Authors
CORE_LKPI_SRCS := $(addprefix linuxkpi/,lkpi_alloc.c lkpi_core.c lkpi_device.c lkpi_dma.c \
    lkpi_file.c lkpi_lock.c lkpi_misc.c lkpi_of.c lkpi_printk.c lkpi_rcu.c lkpi_sched.c \
    lkpi_string.c lkpi_timer.c lkpi_workqueue.c lkpi_xarray.c lkpi_irq.c lkpi_clk.c \
    lkpi_firmware.c lkpi_reset.c lkpi_rpi_pm.c lkpi_gpu_surface.c) \
    tests/lkpi.c daemon/dt.c daemon/gpu_backend.c
CORE_DARWIN_SRCS := linuxkpi/darwin_base.c linuxkpi/darwin_iokit.c daemon/piegpu_core.c
CORE_LINUX_SRCS := \
	$(addprefix drivers/dma-buf/,dma-buf.c dma-fence-array.c dma-fence-chain.c \
		dma-fence-unwrap.c dma-fence.c dma-resv.c sync_file.c) \
	$(addprefix drivers/gpu/drm/,drm_atomic.c drm_atomic_helper.c \
		drm_atomic_state_helper.c drm_atomic_uapi.c drm_auth.c drm_blend.c \
		drm_bridge.c drm_bridge_helper.c drm_cache.c drm_color_mgmt.c \
		drm_connector.c drm_crtc.c drm_crtc_helper.c drm_damage_helper.c \
		drm_displayid.c drm_drv.c drm_dumb_buffers.c drm_edid.c drm_eld.c \
		drm_encoder.c drm_file.c drm_format_helper.c drm_fourcc.c \
		drm_framebuffer.c drm_gem.c drm_gem_atomic_helper.c drm_gem_dma_helper.c \
		drm_gem_framebuffer_helper.c drm_ioctl.c drm_kms_helper_common.c \
		drm_lease.c drm_managed.c drm_mm.c drm_mode_config.c drm_mode_object.c \
		drm_modes.c drm_modeset_helper.c drm_modeset_lock.c drm_plane.c \
		drm_plane_helper.c drm_prime.c drm_print.c drm_probe_helper.c \
		drm_property.c drm_rect.c drm_self_refresh_helper.c drm_syncobj.c \
		drm_vblank.c drm_vblank_work.c drm_vma_manager.c drm_writeback.c) \
	$(addprefix drivers/gpu/drm/,drm_client.c drm_client_event.c drm_client_modeset.c \
		drm_gem_shmem_helper.c drm_simple_kms_helper.c) \
	$(addprefix drivers/gpu/drm/scheduler/,sched_entity.c sched_fence.c sched_main.c) \
	$(addprefix lib/,ctype.c list_sort.c rbtree.c sort.c) drivers/video/hdmi.c

VC4_LKPI_SRCS := linuxkpi/lkpi_vc4.c linuxkpi/lkpi_console.c linuxkpi/lkpi_i2c.c daemon/display_backend.c tests/vc4.c
VC4_DARWIN_SRCS := daemon/bundle_vc4.c
VC4_LINUX_SRCS := \
	$(addprefix drivers/gpu/drm/display/,drm_hdmi_helper.c drm_hdmi_state_helper.c drm_scdc_helper.c) \
	$(addprefix drivers/gpu/drm/vc4/,vc4_crtc.c vc4_drv.c vc4_hdmi.c vc4_hdmi_phy.c \
		vc4_hvs.c vc4_kms.c vc4_kms_only.c vc4_plane.c vc4_txp.c) \
	drivers/gpu/drm/drm_fb_dma_helper.c drivers/base/component.c drivers/clk/bcm/clk-bcm2711-dvp.c \
	drivers/i2c/busses/i2c-brcmstb.c drivers/reset/reset-simple.c

V3D_LKPI_SRCS := daemon/v3d_hooks.c
V3D_DARWIN_SRCS := daemon/bundle_v3d.c
V3D_LINUX_SRCS := $(addprefix drivers/gpu/drm/v3d/,v3d_bo.c v3d_drv.c v3d_fence.c v3d_gem.c v3d_gemfs.c \
	v3d_irq.c v3d_mmu.c v3d_perfmon.c v3d_power.c v3d_sched.c v3d_submit.c)

PANFROST_LKPI_SRCS := linuxkpi/lkpi_panfrost.c linuxkpi/lkpi_panfrost_heap.c linuxkpi/lkpi_regulator.c \
	daemon/panfrost_backend.c
PANFROST_DARWIN_SRCS := daemon/bundle_panfrost.c
PANFROST_LINUX_SRCS := drivers/iommu/io-pgtable-arm.c \
	$(addprefix drivers/gpu/drm/panfrost/,panfrost_drv.c panfrost_device.c panfrost_gpu.c \
		panfrost_job.c panfrost_gem.c panfrost_mmu.c pie_panfrost.c)

ADRENO_LKPI_SRCS := linuxkpi/lkpi_adreno.c linuxkpi/lkpi_adreno_maps.c linuxkpi/lkpi_opp.c linuxkpi/lkpi_panfrost.c linuxkpi/lkpi_regulator.c \
	daemon/adreno_backend.c
ADRENO_DARWIN_SRCS := daemon/bundle_adreno.c linuxkpi/darwin_adreno.c
ADRENO_LINUX_SRCS := drivers/iommu/io-pgtable-arm.c \
	$(addprefix drivers/gpu/drm/,drm_exec.c drm_gpuvm.c) \
	$(addprefix drivers/gpu/drm/msm/,msm_drv.c msm_fence.c msm_gem.c msm_gem_prime.c msm_gem_submit.c \
		msm_gem_vma.c msm_gpu.c msm_io_utils.c msm_iommu.c msm_ringbuffer.c msm_submitqueue.c \
		msm_syncobj.c pie_adreno.c) \
	$(addprefix drivers/gpu/drm/msm/adreno/,a6xx_catalog.c a6xx_gmu.c a6xx_gpu.c a6xx_hfi.c \
		a6xx_preempt.c adreno_device.c adreno_gpu.c)

GPUD_LKPI_SRCS := $(sort $(CORE_LKPI_SRCS) $(VC4_LKPI_SRCS) $(V3D_LKPI_SRCS) $(PANFROST_LKPI_SRCS) $(ADRENO_LKPI_SRCS))
GPUD_DARWIN_SRCS := $(sort $(CORE_DARWIN_SRCS) $(VC4_DARWIN_SRCS) $(V3D_DARWIN_SRCS) $(PANFROST_DARWIN_SRCS) $(ADRENO_DARWIN_SRCS))
GPUD_LINUX_SRCS := $(sort $(CORE_LINUX_SRCS) $(VC4_LINUX_SRCS) $(V3D_LINUX_SRCS) $(PANFROST_LINUX_SRCS) $(ADRENO_LINUX_SRCS))

MSM_REGISTERS := $(TREE)/drivers/gpu/drm/msm/registers
ADRENO_REGISTERS := a6xx a6xx_descriptors a6xx_enums a6xx_gmu a6xx_perfcntrs a7xx_enums a7xx_perfcntrs \
	adreno_common adreno_pm4
ADRENO_HEADERS := $(addprefix $(TREE)/adreno-registers/,$(addsuffix .xml.h,$(ADRENO_REGISTERS)))

GPUD_PATCHES := $(sort $(wildcard patches/linux/*.patch))
GPUD_LINUX_FLAGS = -nostdinc -isystem $(RESOURCE)/include -DPIEDRM=1 \
    -D__KERNEL__ -DGPUD_NO_MACH_MESSAGES -DPIEDRM_PAGE_SHIFT=14 -DKBUILD_MODNAME='"pie-gpud"' \
    -Ilinuxkpi/include -Ilinuxkpi/stdinc -I$(TREE)/drivers/gpu/drm -I$(TREE)/drivers/gpu/drm/v3d -I$(TREE)/include -I$(TREE)/include/uapi -Iinclude -I$(BUILD)/include \
    -idirafter $(TREE)/include/uapi/drm -include lkpi/prelude.h \
    -ffreestanding -fno-builtin -fno-strict-aliasing -fno-delete-null-pointer-checks \
    -fno-strict-overflow -fno-stack-protector -Wno-everything \
    -Werror=implicit-function-declaration -Werror=incompatible-pointer-types \
    -Werror=int-conversion -Werror=return-type -Werror=implicit-int \
    -I$(TREE)/drivers/gpu/drm/panfrost
ADRENO_FLAGS = -I$(TREE)/drivers/gpu/drm/msm -I$(TREE)/drivers/gpu/drm/msm/adreno -I$(TREE)/adreno-registers
