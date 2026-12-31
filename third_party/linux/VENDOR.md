<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The Blueberry Pie OS Authors -->
<!-- Modified 2026-11-28: Refresh the snapshot manifest and applied patch descriptions. -->
# Linux sources for PIE

The upstream snapshot is https://github.com/raspberrypi/linux at commit
95b85bebbedcaedfa7ca79116ed38b7376fba412. The 308 upstream files retain
their original paths, SPDX lines and notices. This manifest describes the
PIE build.

## Contents and assembly

The snapshot contains the DRM core, KMS and GEM helpers, the DRM client,
simpledrm, vc4 display support and V3D. It includes HDMI and SCDC helpers,
HDMI DDC I2C, DVP clocks and resets, the component framework, DMA buffers,
fences, reservation objects and the GPU scheduler. Generic headers and
library code support these subsystems. V3D sysfs and debugfs sources are
not included. Tracepoint declarations are retained and compiled out.

`sources.mk` lists the compiled Linux files in `GPUD_LINUX_SRCS`. The build uses
the LinuxKPI headers first, followed by the snapshot's subsystem and UAPI
headers. Linux and LinuxKPI objects use isolated headers and 16K logical
pages. The Darwin runtime is built separately against the PIE SDK.

The Makefile copies this directory to `$(O)/build/linux.new`. It applies every
patch in `../../patches/linux` with `patch -p1`, in sorted filename order from
`GPUD_PATCHES`. It then renames the prepared copy to `$(O)/build/linux`.
`O` defaults to the source directory. The original source files are not edited.
Files created by patches, such as `drivers/gpu/drm/vc4/vc4_kms_only.c`, belong to the
prepared tree and are not listed in the upstream inventory below.

## Applied patches

- `0001-simpledrm-dma-helpers.patch`: Use DMA GEM helpers with CPU mappings
  instead of shmem for simpledrm. Its shadow plane and tests need direct
  access to DMA buffers.
- `0002-vc4-hdmi-no-audio-no-cec.patch`: Compile HDMI audio and CEC code only
  when their feature options are enabled. PIE omits these features and
  their subsystem headers.
- `0003-vc4-kms-only.patch`: Supply callbacks for the excluded vc4 render
  engine and outputs, use the supplied DRM device at HVS unbind, and skip
  planes for absent TXP CRTCs. This supports the process display backends.
- `0004-v3d-piedrm.patch`: Guard V3D interrupts and MMU access by power state,
  enable interrupts after core discovery, and drain jobs before quiescing.
  Stub sysfs setup and preserve power at remove to operate without runtime PM.
- `0005-drm-pie.patch`: Expose drm_gem_prime_dmabuf_to_handle for importing a
  retained DMA buffer into a DRM file. The GPU service uses it to import
  IOSurfaces without file descriptors.
- `0006-v3d-imported-bos.patch`: Map imported buffers through their exporters
  for CPU jobs and propagate mapping errors. Leave exporter scatterlists
  owned by the exporter when import fails.
- `0007-v3d-file-priv-refs.patch`: Reference-count the V3D file state until
  its last job is freed. Jobs can still update statistics after session close.
- `0008-v3d-submit-hardening.patch`: Fix CPU-job cleanup, buffer bounds and
  alignment, submission dependencies and performance-monitor lifetimes.
  Native handlers still need these checks for in-process requests.
- `0009-vc4-hdmi-scrambling-work.patch`: Disable scrambling work before the
  HDMI encoder is released and cancel it even when already running. This
  prevents delayed work from requeueing or using released encoder state.
- `0010-vc4-unbind-shutdown-first.patch`: Shut down outputs before unplugging
  the DRM device. The disable callbacks must still be able to access it.
- `0011-vc4-hvs-stop-fifo-check.patch`: Check the HVS FIFO before and after
  channel reset. Some channels lose their empty flag during a successful reset.
- `0012-vc4-txp-writeback.patch`: Default to BCM2711 TXP matching and make
  BCM2712 MOP matches opt-in. The process selects TXP-only matching to keep
  unsupported MOP components out of display binding.
- `0013-vc4-hvs-underrun-count.patch`: Count masked HVS underruns and clear
  inherited flags during setup. Masked interrupts must not hide the underruns
  observed by the handler.
- `0014-vc4-fewer-clock-requests.patch`: Cache minimum clock requests and
  apply the 500 MHz floor only for modesets on BCM2711. Steady page flips
  avoid redundant firmware mailbox calls.
- `0015-vc4-commits-per-channel.patch`: Wait only for the affected HVS
  channels unless a commit changes shared state. Track shared commits so
  independent outputs can flip without overtaking modesets or clock changes.
- `0016-vc4-hdmi-edid-retry.patch`: Retry EDID reads while a connected sink
  has not supplied one and notify clients when it succeeds. This recovers
  full modes without requiring another cable event.
- `0017-process-ioctls.patch`: Route descriptor and lease-creation ioctls to
  gpud_no_descriptors_ioctl and report zero PRIME descriptor capability.
  Clients exchange surfaces and timeline ports through the Mach services.
- `0018-vc4-console-handoff.patch`: Preserve verified console scan-out at
  teardown while quiescing interrupts and work before freeing display state.
  PIEGfx owns the retained storage and snapshot.
- `0019-console-canvas.patch`: Use the full retained console canvas when
  no output spans both maximum dimensions. Snapshot verification then covers
  displays with different orientations.
- `0020-vc4-unbind-cleanup.patch`: Stop vblank activity and cancel queued
  display-list cleanup at unbind. Release stale list metadata before its
  owning HVS state is freed.
- `0021-vc4-probe-output.patch`: Remove firmware configuration advice from
  HDMI mode probing. That advice does not describe PIE's display setup.
- `0022-client-mode-order.patch`: Use the probe order for the DRM client's
  fallback mode. Fallback selection should follow the sink's order within
  the requested size limits.
- `0023-drm-modes-probe-order.patch`: Record the probe order of each
  connector mode, and keep the earliest order when modes merge.
- `0024-probe-rejected-preferred-mode.patch`: Log a preferred mode that the
  probe rejects, with its status.
- `0025-vc4-incoming-lists.patch`: Reserve active and pending inherited HVS
  display lists during binding. New allocations must not overwrite lists
  that hardware may still read.
- `0026-vc4-finish-takeover.patch`: Stop inherited channels that no active
  CRTC claims after client modeset retirement. This finishes takeover
  without leaving unused scan-out running.
- `0027-vc4-hvs-handle-cleanup.patch`: Release HVS LBM handles and BCM2712
  UPM allocation state at unbind. These allocators must not retain storage
  across display teardown.
- `0028-vc4-inherited-pipeline.patch`: Stop inherited pixel valves and verify
  they are disabled before initializing HVS routing and composition buffers.
  Binding fails when the inherited pipeline cannot be stopped safely.
- `0029-vc4-firmware-display-notify.patch`: Omit the optional firmware
  display-driver notification. PIEGfx owns console handoff.
- `0030-vc4-abandoned-flip-cleanup.patch`: Cancel pending flip events without
  signaling hardware retirement and reject invalid inherited encoders.
  Teardown and event replacement must not turn abandonment into completion.
- `0031-dvp-clock-provider-cleanup.patch`: Unregister the DVP clock provider
  before releasing its data. Later lookups must not reach freed provider state.
- `0032-vc4-hvs-interrupt-causes.patch`: Mask inherited HVS interrupt sources,
  acknowledge the scaler cause and record interrupt diagnostics. This exposes
  unexpected causes and prevents unused sources from remaining enabled.
- `0033-vc4-hvs-eof-gating.patch`: Enable HVS channel interrupts only while
  EOF retirement is armed. Idle channels should not generate unused interrupts.
- `0034-vc4-dlist-allocation-failure.patch`: Return display-list allocation
  failures without reclaiming unretired lists. Allocation pressure cannot
  justify freeing lists that hardware may still read.
- `0035-vc4-hvs-channel-ack.patch`: Acknowledge latched channel flags and
  count short-frame interrupts with atomic statistics. The handler must clear
  every observed cause and expose counters to the display checks.
- `0036-v3d-cpu-surface-access.patch`: Reference-count imported CPU mappings
  and unmap after the last job releases them. Exporter access must be balanced
  at job boundaries rather than deferred until buffer destruction.
- `0037-v3d-unbind-clock.patch`: Balance the V3D clock reference at remove
  and failed probe. Kernel power control must not inherit an active native
  clock reference.
- `0038-vc4-optional-clocks.patch`: Request HDMI audio and CEC clocks only
  when those features are enabled. Display-only binding must not depend on
  clocks for omitted features.
- `0039-vc4-incoming-list-bounds.patch`: Bound inherited list discovery by
  available SRAM and reserve unrecognized tails. Malformed lists must not
  cause out-of-range reads or allow unsafe reuse.
- `0040-v3d-verified-mmu.patch`: Check DMA segments and PTE ownership before
  publishing mappings and verify MMU flush completion before queue submission.
  GPU backing must stay owned until those checks succeed.
- `0041-v3d-verified-cache-drain.patch`: Serialize the complete TMU and L2
  cache drain and stop on failed completion. Backing cannot be released while
  GPU cache writes may still be outstanding.
- `0042-vc4-deferred-hotplug.patch`: Defer HDMI hotplug probing and remove
  duplicate EDID transactions. The interrupt receiver must remain available
  while connector work runs.
- `0043-v3d-dma-reach.patch`: Enforce the reported GPU DMA reach for imports,
  page tables and scratch storage, and verify PTE address round-trips.
  Reject addresses that the hardware or PTE encoding cannot represent.
- `0044-vc4-hpd-storms.patch`: Debounce HPD, quarantine storms and give each
  HDMI output its own work queue. Repeated events on one output must not
  monopolize probing or block another output.
- `0045-v3d-retire-memory-before-release.patch`: Retain GPU backing until
  cache drain, MMU disable and power retirement are verified. Pause and restore
  performance counters across native power transitions.
- `0046-v3d-check-sms-reset-and-trace-resume.patch`: Stop MMU restoration
  after SMS reset failure and trace cache, MMU and resume phases. Failed
  reset must not be treated as safe hardware initialization.
- `0047-v3d-join-timeout-recovery-before-retirement.patch`: Join timeout
  recovery and require empty native queues before MMU retirement. Recovery
  workers must not race power changes or backing release.
- `0048-v3d-return-teardown-errors-without-clearing-roots.patch`: Return
  checked GPU teardown and I/O errors while balancing locks and clocks.
  Preserve backing and leave MMU address registers intact at this stage
  so failure does not claim retirement.
- `0049-v3d-clear-mmu-roots-before-retirement.patch`: Clear both MMU roots
  and verify their read-back before publishing the disabled state. Backing
  retirement requires proof that hardware no longer names it.
- `0050-v3d-defer-global-perfmon-while-suspended.patch`: Defer global counter
  programming while V3D is suspended. Metadata updates must not access
  unpowered registers.
- `0051-v3d-publish-armed-jobs-before-completion.patch`: Publish initialized
  V3D jobs under the completion lock and retain job and fence references
  while signaling. Completion must not observe partially armed or freed jobs.
- `0052-v3d-disable-timeouts-without-handlers.patch`: Disable scheduler
  timeouts for CPU and cache-clean queues without recovery callbacks.
  Keep hardware queue deadlines without risking a NULL callback.
- `0053-v3d-retain-clocks-during-collection.patch`: Keep the native clock
  active during bounded backing collection and restore MMU, interrupts and
  counters afterwards. Collection must not require a power cycle.
- `0054-v3d-session-cancellation.patch`: Keep cancellation state with the
  session file until all jobs retire and check it before native workloads
  start. Cache-clean jobs still drain before reporting cancellation.
- `0055-cached-private-page-tables.patch`: Publish retained page tables with
  arithmetic address translation. The process has no kernel linear map.
- `0056-panfrost-imports-and-heaps.patch`: Import explicit permissions and
  keep sparse heap backing. Imported buffers carry their own access flags.
- `0057-panfrost-kernel-power.patch`: Keep native GPU power management
  through kernel operations, and return power-on and reset timeouts.
- `0058-panfrost-process-device.patch`: Bind process render files and
  explicit session budgets before page tables are allocated.
- `0059-panfrost-process-glue.patch`: Keep process-facing native operations
  inside the driver.
- `0060-panfrost-scheduler-lifecycle.patch`: Fail cancelled jobs and pass
  runtime power and reset failures to the jobs they stop.
- `0061-panfrost-session-page-tables.patch`: Keep page-table pools and
  mapping errors within their session.
- `0062-prime-import-flags.patch`: Forward explicit permissions through PRIME
  importer callbacks.
- `0063-v3d-target-dma-reach.patch`: Admit native DMA from the measured
  target mask.
- `0064-panfrost-session-error-publication.patch`: Publish mapping failures to
  the owning session before reporting them.
- `0065-panfrost-checked-table-publication.patch`: Fail only the owning MMU
  when cached table publication fails.
- `0066-v3d-failed-reset-containment.patch`: Pass reset failures on and finish
  queued jobs without hardware retries.
- `0067-vc4-gen6-incoming-records.patch`: Walk inactive Gen6 records and bound
  incoming display list reservations.
- `0068-panfrost-managed-platform-resources.patch`: Read managed GPU clocks and
  fixed supplies without platform register access.
- `0069-panfrost-address-space-reach.patch`: Record which sessions map each GPU
  object, so Mali storage can be released per address space.
- `0070-vc4-hdmi-wifi-coexistence.patch`: Lower the TMDS character rate out of
  WiFi channel 1 in every connector check, and scale the pixel and CRTC
  clocks with it.
- `0071-vc4-gen6-async-address.patch`: Update both Gen6 scan-out address words
  in asynchronous flips.
- `0072-client-full-size-modes.patch`: Read connector modes only in full-size
  client probes.
- `0073-panfrost-system-suspend.patch`: Quiesce Panfrost for a system suspend
  and run its resume path after the wake.
- `0081-vc4-clipped-fetch-bounds.patch`: Round clipped fetches from their
  endpoints on HVS5 and HVS6. Check each linear plane's stride and storage.
  Round line-buffer widths up for narrow video sources.

## Upstream file inventory

The table lists all 287 upstream files. Of these, 108 have no SPDX line.
Their licence annotations come from their notices or the imported manifest's
COPYING fallback. These annotations supply `make check` with a licence
identifier when a file has no SPDX line. debian/copyright has the licence
texts.

GPL-2.0 means GPL-2.0-only, and GPL-2.0+ means GPL-2.0-or-later. The table
retains the original identifiers and no-SPDX annotations that the licence
check reads.

| File | Licence | Used for |
|------|---------|----------|
| `drivers/base/component.c` | GPL-2.0 | the component framework for vc4 devices |
| `drivers/clk/bcm/clk-bcm2711-dvp.c` | GPL-2.0-or-later | the DVP's HDMI clock gates and resets |
| `drivers/dma-buf/dma-buf-sysfs-stats.h` | GPL-2.0-only | dma-buf, fences, reservations, sync_file |
| `drivers/dma-buf/dma-buf.c` | GPL-2.0-only | dma-buf, fences, reservations, sync_file |
| `drivers/dma-buf/dma-fence-array.c` | GPL-2.0-only | dma-buf, fences, reservations, sync_file |
| `drivers/dma-buf/dma-fence-chain.c` | GPL-2.0-only | dma-buf, fences, reservations, sync_file |
| `drivers/dma-buf/dma-fence-unwrap.c` | GPL-2.0-only | dma-buf, fences, reservations, sync_file |
| `drivers/dma-buf/dma-fence.c` | GPL-2.0-only | dma-buf, fences, reservations, sync_file |
| `drivers/dma-buf/dma-resv.c` | MIT | dma-buf, fences, reservations, sync_file |
| `drivers/dma-buf/sync_file.c` | GPL-2.0-only | dma-buf, fences, reservations, sync_file |
| `drivers/gpu/drm/display/drm_hdmi_helper.c` | MIT | HDMI, SCDC and framebuffer helpers for vc4 |
| `drivers/gpu/drm/display/drm_hdmi_state_helper.c` | MIT | HDMI, SCDC and framebuffer helpers for vc4 |
| `drivers/gpu/drm/display/drm_scdc_helper.c` | MIT (its notice; no SPDX line) | HDMI, SCDC and framebuffer helpers for vc4 |
| `drivers/gpu/drm/drm_atomic.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_atomic_helper.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_atomic_state_helper.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_atomic_uapi.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_auth.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_blend.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_bridge.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_bridge_helper.c` | GPL-2.0-or-later | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_cache.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_client.c` | GPL-2.0 or MIT | the DRM client and retained console |
| `drivers/gpu/drm/drm_client_event.c` | GPL-2.0 or MIT | the DRM client and retained console |
| `drivers/gpu/drm/drm_client_modeset.c` | MIT | the DRM client and retained console |
| `drivers/gpu/drm/drm_color_mgmt.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_connector.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_crtc.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_crtc_helper.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_crtc_helper_internal.h` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_crtc_internal.h` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_damage_helper.c` | GPL-2.0 OR MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_displayid.c` | MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_displayid_internal.h` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_drv.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_dumb_buffers.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_edid.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_eld.c` | MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_encoder.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_fb_dma_helper.c` | GPL-2.0-or-later | HDMI, SCDC and framebuffer helpers for vc4 |
| `drivers/gpu/drm/drm_file.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_format_helper.c` | GPL-2.0 or MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_format_internal.h` | GPL-2.0 or MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_fourcc.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_framebuffer.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_gem.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_gem_atomic_helper.c` | GPL-2.0-or-later | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_gem_dma_helper.c` | GPL-2.0-or-later | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_gem_framebuffer_helper.c` | GPL-2.0-or-later | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_gem_shmem_helper.c` | GPL-2.0 | shmem GEM objects for V3D buffers |
| `drivers/gpu/drm/drm_internal.h` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_ioctl.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_kms_helper_common.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_lease.c` | GPL-2.0-or-later | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_managed.c` | GPL-2.0 | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_mm.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_mode_config.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_mode_object.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_modes.c` | X11 (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_modeset_helper.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_modeset_lock.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_plane.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_plane_helper.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_prime.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_print.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_probe_helper.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_property.c` | HPND-sell-variant (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_rect.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_self_refresh_helper.c` | MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_simple_kms_helper.c` | GPL-2.0-or-later | HDMI, SCDC and framebuffer helpers for vc4 |
| `drivers/gpu/drm/drm_syncobj.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_trace.h` | GPL-2.0 | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_vblank.c` | MIT (its notice; no SPDX line) | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_vblank_work.c` | MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_vma_manager.c` | GPL-2.0 OR MIT | DRM core and KMS helpers |
| `drivers/gpu/drm/drm_writeback.c` | GPL-2.0 | DRM core and KMS helpers |
| `drivers/gpu/drm/scheduler/gpu_scheduler_trace.h` | MIT (its notice; no SPDX line) | the DRM GPU scheduler for V3D jobs |
| `drivers/gpu/drm/scheduler/sched_entity.c` | MIT (its notice; no SPDX line) | the DRM GPU scheduler for V3D jobs |
| `drivers/gpu/drm/scheduler/sched_fence.c` | MIT (its notice; no SPDX line) | the DRM GPU scheduler for V3D jobs |
| `drivers/gpu/drm/scheduler/sched_internal.h` | MIT | the DRM GPU scheduler for V3D jobs |
| `drivers/gpu/drm/scheduler/sched_main.c` | MIT (its notice; no SPDX line) | the DRM GPU scheduler for V3D jobs |
| `drivers/gpu/drm/sysfb/drm_sysfb.c` | GPL-2.0-only | simpledrm |
| `drivers/gpu/drm/sysfb/drm_sysfb_helper.h` | GPL-2.0-only | simpledrm |
| `drivers/gpu/drm/sysfb/drm_sysfb_modeset.c` | GPL-2.0-only | simpledrm |
| `drivers/gpu/drm/sysfb/simpledrm.c` | GPL-2.0-only | simpledrm |
| `drivers/gpu/drm/v3d/v3d_bo.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_drv.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_drv.h` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_fence.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_gem.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_gemfs.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_irq.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_mmu.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_perfmon.c` | GPL-2.0 | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_performance_counters.h` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_power.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_regs.h` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_sched.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_submit.c` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/v3d/v3d_trace.h` | GPL-2.0+ | V3D 4.2 and 7.1 GPU support |
| `drivers/gpu/drm/vc4/vc4_crtc.c` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_drv.c` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_drv.h` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_hdmi.c` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_hdmi.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_hdmi_phy.c` | GPL-2.0 | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_hdmi_regs.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_hvs.c` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_kms.c` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_plane.c` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_regs.h` | GPL-2.0-only | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `drivers/gpu/drm/vc4/vc4_txp.c` | GPL-2.0 | TXP writeback and optional MOP support |
| `drivers/i2c/busses/i2c-brcmstb.c` | GPL-2.0-only | the HDMI DDC buses (i2c-brcmstb) |
| `drivers/reset/reset-simple.c` | GPL-2.0-or-later | the DVP's HDMI clock gates and resets |
| `drivers/video/hdmi.c` | MIT (its notice; no SPDX line) | HDMI infoframes (EDID) |
| `include/drm/clients/drm_client_setup.h` | MIT | DRM headers |
| `include/drm/display/drm_dp.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/display/drm_hdmi_audio_helper.h` | MIT | HDMI, SCDC and framebuffer helpers for vc4 |
| `include/drm/display/drm_hdmi_cec_helper.h` | MIT | HDMI, SCDC and framebuffer helpers for vc4 |
| `include/drm/display/drm_hdmi_helper.h` | MIT | HDMI, SCDC and framebuffer helpers for vc4 |
| `include/drm/display/drm_hdmi_state_helper.h` | MIT | HDMI, SCDC and framebuffer helpers for vc4 |
| `include/drm/display/drm_scdc.h` | MIT (its notice; no SPDX line) | HDMI, SCDC and framebuffer helpers for vc4 |
| `include/drm/display/drm_scdc_helper.h` | MIT (its notice; no SPDX line) | HDMI, SCDC and framebuffer helpers for vc4 |
| `include/drm/drm_accel.h` | GPL-2.0 | DRM headers |
| `include/drm/drm_atomic.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_atomic_helper.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_atomic_state_helper.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_atomic_uapi.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_auth.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_blend.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_bridge.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_bridge_helper.h` | GPL-2.0-or-later | DRM headers |
| `include/drm/drm_cache.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_client.h` | GPL-2.0 or MIT | the DRM client and retained console |
| `include/drm/drm_client_event.h` | GPL-2.0 or MIT | DRM headers |
| `include/drm/drm_color_mgmt.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_connector.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_crtc.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_crtc_helper.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_damage_helper.h` | GPL-2.0 OR MIT | DRM headers |
| `include/drm/drm_debugfs.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_debugfs_crc.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_device.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | DRM headers |
| `include/drm/drm_drv.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_edid.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_eld.h` | MIT | DRM headers |
| `include/drm/drm_encoder.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_exec.h` | GPL-2.0 OR MIT | DRM headers |
| `include/drm/drm_fb_dma_helper.h` | GPL-2.0 | HDMI, SCDC and framebuffer helpers for vc4 |
| `include/drm/drm_fbdev_dma.h` | MIT | DRM headers |
| `include/drm/drm_file.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_format_helper.h` | GPL-2.0-or-later | DRM headers |
| `include/drm/drm_fourcc.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_framebuffer.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_gem.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_gem_atomic_helper.h` | GPL-2.0-or-later | DRM headers |
| `include/drm/drm_gem_dma_helper.h` | GPL-2.0 | DRM headers |
| `include/drm/drm_gem_framebuffer_helper.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | DRM headers |
| `include/drm/drm_gem_shmem_helper.h` | GPL-2.0 | shmem GEM objects for V3D buffers |
| `include/drm/drm_gpuvm.h` | GPL-2.0-only OR MIT | DRM headers |
| `include/drm/drm_ioctl.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_lease.h` | GPL-2.0-or-later | DRM headers |
| `include/drm/drm_managed.h` | GPL-2.0 | DRM headers |
| `include/drm/drm_mm.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_mode_config.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_mode_object.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_modes.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_modeset_helper.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_modeset_helper_vtables.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_modeset_lock.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_of.h` | GPL-2.0 | DRM headers |
| `include/drm/drm_panel.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_panic.h` | GPL-2.0 or MIT | DRM headers |
| `include/drm/drm_plane.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_plane_helper.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_prime.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_print.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_privacy_screen_consumer.h` | MIT | DRM headers |
| `include/drm/drm_privacy_screen_machine.h` | MIT | DRM headers |
| `include/drm/drm_probe_helper.h` | GPL-2.0 OR MIT | DRM headers |
| `include/drm/drm_property.h` | HPND-sell-variant (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_rect.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_self_refresh_helper.h` | MIT | DRM headers |
| `include/drm/drm_simple_kms_helper.h` | GPL-2.0-or-later | DRM headers |
| `include/drm/drm_syncobj.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_sysfs.h` | GPL-2.0 | DRM headers |
| `include/drm/drm_util.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_utils.h` | MIT | DRM headers |
| `include/drm/drm_vblank.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_vblank_work.h` | MIT | DRM headers |
| `include/drm/drm_vma_manager.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/drm/drm_writeback.h` | GPL-2.0 | DRM headers |
| `include/drm/gpu_scheduler.h` | MIT (its notice; no SPDX line) | the DRM GPU scheduler for V3D jobs |
| `include/drm/spsc_queue.h` | MIT (its notice; no SPDX line) | the DRM GPU scheduler for V3D jobs |
| `include/linux/align.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/args.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/array_size.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/average.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/bitfield.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/bits.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/build_bug.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/cleanup.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/component.h` | GPL-2.0 | the component framework for vc4 devices |
| `include/linux/const.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | generic kernel headers the LinuxKPI does not replace |
| `include/linux/container_of.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/ctype.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/dma-buf.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/dma-fence-array.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/dma-fence-chain.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/dma-fence-unwrap.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/dma-fence.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/dma-resv.h` | MIT (its notice; no SPDX line) | generic kernel headers the LinuxKPI does not replace |
| `include/linux/err.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/errno.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/hash.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | generic kernel headers the LinuxKPI does not replace |
| `include/linux/hdmi.h` | MIT (its notice; no SPDX line) | generic kernel headers the LinuxKPI does not replace |
| `include/linux/instruction_pointer.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/interval_tree_generic.h` | GPL-2.0-or-later | generic kernel headers the LinuxKPI does not replace |
| `include/linux/iosys-map.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/kstrtox.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/limits.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/list.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/list_sort.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/llist.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/linux/log2.h` | GPL-2.0-or-later | generic kernel headers the LinuxKPI does not replace |
| `include/linux/math.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/math64.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/minmax.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/overflow.h` | GPL-2.0 OR MIT | generic kernel headers the LinuxKPI does not replace |
| `include/linux/panic.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/platform_data/simplefb.h` | GPL-2.0-or-later | generic kernel headers the LinuxKPI does not replace |
| `include/linux/poison.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/rational.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/rbtree.h` | GPL-2.0-or-later | generic kernel headers the LinuxKPI does not replace |
| `include/linux/rbtree_augmented.h` | GPL-2.0-or-later | generic kernel headers the LinuxKPI does not replace |
| `include/linux/rbtree_types.h` | GPL-2.0-or-later | generic kernel headers the LinuxKPI does not replace |
| `include/linux/reset/reset-simple.h` | GPL-2.0-or-later | the DVP's HDMI clock gates and resets |
| `include/linux/scatterlist.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/sort.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/sprintf.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/stddef.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/string_choices.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/string_helpers.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/stringify.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | generic kernel headers the LinuxKPI does not replace |
| `include/linux/sync_file.h` | GPL-1.0-or-later (its notice, which names the GPL with no version, as its uapi twin's SPDX line has it; no SPDX line) | generic kernel headers the LinuxKPI does not replace |
| `include/linux/typecheck.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/util_macros.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/wait.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/linux/wordpart.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/soc/bcm2835/raspberrypi-firmware.h` | GPL-2.0 | firmware declarations implemented by the LinuxKPI |
| `include/trace/events/dma_fence.h` | GPL-2.0 | tracepoint declarations compiled out by the LinuxKPI |
| `include/uapi/asm-generic/errno-base.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/asm-generic/errno.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/asm-generic/ioctl.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/drm/drm.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/uapi/drm/drm_fourcc.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/uapi/drm/drm_mode.h` | MIT (its notice; no SPDX line) | DRM headers |
| `include/uapi/drm/v3d_drm.h` | MIT (its notice; no SPDX line) | V3D 4.2 and 7.1 GPU support |
| `include/uapi/drm/vc4_drm.h` | MIT (its notice; no SPDX line) | HVS, pixel valve and HDMI support on BCM2711 and BCM2712 |
| `include/uapi/linux/bits.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/const.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/dma-buf.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/errno.h` | GPL-2.0-only WITH Linux-syscall-note (Linux's COPYING; no SPDX line, no notice) | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/fb.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/kernel.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/limits.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/magic.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/media-bus-format.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/sched/types.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/stddef.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/sync_file.h` | GPL-1.0+ WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/sysinfo.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/uapi/linux/vesa.h` | GPL-2.0 WITH Linux-syscall-note | generic kernel headers the LinuxKPI does not replace |
| `include/vdso/align.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/vdso/bits.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/vdso/const.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/vdso/limits.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/vdso/math64.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/video/display_timing.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/video/of_display_timing.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/video/of_videomode.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `include/video/pixel_format.h` | GPL-2.0 | generic kernel headers the LinuxKPI does not replace |
| `include/video/videomode.h` | GPL-2.0-only | generic kernel headers the LinuxKPI does not replace |
| `lib/ctype.c` | GPL-2.0 | library code the DRM core calls |
| `lib/list_sort.c` | GPL-2.0 | library code the DRM core calls |
| `lib/rbtree.c` | GPL-2.0-or-later | library code the DRM core calls |
| `lib/sort.c` | GPL-2.0 | library code the DRM core calls |

## Panfrost source inputs

The same pinned commit supplies the Panfrost core and ARM page-table allocator.
Optional frequency scaling, performance counters and core dumps are disabled.

| File | Licence | SHA256 |
| --- | --- | --- |
| `drivers/gpu/drm/panfrost/panfrost_drv.c` | GPL-2.0 | `c69b99df086670f4879d87ed4db923598f0e65798c2ad736e97d93af00695edd` |
| `drivers/gpu/drm/panfrost/panfrost_device.c` | GPL-2.0 | `8f29acb21bebe242e3941a685f03bbb3927efa6670e84ae2456dbd6ff5c3bbc2` |
| `drivers/gpu/drm/panfrost/panfrost_device.h` | GPL-2.0 | `734518c066a90fb2a3c132f261b81ef7e7836993412431200694fd34d94e11cf` |
| `drivers/gpu/drm/panfrost/panfrost_gpu.c` | GPL-2.0 | `29e83b644f47ffb9279ddc0e526940e3a49583013d18ff1d901ad75481864019` |
| `drivers/gpu/drm/panfrost/panfrost_gpu.h` | GPL-2.0 | `2434c816a4bf0cc10dabd8bb43e6e44e86221aeae83eb97af042b85efd226402` |
| `drivers/gpu/drm/panfrost/panfrost_job.c` | GPL-2.0 | `4a50f3e41edaf3c586a7729949b374af7bff1c3aa625cacc6682fa0253946cf6` |
| `drivers/gpu/drm/panfrost/panfrost_job.h` | GPL-2.0 | `46bd871cae8affebe8f6a21d45d96e8a6d5b07deb4ad924ced9dccf3816a3686` |
| `drivers/gpu/drm/panfrost/panfrost_gem.c` | GPL-2.0 | `4c00e6ff442f6d040a954590d1835aa5d9fd0804027b577a0b8876a55a1fe9d2` |
| `drivers/gpu/drm/panfrost/panfrost_gem.h` | GPL-2.0 | `61d8d9aeb88d355233ab849b781b52dde16a1fcef6a57ec60a16163e420dae64` |
| `drivers/gpu/drm/panfrost/panfrost_mmu.c` | GPL-2.0 | `05b2e74e5877a5ac3614e0a4ec65cc6642fe75ed87915f594a1c9a2bf7928b6a` |
| `drivers/gpu/drm/panfrost/panfrost_mmu.h` | GPL-2.0 | `f41737c0f3287729f8bb422faf2361bc500fce233eee4f3abad502f5ff1a43e4` |
| `drivers/gpu/drm/panfrost/panfrost_regs.h` | GPL-2.0 | `e1cbbb7c2e854a566c9a3e4c984d6f063a4749cdf321bb5b52710c7660f87f95` |
| `drivers/gpu/drm/panfrost/panfrost_features.h` | GPL-2.0 | `428c0803d90e4721f6032921649a464a287374d166b628b1f35e3fd1f23fe4f9` |
| `drivers/gpu/drm/panfrost/panfrost_devfreq.h` | GPL-2.0 | `83695ea6fd657ccb8f5007caaa0632091eb7665ffd2368bfcaf210d8108e4381` |
| `drivers/gpu/drm/panfrost/panfrost_issues.h` | GPL-2.0 | `6e31a4fbb362099113c2f71e621cef1bf92916d960396ed6f4abc6ea7deebe78` |
| `drivers/gpu/drm/panfrost/panfrost_perfcnt.h` | GPL-2.0 | `72bdcec69f8828a9c78b010aee1d0181dbe4c136d282d4efc5366d0f51779fd8` |
| `drivers/gpu/drm/panfrost/panfrost_dump.h` | GPL-2.0 | `eda7f0d24fd0e9976239baaf0512485cb6ce06ed5fd49ea22369aa3cc5118d03` |
| `include/uapi/drm/panfrost_drm.h` | MIT | `0d66aa7da0a9a6aeb00c120bc5b59643d7952eaf02c38d8f3e01311a78e6b73d` |
| `include/linux/io-pgtable.h` | GPL-2.0 | `f3ba243514424cd4e6fad8acfa2f9bd47663a8f38f78e03913db64d96debfda2` |
| `drivers/iommu/io-pgtable-arm.c` | GPL-2.0-only | `4fe68a63e54f9244bfcc1c72b6f0814863dbf0cf3f1c4e9bdf880c3575029c44` |
| `drivers/iommu/io-pgtable-arm.h` | GPL-2.0-only | `34520ecc0fa7f29c7bc03c38c125e67bd66229ddc5fc44be0c59408e0389a379` |

## Adreno source inputs

The same pinned commit supplies the GPU half of the MSM driver for the Adreno 650,
its register descriptions with their header generator, and the DRM GPU address
space manager. The display half, crash capture, tracing and debug files stay out.
The generator makes the register headers at build time.

| File | Licence | SHA256 |
| --- | --- | --- |
| `drivers/gpu/drm/drm_exec.c` | GPL-2.0 OR MIT | `e79d33afc972ad2353480aeb6944acf1386f757d770b6921779d73e4ec793581` |
| `drivers/gpu/drm/drm_gpuvm.c` | GPL-2.0-only OR MIT | `7c91883866419591310a60eb108b305180f1aa0465242d67e48c24c750fe65a2` |
| `drivers/gpu/drm/msm/adreno/a6xx_catalog.c` | GPL-2.0-only | `3accdad334be8c415e5114e511690909fe3753e0f44454cb7dc0d47615210bf0` |
| `drivers/gpu/drm/msm/adreno/a6xx_gmu.c` | GPL-2.0 | `cc84784ee84fd4259f81a47a4d2355f7ed7708c3df81af17e2172b5655c72071` |
| `drivers/gpu/drm/msm/adreno/a6xx_gmu.h` | GPL-2.0 | `67d5671b70749ccf241f89748972672747b539fd213cdfd9c5f254e6509fc047` |
| `drivers/gpu/drm/msm/adreno/a6xx_gpu.c` | GPL-2.0 | `afa3f67cf775302227abfdd233828aee8c660a5f83b49145187f6b6c859c6775` |
| `drivers/gpu/drm/msm/adreno/a6xx_gpu.h` | GPL-2.0 | `c17a28b26df20637d05d44d8ed532022b269e0f9f60dc851dc8798bc57cbfa96` |
| `drivers/gpu/drm/msm/adreno/a6xx_hfi.c` | GPL-2.0 | `5cb3a03c4a9aa776cc0bc3b17664df502120f3b4db2b0148b83e038663f6f5ef` |
| `drivers/gpu/drm/msm/adreno/a6xx_hfi.h` | GPL-2.0 | `1bde421b2f69ea217084b2b93a6db75b4d77418dd25b04bee8e43b9f0aa46100` |
| `drivers/gpu/drm/msm/adreno/a6xx_preempt.c` | GPL-2.0 | `d8d5c5a839afebf583db0aff9adeea28aa0654a4497e7ca83e0adb5ff49809c6` |
| `drivers/gpu/drm/msm/adreno/adreno_device.c` | GPL-2.0-only | `f4e8b777fe287eaff0ab8b0d80a3b552f585c629fe0910c8a5356961f985bf2c` |
| `drivers/gpu/drm/msm/adreno/adreno_gpu.c` | GPL-2.0-only | `f6687b6424b5f840b3c829973981185689fbb12fc733619106483e50e7b5b497` |
| `drivers/gpu/drm/msm/adreno/adreno_gpu.h` | GPL-2.0-only | `91c7dbb797e304d7f09005c26120a828284ae848e35759525a2bcda73fe1415d` |
| `drivers/gpu/drm/msm/msm_drv.c` | GPL-2.0-only | `12426ab3f59d85b3780f59f5463b493d83d21197fad7e338b935a46c3665cd4f` |
| `drivers/gpu/drm/msm/msm_drv.h` | GPL-2.0-only | `129f16d6a5bc7f7e8eba12a11f2d5d042fb78c2f1e58f8170e8921f4c940e886` |
| `drivers/gpu/drm/msm/msm_fence.c` | GPL-2.0-only | `24fb4b1224a671ae1ba4e9efc5e48a0093553bc6e3ceadaf0cd06f49073c58e9` |
| `drivers/gpu/drm/msm/msm_fence.h` | GPL-2.0-only | `6c6500b5b35d15ef0289e3ea2dac57cf1fc6b11e616ea7ec4a65f8c89e09690b` |
| `drivers/gpu/drm/msm/msm_gem.c` | GPL-2.0-only | `4bfd15838d0d4e9e7b69623dd7ee1c9389ef737685b90afcf4de512abbacebdb` |
| `drivers/gpu/drm/msm/msm_gem.h` | GPL-2.0-only | `64124ad0ff334d112c9ccc98810a74827937385e8b6651ab3c2384515336e59e` |
| `drivers/gpu/drm/msm/msm_gem_prime.c` | GPL-2.0-only | `d916927b1f87a6c4263bc772d9b37a6377dff50d0afb808715aa16c7d8e87154` |
| `drivers/gpu/drm/msm/msm_gem_submit.c` | GPL-2.0-only | `a6886e60686827877873108e8e6354d06016f08a3da4732cd3c7c39132caf5de` |
| `drivers/gpu/drm/msm/msm_gem_vma.c` | GPL-2.0-only | `87f6b7c3bebd17d5895271a7b977a6129ecaedc9a96bad5b6f33a1038683f861` |
| `drivers/gpu/drm/msm/msm_gpu.c` | GPL-2.0-only | `9ea5f78e7f02a7dd2ae168086942f4114ad75445aebedd2a4a8c7dd2e54b4e65` |
| `drivers/gpu/drm/msm/msm_gpu.h` | GPL-2.0-only | `b94418080fe4fff635f09c4171ab814ac152cfafdb4c6779d56e1d056cd272ab` |
| `drivers/gpu/drm/msm/msm_gpu_trace.h` | GPL-2.0 | `d8fd55d98a1b88909ef0164e350a00e76e290600837b10d7bf0e88d60c104f56` |
| `drivers/gpu/drm/msm/msm_iommu.c` | GPL-2.0-only | `17eeba67d4d512654841a71febe4ee3bda0fb05d79d4626193086bd585cb94d6` |
| `drivers/gpu/drm/msm/msm_io_utils.c` | GPL-2.0-only | `040f03d42897f85aa37ca92a351c6c8fa35ae77f44666cd6465c4ff8187b2551` |
| `drivers/gpu/drm/msm/msm_mmu.h` | GPL-2.0-only | `a87e07643e3fc6220fdf3a7394647be31762ce3599fe530cd620e3513c377a7d` |
| `drivers/gpu/drm/msm/msm_ringbuffer.c` | GPL-2.0-only | `4cfef6cadd6de054a74cc03577b0e477257efffc1723a28eebe53e2ec5440b2d` |
| `drivers/gpu/drm/msm/msm_ringbuffer.h` | GPL-2.0-only | `fbb3ab3957eb7e5a639528de933684539fae4842900225d8525be7bb3bea08aa` |
| `drivers/gpu/drm/msm/msm_submitqueue.c` | GPL-2.0-only | `5202eca7652be4ae4f4d35d7b0501fab93d234b2f8e687957b48c15e5bd5a6fc` |
| `drivers/gpu/drm/msm/msm_syncobj.c` | GPL-2.0-only | `2dc956f0f459c9c9ce0ac243ab59c74df240ec365184c27590c88e28d396ec0d` |
| `drivers/gpu/drm/msm/msm_syncobj.h` | GPL-2.0-only | `c3c2fd9bb4dc01462f660b76b2786c730742a9930e810bca2361ab137063c6cf` |
| `drivers/gpu/drm/msm/registers/adreno/a6xx.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `3e4bea7b762fec2907c2aed8c70c5628d5b15e4df5daf8e6ca5a531172091870` |
| `drivers/gpu/drm/msm/registers/adreno/a6xx_descriptors.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `2e246ee9fa9d838d996851f84174a5075480181ba31edd8a05cea4eeff961d01` |
| `drivers/gpu/drm/msm/registers/adreno/a6xx_enums.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `d867c5dba5663deb154cf489685a6777a48064a16a350f40f9035891fde3582a` |
| `drivers/gpu/drm/msm/registers/adreno/a6xx_gmu.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `bb9b2e352b3d4f4b0427931566036222d4b854a704250938ddb23b583707fae1` |
| `drivers/gpu/drm/msm/registers/adreno/a6xx_perfcntrs.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `e9030cfe9aeff35ddddd05e4f58c487394d0decc30198750a77a75dc346b54ff` |
| `drivers/gpu/drm/msm/registers/adreno/a7xx_enums.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `3f525cbd951ffd46af26be5146956d9103aa1b60ed94abf4bd793ada1ddb45b9` |
| `drivers/gpu/drm/msm/registers/adreno/a7xx_perfcntrs.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `c86cce2b27de6df79d4f68c18c145d42fbf449f4e48dff838bb8ad685af83ce2` |
| `drivers/gpu/drm/msm/registers/adreno/adreno_common.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `c733db8294d0bedc6191044b7a6acfc81495ba1f294c3108746999c596cf5e58` |
| `drivers/gpu/drm/msm/registers/adreno/adreno_pm4.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `57fb83d5cb1053a4a314f048420b22b943b2ed3fed18ea46ee9fcacddb31dcb6` |
| `drivers/gpu/drm/msm/registers/freedreno_copyright.xml` | MIT (registers/freedreno_copyright.xml; no SPDX line) | `16e6fda4963d01a6d2fa6c938a26082d6f0afd0988db7f953c9e4dea38739f2f` |
| `drivers/gpu/drm/msm/registers/gen_header.py` | MIT | `c889995dbaa48cee69e488754101c438642a31426709a003843a1fc11fcdeed4` |
| `include/uapi/drm/msm_drm.h` | MIT (its notice; no SPDX line) | `3a09c8ec494ef2554ec2d75e02ada555231a3b4bf2bc4b609102e2cfd7972325` |
