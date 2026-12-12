/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/string.h>
#include "gpud.h"

static const char *classify(struct device_node *node)
{
    int length;
    const char *compat = of_get_property(node, "compatible", &length);
    if (!compat)
        return NULL;
    for (int offset = 0; offset < length;) {
        const char *s = compat + offset;
        size_t n = strnlen(s, length - offset);
        if (n == (size_t)(length - offset))
            return NULL;
        if (strstr(s, "hvs")) return "HVS";
        if (strstr(s, "pixelvalve")) return "pixel-valve";
        if (strstr(s, "hdmi-i2c") || !strcmp(s, "brcm,brcmstb-i2c")) return "DDC-I2C";
        if (strstr(s, "hdmi")) return "HDMI";
        if (strstr(s, "dvp")) return "DVP";
        if (strstr(s, "txp")) return "TXP";
        if (strstr(s, "v3d")) return "V3D";
        offset += n + 1;
    }
    return NULL;
}
static void print_cells(struct device_node *node, const char *property)
{
    int length;
    const void *cells = of_get_property(node, property, &length);
    if (!cells) {
        pr_info("  %s: absent\n", property);
        return;
    }
    for (int offset = 0; offset < length / 4; offset += 8) {
        char line[192];
        int used = snprintf(line, sizeof(line), "  %s[%d]:", property, offset);
        for (int i = offset; i < min(offset + 8, length / 4); i++) {
            u32 value;
            int error = of_property_read_u32_index(node, property, i, &value);
            if (error) {
                pr_err("dt: %s[%d] result=%d expected=0\n", property, i, error);
                return;
            }
            used += snprintf(line + used, sizeof(line) - used, " %u", value);
        }
        pr_info("%s\n", line);
    }
    if (!length)
        pr_info("  %s: empty\n", property);
    if (length % 4)
        pr_info("  %s: malformed cell length %d\n", property, length);
}
static void print_registers(struct device_node *node)
{
    int length;
    if (!of_get_property(node, "reg", &length)) {
        pr_info("  reg: absent\n");
        return;
    }
    if (!length) {
        pr_info("  reg: empty\n");
        return;
    }
    struct resource resource;
    for (int index = 0;; index++) {
        int error = of_address_to_resource(node, index, &resource);
        if (error) {
            if (!index)
                pr_err("dt: reg[0] result=%d expected=0 property_bytes=%d\n", error, length);
            break;
        }
        pr_info("  reg[%d]: address=%#llx size=%#llx\n", index,
            (unsigned long long)resource.start, (unsigned long long)resource_size(&resource));
    }
}
static void print_references(struct device_node *node)
{
    static const struct { const char *name, *cells; } lists[] = {
        { "ddc", NULL }, { "clocks", "#clock-cells" }, { "resets", "#reset-cells" },
        { "interrupt-parent", NULL }, { "power-domains", "#power-domain-cells" },
        { "brcm,firmware", NULL }, { "brcm,hvs", NULL }, { "brcm,vc4", NULL },
        { "brcm,v3d", NULL }, { "remote-endpoint", NULL }, { "iommus", "#iommu-cells" },
    };
    pr_info("  phandle: %#x property=AAPL,phandle\n", node->phandle);
    for (unsigned int i = 0; i < ARRAY_SIZE(lists); i++) {
        if (!of_property_present(node, lists[i].name)) continue;
        int count = lists[i].cells ? of_count_phandle_with_args(node, lists[i].name, lists[i].cells) :
            of_property_count_u32_elems(node, lists[i].name);
        if (count <= 0) {
            pr_err("dt: %s reference_count=%d expected positive\n", lists[i].name, count);
            continue;
        }
        for (int j = 0; j < count; j++) {
            struct of_phandle_args args;
            int error = lists[i].cells ? of_parse_phandle_with_args(node, lists[i].name, lists[i].cells, j, &args) :
                of_parse_phandle_with_fixed_args(node, lists[i].name, 0, j, &args);
            char path[1024];
            if (!error) error = of_node_full_path(args.np, path, sizeof(path));
            if (error) {
                u32 reference = 0;
                of_property_read_u32_index(node, lists[i].name, j, &reference);
                pr_err("dt: %s[%d] reference=%#x resolve_result=%d expected=0\n", lists[i].name, j, reference, error);
                continue;
            }
            char values[192] = "";
            int used = 0;
            for (int k = 0; k < args.args_count; k++)
                used += snprintf(values + used, sizeof(values) - used, " %#x", args.args[k]);
            pr_info("  %s[%d]: %s phandle=%#x args=%s\n", lists[i].name, j, path, args.np->phandle, values);
        }
    }
}
static unsigned int dump(struct device_node *node)
{
    unsigned int found = 0;
    const char *kind = classify(node);
    if (kind) {
        char path[1024];
        of_node_full_path(node, path, sizeof(path));
        const char *status;
        int status_error=of_property_read_string(node, "status", &status);
        int status_length=0;
        int status_present=of_find_property(node,"status",&status_length)!=NULL;
        if (status_error) status=status_present?"malformed":"missing";
        pr_info("dt: %s %s status=%s status_present=%u status_bytes=%d status_result=%d available=%u\n",
            kind,path,status,status_present,status_length,status_error,of_device_is_available(node));
        int length;
        const char *compat = of_get_property(node, "compatible", &length);
        for (int off = 0; compat && off < length;) {
            size_t n = strnlen(compat + off, length - off);
            if (n == (size_t)(length - off)) break;
            pr_info("  compatible: %s\n", compat + off);
            off += n + 1;
        }
        print_references(node);
        print_registers(node);
        print_cells(node, "interrupts");
        if (of_get_property(node, "interrupts-extended", NULL))
            print_cells(node, "interrupts-extended");
        found++;
    }
    struct device_node *child;
    for_each_child_of_node(node, child)
        found += dump(child);
    return found;
}
int gpud_dt(void)
{
    struct device_node *root = of_find_node_by_path("/");
    if (!root) {
        pr_err("dt: IODeviceTree root unavailable\n");
        return 1;
    }
    unsigned int found = dump(root);
    pr_info("dt: %u graphics nodes; reg values are /arm-io offsets; interrupt values are of_* cells\n", found);
    return found ? 0 : 1;
}
