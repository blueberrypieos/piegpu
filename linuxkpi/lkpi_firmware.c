/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include <linux/device.h>
#include <linux/of.h>
#include <soc/bcm2835/raspberrypi-firmware.h>
#include <lkpi/darwin.h>

static int lkpi_rpi_firmware;
enum { LKPI_FIRMWARE_CLOCK_GPU = 1 };

int
lkpi_darwin_firmware_property(unsigned int tag, void *data, unsigned int len)
{
	static const u32 firmware_ids[] = { 4, 5, 13, 14, 16 };
	if (tag == 0x00030066U && !len)
		return lkpi_errno_from_bsd(gpud_platform_display_handoff());
	switch (tag) {
	case 0x00030001U: case 0x00030002U: case 0x00030004U: case 0x00030007U:
	case 0x00038001U: case 0x00038002U:
		break;
	default:
		return -EOPNOTSUPP;
	}
	if (data == NULL || len != (tag == 0x00038002U ? 12U : 8U))
		return -EINVAL;
	u32 *words = data;
	unsigned int clock;
	for (clock = 0; clock < ARRAY_SIZE(firmware_ids); clock++)
		if (words[0] == firmware_ids[clock])
			break;
	if (clock == ARRAY_SIZE(firmware_ids))
		return -EOPNOTSUPP;
	if (tag == 0x00038002U)
		return lkpi_errno_from_bsd(gpud_platform_clock_set_rate(clock, words[1]));
	bool gpu_enable = tag == 0x00038001U && clock == LKPI_FIRMWARE_CLOCK_GPU;
	if (gpu_enable && words[1] != 1)
		return words[1] > 1 ? -EINVAL : -EOPNOTSUPP;
	if (tag == 0x00038001U && !gpu_enable) {
		if (words[1] > 1)
			return -EINVAL;
		if (!words[1])
			return lkpi_errno_from_bsd(gpud_platform_clock_set_state(clock, 0, NULL));
	}
	struct gpud_clock_info info;
	if (gpud_platform_clock_get(clock, tag == 0x00030004U || tag == 0x00030007U ? GPUD_CLOCK_RANGE : 0, &info))
		return -EIO;
	if (tag == 0x00038001U) {
		if (gpu_enable) {
			if (info.flags & GPUD_CLOCK_STATE_KNOWN) {
				if (!(info.flags & GPUD_CLOCK_STATE_ON))
					return -EIO;
			} else if (!info.rate_hz)
				return -EIO;
		} else if (!info.rate_hz) {
			unsigned int state;
			int error = lkpi_errno_from_bsd(gpud_platform_clock_set_state(clock, 1, &state));
			if (error)
				return error;
			words[1] = state;
			return 0;
		}
		words[1] = 1;
	} else if (tag == 0x00030001U) {
		if (!(info.flags & GPUD_CLOCK_STATE_KNOWN))
			return -EOPNOTSUPP;
		words[1] = !!(info.flags & GPUD_CLOCK_STATE_ON);
	} else {
		u64 value = tag == 0x00030002U ? info.rate_hz : tag == 0x00030004U ? info.maximum_hz : info.minimum_hz;
		if (value > U32_MAX)
			return -ERANGE;
		words[1] = (u32)value;
	}
	return 0;
}

int
rpi_firmware_property(struct rpi_firmware *fw, u32 tag, void *data, size_t len)
{
	if (len > 1024) {
        pr_err("firmware: tag=%#x bytes=%zu maximum=1024 result=%d\n", tag, len, -EINVAL);
		return -EINVAL;
    }
	return lkpi_darwin_firmware_property(tag, data, (unsigned int)len) ? -EIO : 0;
}

int
rpi_firmware_property_list(struct rpi_firmware *fw, void *data, size_t tag_size)
{
	u8 *p = data, *end = p + tag_size;
	while (p + sizeof(struct rpi_firmware_property_tag_header) <= end) {
		struct rpi_firmware_property_tag_header *h = (void *)p;
		u8 *value = p + sizeof(*h);
		if (h->buf_size > (size_t)(end - value)) {
            pr_err("firmware: tag=%#x bytes=%u remaining=%zu result=%d\n", h->tag, h->buf_size, (size_t)(end - value), -EINVAL);
			return -EINVAL;
        }
		int ret = rpi_firmware_property(fw, h->tag, value, h->buf_size);
		if (ret)
			return ret;
		h->req_resp_size = h->buf_size | BIT(31);
		p = value + h->buf_size;
	}
	return 0;
}

struct device_node *
rpi_firmware_find_node(void)
{
	return of_find_compatible_node(NULL, NULL, "raspberrypi,bcm2835-firmware");
}

struct rpi_firmware *
rpi_firmware_get(struct device_node *firmware_node)
{
	return firmware_node ? (struct rpi_firmware *)&lkpi_rpi_firmware : NULL;
}

struct rpi_firmware *
devm_rpi_firmware_get(struct device *dev, struct device_node *firmware_node)
{
	return rpi_firmware_get(firmware_node);
}

void
rpi_firmware_put(struct rpi_firmware *fw)
{
}
