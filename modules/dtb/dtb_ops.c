#include <common/stddef.h>
#include <common/string.h>
#include <common/types.h>
#include <modules/dtb/dev_tree.h>
#include <modules/dtb/dtb.h>
#include <modules/dtb/dtb_ops.h>
#include <modules/dtb/property.h>

static const void *dtb_ops_fdt;

struct dtb_device_node *
dtb_find_matching_node(struct dtb_device_node *from,
                       const struct dtb_device_id *matches,
                       const struct dtb_device_id **match_out)
{
        const struct dtb_device_id *id;
        struct dtb_device_node *node;

        if (!matches)
                return NULL;

        for (id = matches; id->compatible; id++) {
                node = dtb_node_find_by_compatible(from,
                                                   (char *)id->compatible);
                if (node) {
                        if (match_out)
                                *match_out = id;
                        return node;
                }
        }
        return NULL;
}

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

const struct device_ops dtb_device_ops = {
        .fill = dtb_ops_fill,
        .enable_hw = NULL,
        .disable_hw = NULL,
};
