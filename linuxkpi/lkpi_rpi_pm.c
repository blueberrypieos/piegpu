/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/reset-controller.h>
#include <lkpi/darwin.h>
static struct reset_controller_dev controller;
static bool registered;
static int reset_gpu(struct reset_controller_dev *device, unsigned long id)
{
    (void)device;
    return id ? -EINVAL : lkpi_darwin_v3d_power(2, NULL);
}
static const struct reset_control_ops operations = { .reset = reset_gpu };
int lkpi_rpi_pm_init(void)
{
    if (registered) return 0;
    struct device_node *node = of_find_compatible_node(NULL, NULL, "brcm,bcm2712-pm");
    if (!node) node = of_find_compatible_node(NULL, NULL, "brcm,bcm2711-pm");
    if (!node) return -ENODEV;
    controller = (struct reset_controller_dev){ .ops = &operations, .of_node = node,
        .of_reset_n_cells = 1, .nr_resets = 1 };
    int error = reset_controller_register(&controller);
    if (error) of_node_put(node);
    else registered = true;
    return error;
}
void lkpi_rpi_pm_fini(void)
{
    if (!registered) return;
    reset_controller_unregister(&controller);
    of_node_put(controller.of_node);
    registered = false;
}
int lkpi_rpi_pm_v3d_power_on(void) { return lkpi_darwin_v3d_power(0, NULL); }
void lkpi_rpi_pm_v3d_power_off(void)
{
    int error = lkpi_darwin_v3d_power(1, NULL);
    if (error) pr_err("V3D power off result=%d expected=0\n", error);
}
bool lkpi_rpi_pm_v3d_ready(void)
{
    unsigned int state = 2;
    return !lkpi_darwin_v3d_power(3, &state) && state == 1;
}
