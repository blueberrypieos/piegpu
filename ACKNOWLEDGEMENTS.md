<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The Blueberry Pie OS Authors -->
# Acknowledgements

pie-gpud is built on the work of the Linux kernel's graphics developers.
The vendor manifest in third_party/linux/VENDOR.md lists their licences.
Each file retains the notices naming its authors and holders. They come from:

- the Linux DRM community: the DRM core, its helpers, the GPU scheduler,
  dma-buf, dma-fence, dma-resv, sync_file and syncobj
  (drivers/gpu/drm, drivers/dma-buf, include/uapi/drm);
- Broadcom: the VideoCore 4 and V3D drivers (drivers/gpu/drm/vc4,
  drivers/gpu/drm/v3d), first written by Eric Anholt at Broadcom, and
  the brcmstb I2C driver (drivers/i2c/busses/i2c-brcmstb.c);
- Raspberry Pi Ltd: the BCM2711 and BCM2712 display support in vc4 (HVS5
  and HVS6, HDMI) and the raspberrypi/linux tree itself;
- the freedreno project: the MSM driver's Adreno half (drivers/gpu/drm/msm),
  first written by Rob Clark at Red Hat, with work by the Linux Foundation
  and Google, and its register descriptions;
- Red Hat: simpledrm, and much of the DRM core and its helpers;
- Intel: the DRM core, atomic mode setting and its helpers;
- AMD: the DRM GPU scheduler and dma-buf's reservation objects;
- Igalia: the V3D driver's maintenance and its Raspberry Pi 5 (V3D 7.1)
  support.
