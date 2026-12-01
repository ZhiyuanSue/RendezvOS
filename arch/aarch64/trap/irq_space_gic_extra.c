#include <arch/aarch64/gic/gic.h>
#include <arch/aarch64/trap/irq_space.h>
#include <rendezvos/limits.h>
#include <rendezvos/mm/allocator.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/trap/irq_space.h>

/*
 * GIC IAR INTID 1020–1023 (special / spurious): formula delivery like SPI
 * (local = INTID+64), but not in the SPI table. So use one irq_space; per-CPU
 * replicas so irq_global_find's owner cpu_id check succeeds on every core.
 *
 * global_irq_id = GIC_EXTRA_GID_BASE + cpu * GIC_EXTRA_NR_INTID
 *                 + (intid - GIC_EXTRA_INTID_START)
 * GIC_EXTRA_GID_BASE == GIC_NR_SPI_DEFAULT (ceiling after max SPI; HW may use fewer).
 */

extern int NR_CPU;
static struct irq_space *gic_extra_space;

static global_irq_id_t gic_extra_gid(cpu_id_t cpu_id, u32 intid)
{
        return (global_irq_id_t)GIC_EXTRA_GID_BASE
               + (global_irq_id_t)cpu_id * (global_irq_id_t)GIC_EXTRA_NR_INTID
               + (global_irq_id_t)(intid - (u32)GIC_EXTRA_INTID_START);
}

static struct arch_global_irq *
gic_extra_space_lookup_global_irq_id(struct irq_space *space,
                                     global_irq_id_t global_irq_id)
{
        struct arch_global_irq *entries = (struct arch_global_irq *)space->priv;

        if (!entries || !irq_space_covers(space, global_irq_id))
                return NULL;
        return &entries[global_irq_id - space->global_irq_id_base];
}

struct arch_global_irq *gic_extra_entry_from_local(cpu_id_t cpu_id,
                                                   local_irq_id_t local_irq_id)
{
        if (!gic_extra_space || cpu_id >= (cpu_id_t)RENDEZVOS_MAX_CPU_NUMBER)
                return NULL;
        u32 intid = (u32)AARCH64_TRAP_ID_TO_IRQ(local_irq_id);
        global_irq_id_t gid = gic_extra_gid(cpu_id, intid);
        return gic_extra_space_lookup_global_irq_id(gic_extra_space, gid);
}

static local_irq_id_t
gic_extra_space_choose_local(struct irq_space *space,
                             global_irq_id_t global_irq_id, cpu_id_t cpu_id)
{
        (void)space;
        if (global_irq_id < (global_irq_id_t)GIC_EXTRA_GID_BASE)
                return IRQ_LOCAL_ID_INVALID;
        global_irq_id_t idx =
                global_irq_id - (global_irq_id_t)GIC_EXTRA_GID_BASE;
        if (idx / (global_irq_id_t)GIC_EXTRA_NR_INTID
            != (global_irq_id_t)cpu_id)
                return IRQ_LOCAL_ID_INVALID;
        u32 intid = (u32)GIC_EXTRA_INTID_START
                    + (u32)(idx % (global_irq_id_t)GIC_EXTRA_NR_INTID);
        return (local_irq_id_t)AARCH64_IRQ_TO_TRAP_ID(intid);
}

static bool gic_extra_space_bind_local(struct irq_space *space, cpu_id_t cpu_id,
                                       local_irq_id_t local_irq_id,
                                       struct arch_global_irq *entry)
{
        (void)space;
        (void)cpu_id;
        (void)local_irq_id;
        (void)entry;
        return true;
}

static error_t gic_extra_space_enable(struct arch_global_irq *entry,
                                      enum irq_trigger trigger,
                                      enum irq_polarity polarity)
{
        (void)entry;
        (void)trigger;
        (void)polarity;
        return REND_SUCCESS;
}

static error_t gic_extra_space_disable(struct arch_global_irq *entry)
{
        (void)entry;
        return REND_SUCCESS;
}

static void gic_extra_space_destroy_priv(struct irq_space *space)
{
        struct allocator *cpu_kallocator;

        if (!space)
                return;
        if (gic_extra_space == space)
                gic_extra_space = NULL;
        if (!space->priv)
                return;
        cpu_kallocator = percpu(kallocator);
        if (cpu_kallocator && cpu_kallocator->m_free)
                cpu_kallocator->m_free(cpu_kallocator, space->priv);
        space->priv = NULL;
}

static void gic_extra_irq(struct trap_frame *tf)
{
        (void)tf;
}

error_t irq_space_gic_extra_register(void)
{
        if (NR_CPU <= 0 || NR_CPU > RENDEZVOS_MAX_CPU_NUMBER)
                return -E_IN_PARAM;

        size_t nr = (size_t)GIC_EXTRA_NR_INTID * (size_t)NR_CPU;
        struct allocator *cpu_kallocator = percpu(kallocator);
        if (!cpu_kallocator || !cpu_kallocator->m_alloc
            || !cpu_kallocator->m_free)
                return -E_RENDEZVOS;

        struct irq_space *space =
                cpu_kallocator->m_alloc(cpu_kallocator, sizeof(*space));
        if (!space)
                return -E_RENDEZVOS;
        struct arch_global_irq *entries =
                cpu_kallocator->m_alloc(cpu_kallocator, sizeof(*entries) * nr);
        if (!entries) {
                cpu_kallocator->m_free(cpu_kallocator, space);
                return -E_RENDEZVOS;
        }

        irq_space_common_init(space);
        space->priv = entries;
        space->global_irq_id_base = (global_irq_id_t)GIC_EXTRA_GID_BASE;
        space->nr_global_irq_id = nr;
        space->lookup_global_irq_id = gic_extra_space_lookup_global_irq_id;
        space->choose_local = gic_extra_space_choose_local;
        space->bind_local = gic_extra_space_bind_local;
        space->enable = gic_extra_space_enable;
        space->disable = gic_extra_space_disable;
        space->eoi = NULL;
        space->destroy_priv = gic_extra_space_destroy_priv;

        for (size_t i = 0; i < nr; i++)
                irq_global_entry_common_init(&entries[i], space);

        error_t e = irq_space_register(space);
        if (e != REND_SUCCESS) {
                cpu_kallocator->m_free(cpu_kallocator, entries);
                cpu_kallocator->m_free(cpu_kallocator, space);
                return e;
        }
        gic_extra_space = space;

        /*
         * Claim every CPU's replicas and install the same empty ISR.
         * register_irq_handler insists on owner==caller; here line is never
         * enabled as a device IRQ, so BSP may set soft state for all CPUs
         * (same rule as pre-enable migrate soft updates).
         */
        for (cpu_id_t cpu = 0; cpu < (cpu_id_t)NR_CPU; cpu++) {
                for (u32 off = 0; off < GIC_EXTRA_NR_INTID; off++) {
                        global_irq_id_t gid = gic_extra_gid(
                                cpu, (u32)GIC_EXTRA_INTID_START + off);
                        local_irq_id_t local;

                        e = irq_global_alloc(gid, cpu, &local);
                        if (e != REND_SUCCESS)
                                return e;
                        struct arch_global_irq *entry =
                                gic_extra_space_lookup_global_irq_id(space,
                                                                     gid);
                        if (!entry)
                                return -E_RENDEZVOS;
                        entry->irq_handler = gic_extra_irq;
                        irq_atomic_attr_store(&entry->irq_attr,
                                              irq_attr_set_used(IRQ_NO_ATTR));
                }
        }
        return REND_SUCCESS;
}
