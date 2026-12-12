#include <arch/aarch64/gic/gic.h>
#include <common/string.h>
#include <modules/dtb/dev_tree.h>
#include <modules/dtb/property.h>
#include <rendezvos/device/device.h>

/**
 * aarch64: read DT interrupts[specifier_index], decode via @c gic_dt_route_irq.
 * Optional / non-DTB → SUCCESS with @c hwirq left INVALID.
 */
error_t arch_device_irq_route(struct device_node *dev, u32 specifier_index)
{
        struct property *interrupts_prop;
        const char *interrupts_prop_name;
        u32 interrupt_cells[48];
        u32 cell_offset = specifier_index * 3u;
        u32 cells_needed = cell_offset + 3u;
        u32 intid;
        enum irq_trigger trigger;
        enum irq_polarity polarity;
        error_t err;

        if (!dev || !dev->res)
                return REND_SUCCESS;

        struct dev_irq *irq = &dev->res->irq;
        irq->hwirq = DEV_HWIRQ_INVALID;

        struct dtb_device_node *node = device_to_dtb_node(dev);
        if (!node)
                return REND_SUCCESS;
        if (cells_needed > 48u)
                return REND_SUCCESS;

        interrupts_prop_name =
                property_types[PROPERTY_TYPE_INTERRUPT].property_string;
        interrupts_prop = dtb_node_find_property(
                node, (char *)interrupts_prop_name,
                (int)strlen(interrupts_prop_name) + 1);
        if (!interrupts_prop
            || interrupts_prop->len < (int)(cells_needed * sizeof(u32)))
                return REND_SUCCESS;

        if (property_read_u32_arr(interrupts_prop, interrupt_cells,
                                  (int)cells_needed))
                return REND_SUCCESS;

        err = gic_dt_route_irq(interrupt_cells[cell_offset],
                               interrupt_cells[cell_offset + 1],
                               interrupt_cells[cell_offset + 2], &intid,
                               &trigger, &polarity);
        if (err != REND_SUCCESS)
                return REND_SUCCESS; /* optional or bad specifier */

        irq->hwirq = (hwirq_t)intid;
        irq->trigger = trigger;
        irq->polarity = polarity;
        return REND_SUCCESS;
}
