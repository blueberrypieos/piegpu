<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The Blueberry Pie OS Authors -->
# piegpu

piegpu provides display and GPU drivers for pie-gpud, the display and GPU
daemon of PIE. It runs the Linux DRM core, vc4, V3D, Panfrost and Adreno inside the
pie-gpud process. PIEGfx provides hardware access, memory retirement and
console recovery.

piegpu needs piedisplay, which ships pie-gpud, its launchd job and the
driver ABI. It builds five packages.

- piegpu-core installs `/usr/lib/piegpu/libpiegpu-core.dylib`, the shared
  library of the drivers. It holds the Linux kernel interfaces, the DRM
  core, the GPU scheduler and dma-buf.
- piegpu-vc4 installs `/usr/lib/pie-gpud/drivers/piegpu-vc4.bundle`. It
  fills the display role when PIEGfx offers the HVS display, and gives
  pie-gpud the vc4 display and console on the Raspberry Pis.
- piegpu-v3d installs `/usr/lib/pie-gpud/drivers/piegpu-v3d.bundle`. It
  fills the GPU role when the V3D GPU is usable.
- piegpu-panfrost installs `/usr/lib/pie-gpud/drivers/piegpu-panfrost.bundle`.
  It fills the GPU role when the Mali GPU is usable.
- piegpu-adreno installs `/usr/lib/pie-gpud/drivers/piegpu-adreno.bundle`.
  It accepts the Adreno 650 on the SM8250 when PIEGfx offers the GPU.
  It needs the SQE, GMU and zap files under `/usr/share/firmware`.

Each bundle depends on piegpu-core of the same version and on
`pie-gpud-driver-abi-1`, and uses priority 0. The bundles share the
library's threads, so they declare the driver group piegpu. The library's
last stop waits for the group's threads, and another driver's stop does not
wait for them. pie-gpud logs the driver it loads for each role. Any bundle
package may be removed without the others.
A Raspberry Pi without a usable GPU keeps vc4, and the GPU service reports
no GPU. The GPU bundles tell pie-gpud the GPU's name, its capabilities and
its PIEGfx target. pie-gpud keeps its own rkvop and sunxide displays ahead
of vc4. The bundle packages have no maintainer scripts. When one is
installed or removed, the piedisplay trigger on the drivers directory
restarts pie-gpud, which then loads or drops the bundle. piegpu-core
activates the same trigger when it is unpacked, configured or removed, so
pie-gpud restarts once the library is in place.

The library and the bundles as a whole are GPL-2.0-only. Our files are BSD-2-Clause.
Imported files retain their notices. The licence texts are in
debian/copyright. See also VENDOR.md and ACKNOWLEDGEMENTS.md.

## vc4 display

On vc4 the display service checks in once the driver is bound. The console
takes the screen over afterwards, on a worker thread. `ACQUIRE` waits for that
console setup to finish. If the console then fails, pie-gpud switches to
console copying. A Pi without console recovery keeps vc4 instead, with the
console quiesced. PIEGfx reports no console recovery there when the Pi booted
without a framebuffer, so no console can be set up.

If the display memory pool cannot hold the console canvas, no mode is changed.
The service still reports AVAILABLE, and `ACQUIRE` gives the display to its
owner, which brings its own buffers. The console needs its canvas only when no
one owns the display. When the owner releases it or dies, the console tries
again. If the pool is still short, the outputs are blanked and the native
display is kept. The console is retried every second until the memory is
released. A retry reuses the last connector probe. Only a hotplug probes again.

`GET_OUTPUT` lists only the modes the driver accepts. One of them carries
PREFERRED: the mode the console would choose. A console that steps down to a
smaller size limit keeps the full list for the owner. While an output is not
scanning out, its current mode is the mode the console selected for it.
The vc4 display stays available with no connected or active output.

The primary and overlay planes show these linear formats: XRGB8888, ARGB8888,
XBGR8888, ABGR8888, RGB565, the four 2101010 formats, NV12, NV16 and YUV420.
The Raspberry Pi 5 also shows P010. The matrix and range of a Y'CbCr buffer
come with each commit. The planes list only XRGB8888, ARGB8888 and RGB565
when PIEGfx does not report the target flag PlaneFormats. It could not
release display memory beside the other formats.

`GET_VBLANK` and `PRESENTED` report the refresh of the mode the hardware runs.
When the HDMI node in the device tree has `wifi-2.4ghz-coexistence` and the
HDMI line rate would fall in WiFi channel 1, vc4 lowers the pixel clock and the
TMDS rate to 238.56 MHz. On the Pi 4, 2560x1440 at 60 Hz then refreshes at
about 59.2 Hz.

The HUD uses the DRM asynchronous single-plane helpers after the normal plane
check. On BCM2712 they update both scan-out address words. The two HUD buffers
must then share the upper address word. If they don't, that output shows no
HUD and one line is logged. A HUD swap becomes visible at the second vblank
after the swap, because the HVS fetches ahead of the pixel valve.

The `vc4: start` line splits the driver bind into its stages and reports the
probes, thread waits, busy delays, firmware clock calls and register calls
made during it, with the slowest probe by name. `dt_nodes` and `dt_us` count
the device tree nodes read and the time spent reading them.

## GPU

V3D, Panfrost and Adreno share one session core for buffers, timelines, jobs, waits
and accounting. See GPU-PROTOCOL.md for the service and KERNEL-REQUIREMENTS.md
for the hardware contract. GPU clients are trusted. The drivers provide no
isolation between admitted clients.

When the shared object or byte count passes seven eighths of its limit, a
kept-powered V3D collection frees all retired backing in one pause. The first
GPU collection pressure in a minute is logged in full. Later ones are counted
in one line at the first collection after the minute ends.

A retired image of the display pool is collected after 250 ms, also while
requests wait. Every collection needs a moment without an unfinished GPU job.
A program that always has a job in flight delays it. If an image is still
held after a collection, the next one follows after 250 ms, then 500 ms, and
so on up to 8 s. It takes up to four batches instead of one.

A V3D binner that runs out of tile memory gets overflow buffers of 256 KiB.
They belong to its render job. When that job retires, they serve the next
binner that runs out. They count towards the shared object and byte counts
until an idle collection releases them or the GPU stops.

## Driver commands

These commands run the self-tests. Every piegpu bundle offers selftest-lkpi
and dt. piegpu-vc4 also offers selftest-vc4:

```sh
pie-gpud driver piegpu-v3d selftest-lkpi
pie-gpud driver piegpu-v3d dt
pie-gpud driver piegpu-vc4 selftest-vc4 10
```

pie-gpud hands these commands to the named bundle on any board, after it
sets up the GPU target a GPU bundle names. It refuses them while another
pie-gpud holds its lock or the pie-gpud job is loaded. selftest-lkpi also
runs the shutdown and interrupt queue self-tests of pie-gpud. selftest-vc4
leaves the console on screen. Run it a second time to test a new pie-gpud
process taking over that console.

The test clients and fixtures in piedisplay-tests exercise the services the
drivers provide.

## Build

Use the SDK with piedisplay-dev installed:

```sh
make PIE_SDKROOT="$SDK" PIETOOLCHAIN="$TOOLCHAIN" all
make PIE_SDKROOT="$SDK" PIETOOLCHAIN="$TOOLCHAIN" DESTDIR="$DESTDIR" install
```

The build needs make, patch and Python 3, pietoolchain-host 0.3.3 or later,
pietoolchain-sdk 0.3.6 or later, piedisplay-dev 10 and piegfx-dev 8. It
applies the patches to a copy of the vendored sources. The shared library
takes pie-gpud's calls from the process at run time. It names each of them
with `-U` at link time, so any other undefined symbol fails the link. Each
bundle links with `-bundle_loader` against
`/usr/lib/pie-gpud/pie-gpud-link` and with the shared library, and exports
only `gpud_driver_entry`. The shared library exports only the symbols the
bundles import, as listed in `daemon/piegpu-core.exports`. Linux objects use isolated headers and namespaced
runtime symbols. The other files use the SDK with warnings as errors.

`make all` includes two checks. The symbol check runs piedisplay-dev's
`check-symbols.py` on the shared library and the bundles. It rejects
definitions of libSystem symbols. `tools/check-symbols.py` applies the same
test to the Linux objects and rejects SDK headers in them. The bundle check accepts only
imports from pie-gpud's exports, the shared library, libSystem and the
frameworks. It checks each bundle and the shared library, and that the
shared library exports exactly the symbols the bundles import. In a git checkout,
`make check` checks the licence lines of the sources.
