<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The Blueberry Pie OS Authors -->
# Vendored sources

The Linux snapshot is pinned under third_party/linux/. Its manifest records
the upstream commit, files and licences. The applied patches are listed below
in build order.

DMA GEM mappings, DMA-buffer imports, CPU access and native job validation
serve the in-process DRM handlers. Surfaces and timeline ports enter through
the Mach services. The process ioctl table refuses descriptor transports.

The driver ABI and protocol headers come from piedisplay-dev version 10.

## Applied patches

Patches are applied in numeric order to a build copy. Numbers 0082 to 0087 are reserved.
The Panfrost changes separate cached table publication, import permissions,
kernel power, process files, GPL glue, scheduler failures and session MMUs.
The PRIME patch passes explicit flags. The V3D target patch bounds native DMA.

- `0001-simpledrm-dma-helpers.patch`
- `0002-vc4-hdmi-no-audio-no-cec.patch`
- `0003-vc4-kms-only.patch`
- `0004-v3d-piedrm.patch`
- `0005-drm-pie.patch`
- `0006-v3d-imported-bos.patch`
- `0007-v3d-file-priv-refs.patch`
- `0008-v3d-submit-hardening.patch`
- `0009-vc4-hdmi-scrambling-work.patch`
- `0010-vc4-unbind-shutdown-first.patch`
- `0011-vc4-hvs-stop-fifo-check.patch`
- `0012-vc4-txp-writeback.patch`
- `0013-vc4-hvs-underrun-count.patch`
- `0014-vc4-fewer-clock-requests.patch`
- `0015-vc4-commits-per-channel.patch`
- `0016-vc4-hdmi-edid-retry.patch`
- `0017-process-ioctls.patch`
- `0018-vc4-console-handoff.patch`
- `0019-console-canvas.patch`
- `0020-vc4-unbind-cleanup.patch`
- `0021-vc4-probe-output.patch`
- `0022-client-mode-order.patch`
- `0023-drm-modes-probe-order.patch`
- `0024-probe-rejected-preferred-mode.patch`
- `0025-vc4-incoming-lists.patch`
- `0026-vc4-finish-takeover.patch`
- `0027-vc4-hvs-handle-cleanup.patch`
- `0028-vc4-inherited-pipeline.patch`
- `0029-vc4-firmware-display-notify.patch`
- `0030-vc4-abandoned-flip-cleanup.patch`
- `0031-dvp-clock-provider-cleanup.patch`
- `0032-vc4-hvs-interrupt-causes.patch`
- `0033-vc4-hvs-eof-gating.patch`
- `0034-vc4-dlist-allocation-failure.patch`
- `0035-vc4-hvs-channel-ack.patch`
- `0036-v3d-cpu-surface-access.patch`
- `0037-v3d-unbind-clock.patch`
- `0038-vc4-optional-clocks.patch`
- `0039-vc4-incoming-list-bounds.patch`
- `0040-v3d-verified-mmu.patch`
- `0041-v3d-verified-cache-drain.patch`
- `0042-vc4-deferred-hotplug.patch`
- `0043-v3d-dma-reach.patch`
- `0044-vc4-hpd-storms.patch`
- `0045-v3d-retire-memory-before-release.patch`
- `0046-v3d-check-sms-reset-and-trace-resume.patch`
- `0047-v3d-join-timeout-recovery-before-retirement.patch`
- `0048-v3d-return-teardown-errors-without-clearing-roots.patch`
- `0049-v3d-clear-mmu-roots-before-retirement.patch`
- `0050-v3d-defer-global-perfmon-while-suspended.patch`
- `0051-v3d-publish-armed-jobs-before-completion.patch`
- `0052-v3d-disable-timeouts-without-handlers.patch`
- `0053-v3d-retain-clocks-during-collection.patch`
- `0054-v3d-session-cancellation.patch`
- `0055-cached-private-page-tables.patch`
- `0056-panfrost-imports-and-heaps.patch`
- `0057-panfrost-kernel-power.patch`
- `0058-panfrost-process-device.patch`
- `0059-panfrost-process-glue.patch`
- `0060-panfrost-scheduler-lifecycle.patch`
- `0061-panfrost-session-page-tables.patch`
- `0062-prime-import-flags.patch`
- `0063-v3d-target-dma-reach.patch`
- `0064-panfrost-session-error-publication.patch`
- `0065-panfrost-checked-table-publication.patch`
- `0066-v3d-failed-reset-containment.patch`
- `0067-vc4-gen6-incoming-records.patch`
- `0068-panfrost-managed-platform-resources.patch`
- `0069-panfrost-address-space-reach.patch`
- `0070-vc4-hdmi-wifi-coexistence.patch`
- `0071-vc4-gen6-async-address.patch`
- `0072-client-full-size-modes.patch`
- `0073-panfrost-system-suspend.patch`
- `0074-panfrost-unpowered-stop.patch`
- `0075-v3d-submission-errors.patch`
- `0076-panfrost-table-cleaning.patch`
- `0077-panfrost-heap-fault-time.patch`
- `0078-v3d-overflow-handover.patch`
- `0079-v3d-overflow-reuse.patch`
- `0080-v3d-stuck-core-interrupt.patch`
- `0081-vc4-clipped-fetch-bounds.patch`
- `0088-panfrost-mt8189.patch`
- `0089-msm-gpu-only.patch`
- `0090-msm-checked-mappings.patch`
- `0091-msm-job-failures.patch`
- `0092-msm-failed-starts.patch`
- `0093-msm-surface-pieces.patch`
- `0094-msm-table-lifetime.patch`
- `0095-panfrost-live-mappings.patch`
