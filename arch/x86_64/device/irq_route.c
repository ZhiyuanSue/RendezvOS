#include <arch/x86_64/acpi/arch_madt.h>
#include <modules/pci/dev_tree.h>
#include <rendezvos/device/device.h>

/**
 * x86: device IRQ route, from PCI Line filled in @c hwirq to GSI with trigger
 * and polarity.
 *
 * Today we only use @c madt_irq_route. Later may using ACPI @c _PRT .
 */
error_t arch_device_irq_route(struct device_node *dev, u32 specifier_index)
{
        gsi_id_t gsi;
        enum irq_trigger trigger;
        enum irq_polarity polarity;

        (void)specifier_index;
        if (!dev || !dev->res || dev->ops != &pci_device_ops)
                return REND_SUCCESS;

        struct dev_irq *irq = &dev->res->irq;
        if (irq->hwirq == DEV_HWIRQ_INVALID)
                return REND_SUCCESS;
        if (irq->hwirq > 0xffu)
                return -E_IN_PARAM;

        error_t err =
                madt_irq_route((u8)irq->hwirq, true, &gsi, &trigger, &polarity);
        if (err != REND_SUCCESS) {
                irq->hwirq = DEV_HWIRQ_INVALID;
                return REND_SUCCESS;
        }

        irq->hwirq = (hwirq_t)gsi;
        irq->trigger = trigger;
        irq->polarity = polarity;
        return REND_SUCCESS;
}
