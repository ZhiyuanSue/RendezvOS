#include <arch/aarch64/gic/gic.h>
#include <arch/aarch64/gic/gic_v2.h>
#include <arch/aarch64/gic/gic_v3.h>
#include <modules/log/log.h>
#include <common/string.h>
#include <rendezvos/device/device.h>

struct gic_chip gic;

error_t gic_dt_route_irq(u32 type, u32 irq_id_within_type, u32 flags,
                         u32 *intid_out, enum irq_trigger *trigger_out,
                         enum irq_polarity *polarity_out)
{
        u32 intid, trigger_bits;

        if (!intid_out)
                return -E_IN_PARAM;

        if (type == GIC_DT_TYPE_SPI)
                intid = (u32)GIC_SPI_START + irq_id_within_type;
        else if (type == GIC_DT_TYPE_PPI)
                intid = (u32)GIC_PPI_START + irq_id_within_type;
        else
                return -E_RENDEZVOS;

        *intid_out = intid;

        trigger_bits = flags & GIC_DT_IRQ_TRIGGER_MASK;
        if (trigger_bits
            & (GIC_DT_IRQ_EDGE_RISING | GIC_DT_IRQ_EDGE_FALLING)) {
                if (trigger_out)
                        *trigger_out = IRQ_TRIGGER_EDGE;
                if (polarity_out)
                        *polarity_out =
                                (trigger_bits & GIC_DT_IRQ_EDGE_FALLING) ?
                                        IRQ_POLARITY_ACTIVE_LOW :
                                        IRQ_POLARITY_ACTIVE_HIGH;
        } else {
                if (trigger_out)
                        *trigger_out = IRQ_TRIGGER_LEVEL;
                if (polarity_out)
                        *polarity_out = (trigger_bits & GIC_DT_IRQ_LEVEL_LOW) ?
                                                IRQ_POLARITY_ACTIVE_LOW :
                                                IRQ_POLARITY_ACTIVE_HIGH;
        }
        return REND_SUCCESS;
}

struct gic_dt_driver {
        const char *compatible;
        error_t (*bind)(struct dtb_device_node *node);
};

/*
 * First successful bind wins. List GICv2 before gic-v3 so odd firmware that
 * exposes both still prefers a working driver; a failed bind continues to the
 * next table entry. bind() maps MMIO and fills @c gic; HW bring-up is
 * gic.init_* later.
 */
static const struct gic_dt_driver gic_dt_drivers[] = {
        {"arm,cortex-a15-gic", gic_v2_bind},
        {"arm,cortex-a7-gic", gic_v2_bind},
        {"arm,cortex-a9-gic", gic_v2_bind},
        {"arm,gic-400", gic_v2_bind},
        {"arm,arm11mp-gic", gic_v2_bind},
        {"arm,gic-v3", gic_v3_bind},
        {/* sentinel */},
};

error_t gic_probe(void)
{
        for (const struct gic_dt_driver *drv = gic_dt_drivers; drv->compatible;
             drv++) {
                const struct device_match matches[] = {
                        { .type = DEVICE_MATCH_DT_COMPAT,
                          .str = drv->compatible },
                        { .type = DEVICE_MATCH_END },
                };
                struct device_node *dev =
                        device_find_matching(NULL, matches, NULL);
                struct dtb_device_node *node = device_to_dtb_node(dev);

                if (!node)
                        continue;

                print("[ GIC ] DT match \"%s\"\n", drv->compatible);
                error_t e = drv->bind(node);
                if (e != REND_SUCCESS) {
                        print("[ GIC ] bind failed for \"%s\" with error code %d\n",
                              drv->compatible,
                              (int)e);
                        memset(&gic, 0, sizeof(gic));
                        continue;
                }
                /* bind success ⇒ driver's static chip table installed. */
                print("[ GIC ] bound version %d\n", (int)gic.version);
                return REND_SUCCESS;
        }

        print("[ GIC ] no supported interrupt-controller in DT\n");
        return -E_REND_NOFOUND;
}
