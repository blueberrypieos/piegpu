<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The Blueberry Pie OS Authors -->
# Kernel requirements

The daemon requires PIEGfx and IOSurface version 1 and 16 KiB process pages.
The development and runtime package requirements are in debian/control.
The Display and GPU clients have independent memory namespaces, event queues,
register resources and interrupt handling. Copy uses PIEBootFramebuffer's Copy
client. A failed display connection does not prevent GPU startup.

Discovery enumerates role-local ordinals. Resource replies carry global indices.
Targets describe the device, role, DMA mask, coherency and retirement readiness.
Only admitted targets may allocate storage or receive power operations.
The flag PlaneFormats of the HVS target allows more plane formats than
XRGB8888, ARGB8888 and RGB565. PIEGfx 6 reports it.
GetBootMode returns a 168-byte checked display handoff. rkvop requires
CheckedTiming and validates the DSI port, timing axes, polarity and pixel clock.
Panel identity is optional. An empty or unknown name does not invalidate timing.
ConsoleShown establishes recovery state. ReleaseDisplay is selector 27 and
returns verified native restoration before IOServiceClose. The method count is
29. ClockSetState is selector 28. Close cannot report restoration errors.
ReleaseDisplay is terminal and
repeated calls return the saved result. A fresh Display connection is required
for further hardware access. The daemon reports missing recovery and returns
real errors. Copy uses 40-byte binding information with a generation.
SetGraphics and Present both carry that generation. Refresh replaces an idle
binding. A stale reply requires one refresh, explicit enable and client redraw.
The Copy queue supplies 32-byte completion events with sequence and timestamp.
Queue pressure returns busy. CPU copying has no hardware vblank guarantee.

Each allocation selects cached or write-combined storage. SyncBuffer cleans
or invalidates its range. IOSurface imports preserve complete segment coverage
and reject unreachable addresses. Cached page-table publication precedes MMU
programming. Display and GPU handles are kept in their own client namespaces.

GPUPower and GPUPowerState address V3D or Mali explicitly.
V3D requires all register mappings removed before power-off or reset. Mali
revokes its register mappings during those transitions. The daemon drains
register users and unmaps both GPUs before requesting a power transition.
On and Reset must succeed and report On before fresh register mappings are
admitted. Driver addresses are logical tokens rather than retained hardware
addresses. Unknown power cannot establish retirement.
Clock rate and range use generic clock IDs through the kernel.
The admitted Mali rate comes from ClockRange and must be nonzero and fixed.
Panfrost core and bus clocks expose that rate and reject other rates.
Shared power registers stay in the kernel. H700 supply metadata is fixed and
read-only. Its logical domain attachment never accesses the PPU.
ClockSetState takes a generic clock ID and Off or On and returns verified state.
ClockGet state flags are independent of rate. Unknown state is never inferred
from a zero or nonzero rate. GPU clock writes drain interrupts and remove
register mappings before the operation. Successful enabling admits fresh views.
The Pi firmware clock-state shim requires this selector and its scalar reply.
H700 binds the H616 Mali compatible with its runtime power features.
Its display uses the DE33 target when PIEGfx grants the DE33 extension.
Otherwise it uses the Copy binding's geometry.
The kernel must provide managed GPU power and the common console-copy interface.

Retirement must prove that every relevant engine has stopped referencing the
backing. A busy or failed release retains the object and its charges.
Panfrost collection suspends idle hardware even while software sessions remain
open. Resume resets software address-space assignment and restores MMU fault
interrupts before job submission. V3D clears and verifies both MMU roots before
exposed backing can retire. Retained-power collection restores native state
before serving more hardware requests.

On the RK3566 PIEGfx must offer the GPUSuspend extension and post the suspend and
resume events of the kernel's graphics suspend step to the GPU connection.
Without it every system suspend with the Mali held is refused.

Managed domain faults return NotReady for operations that use the affected domain.
A fault is permanent for that engine within the process. Further calls and mapped
register access are blocked. GPU jobs and retained waits receive I/O errors.
Uncertain native backing remains retained. Failure in one service leaves the
other service available. System recovery is required for a failed domain.
Device qualification and power-transition measurements are separate from host
checks.
