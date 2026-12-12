/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

struct regulator { int microvolts; };

struct regulator *regulator_get(struct device *dev, const char *id)
{
    if (!dev || !dev->of_node || !id) return ERR_PTR(-ENODEV);
    char property[80];
    int length=snprintf(property,sizeof(property),"%s-supply",id);
    if (length<0 || (size_t)length>=sizeof(property)) return ERR_PTR(-EINVAL);
    struct device_node *supply=of_parse_phandle(dev->of_node,property,0);
    if (!supply) return ERR_PTR(-ENODEV);
    u32 min_uv=0,max_uv=0;
    int error=of_property_read_u32(supply,"regulator-min-microvolt",&min_uv);
    if (!error) error=of_property_read_u32(supply,"regulator-max-microvolt",&max_uv);
    of_node_put(supply);
    if (error) return ERR_PTR(error);
    if (!min_uv || min_uv!=max_uv || min_uv>INT_MAX) return ERR_PTR(-EOPNOTSUPP);
    struct regulator *regulator=kzalloc(sizeof(*regulator),GFP_KERNEL);
    if (!regulator) return ERR_PTR(-ENOMEM);
    regulator->microvolts=(int)min_uv;
    return regulator;
}
struct regulator *regulator_get_optional(struct device *dev, const char *id)
{
    return regulator_get(dev,id);
}
void regulator_put(struct regulator *regulator)
{
    if (!IS_ERR_OR_NULL(regulator)) kfree(regulator);
}
static void regulator_release(void *data)
{
    regulator_put(data);
}
struct regulator *devm_regulator_get(struct device *dev, const char *id)
{
    struct regulator *regulator=regulator_get(dev,id);
    if (IS_ERR(regulator)) return regulator;
    int error=devm_add_action_or_reset(dev,regulator_release,regulator);
    return error?ERR_PTR(error):regulator;
}
struct regulator *devm_regulator_get_optional(struct device *dev, const char *id)
{
    return devm_regulator_get(dev,id);
}
int regulator_get_voltage(struct regulator *regulator)
{
    return IS_ERR_OR_NULL(regulator)?-ENODEV:regulator->microvolts;
}
int regulator_set_voltage(struct regulator *regulator, int min_uv, int max_uv)
{
    if (IS_ERR_OR_NULL(regulator)) return -ENODEV;
    return min_uv<0 || min_uv>max_uv || regulator->microvolts<min_uv ||
        regulator->microvolts>max_uv?-EINVAL:0;
}
