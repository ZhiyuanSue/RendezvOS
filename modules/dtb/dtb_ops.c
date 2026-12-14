#include <common/stddef.h>
#include <common/string.h>
#include <common/types.h>
#include <modules/dtb/dev_tree.h>
#include <modules/dtb/dtb.h>
#include <modules/dtb/dtb_ops.h>
#include <modules/dtb/property.h>

static const void *dtb_ops_fdt;

void dtb_set_fdt(const void *fdt)
{
        dtb_ops_fdt = fdt;
}

error_t dtb_read_reg(const struct dtb_device_node *node, int index, u64 *addr,
                     u64 *size)
{
        int parent_offset = -1;

        if (!node || !addr || index < 0 || !dtb_ops_fdt)
                return -1;

        if (node->dev_node.node.parent) {
                struct dtb_device_node *parent =
                        container_of(node->dev_node.node.parent,
                                     struct dtb_device_node,
                                     dev_node.node);
                parent_offset = parent->fdt_offset;
        }

        return fdt_read_reg(dtb_ops_fdt,
                            node->fdt_offset,
                            parent_offset,
                            index,
                            property_types,
                            addr,
                            size);
}

/* @p dev->res already allocated by caller. */
static error_t dtb_ops_fill(struct device_node *dev, u32 irq_index)
{
        struct dtb_device_node *node = device_to_dtb_node(dev);
        struct dev_res *res;
        struct dev_irq *irq;
        u32 n_mmio = 0;
        u64 reg_addr, reg_len;

        if (!node || !dev->res)
                return -1;

        res = dev->res;

        while (dtb_read_reg(node, (int)n_mmio, &reg_addr, &reg_len) == 0) {
                if (n_mmio >= DEV_MMIO_MAX)
                        return -1;
                if (!reg_len)
                        return -1;
                res->mmios[n_mmio].paddr = (paddr)reg_addr;
                res->mmios[n_mmio].len = reg_len;
                res->mmios[n_mmio].vaddr = 0;
                n_mmio++;
        }
        res->n_mmio = n_mmio;

        (void)irq_index;
        irq = &res->irq;
        irq->hwirq = DEV_HWIRQ_INVALID;
        irq->trigger = IRQ_TRIGGER_LEVEL;
        irq->polarity = IRQ_POLARITY_ACTIVE_HIGH;
        return 0;
}

/** Per-node: compatible list has exact NUL-separated entry @p compatible. */
static bool dtb_match_compat(const struct dtb_device_node *node,
                             const char *compatible)
{
        struct property *prop;
        const char *property_name =
                property_types[PROPERTY_TYPE_COMPATIBLE].property_string;
        char *p;
        char *end;

        if (!node || !compatible)
                return false;
        prop = dtb_node_find_property(node,
                                      (char *)property_name,
                                      (int)strlen(property_name) + 1);
        if (!prop || !prop->data)
                return false;

        /*
         * DT "compatible" is a NUL-separated string list in [data, data+len).
         */
        p = prop->data;
        end = p + prop->len;
        while (p < end) {
                size_t max_len = (size_t)(end - p);
                size_t entry_len = strlen_s(p, max_len);

                if (entry_len == max_len)
                        break; /* no terminating NUL in remaining blob */
                if (!strcmp(p, compatible))
                        return true;
                p += entry_len + 1;
        }
        return false;
}

static bool dtb_match_device_type(const struct dtb_device_node *node,
                                  const char *type_name)
{
        struct property *prop;

        const char *property_name =
                property_types[PROPERTY_TYPE_DEVICE_TYPE].property_string;

        if (!node || !type_name)
                return false;
        prop = dtb_node_find_property(node,
                                      (char *)property_name,
                                      (int)strlen(property_name) + 1);
        return prop && prop->data && !strcmp(prop->data, type_name);
}

static bool dtb_ops_match(struct device_node *dev,
                          const struct device_match *target)
{
        struct dtb_device_node *node;

        if (!target || !target->str)
                return false;
        node = device_to_dtb_node(dev);
        if (!node)
                return false;

        switch (target->type) {
        case DEVICE_MATCH_DT_COMPAT:
                return dtb_match_compat(node, target->str);
        case DEVICE_MATCH_DT_NAME:
                return node->name && !strcmp(node->name, target->str);
        case DEVICE_MATCH_DT_TYPE:
                return dtb_match_device_type(node, target->str);
        default:
                return false;
        }
}

const struct device_ops dtb_device_ops = {
        .fill = dtb_ops_fill,
        .enable_hw = NULL,
        .disable_hw = NULL,
        .match = dtb_ops_match,
};
