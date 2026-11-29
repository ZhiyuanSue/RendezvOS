#include <arch/aarch64/gic/gic.h>
#include <arch/aarch64/trap/irq_space.h>
#include <rendezvos/error.h>

struct arch_global_irq *gic_spi_entry_from_local(cpu_id_t cpu_id,
                                                 local_irq_id_t local_irq_id);
struct arch_global_irq *gic_extra_entry_from_local(cpu_id_t cpu_id,
                                                   local_irq_id_t local_irq_id);
error_t irq_space_gic_spi_register(void);
error_t irq_space_gic_extra_register(void);

struct aarch64_irq_space_desc {
        u32 intid_lo;
        u32 intid_hi;
        error_t (*register_space)(void);
        struct arch_global_irq *(*entry_from_local)(
                cpu_id_t cpu_id, local_irq_id_t local_irq_id);
};

static const struct aarch64_irq_space_desc aarch64_irq_spaces[] = {
        {
                .intid_lo = GIC_SPI_START,
                .intid_hi = GIC_SPI_END,
                .register_space = irq_space_gic_spi_register,
                .entry_from_local = gic_spi_entry_from_local,
        },
        {
                .intid_lo = GIC_EXTRA_INTID_START,
                .intid_hi = GIC_EXTRA_INTID_END,
                .register_space = irq_space_gic_extra_register,
                .entry_from_local = gic_extra_entry_from_local,
        },
};

error_t arch_irq_spaces_register(void)
{
        for (size_t i = 0;
             i < sizeof(aarch64_irq_spaces) / sizeof(aarch64_irq_spaces[0]);
             i++) {
                error_t e = aarch64_irq_spaces[i].register_space();
                if (e != REND_SUCCESS)
                        return e;
        }
        return REND_SUCCESS;
}

struct arch_global_irq *arch_irq_entry_from_local(cpu_id_t cpu_id,
                                                  local_irq_id_t local_irq_id)
{
        size_t hw_irq = AARCH64_TRAP_ID_TO_IRQ(local_irq_id);
        for (size_t i = 0;
             i < sizeof(aarch64_irq_spaces) / sizeof(aarch64_irq_spaces[0]);
             i++) {
                const struct aarch64_irq_space_desc *desc =
                        &aarch64_irq_spaces[i];

                if (hw_irq >= (size_t)desc->intid_lo
                    && hw_irq <= (size_t)desc->intid_hi)
                        return desc->entry_from_local(cpu_id, local_irq_id);
        }
        return NULL;
}
