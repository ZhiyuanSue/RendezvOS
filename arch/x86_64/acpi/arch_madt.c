#include <common/stddef.h>
#include <arch/x86_64/acpi/arch_madt.h>
#include <arch/x86_64/PIC/IOAPIC.h>
#include <modules/log/log.h>
#include <rendezvos/smp/cpu_topology.h>
#include <rendezvos/smp/smp.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/mm/allocator.h>
#include <rendezvos/error.h>
#include <rendezvos/limits.h>

struct acpi_table_madt *madt_table;
extern int NR_CPU;

/*
 * OS-side record of MADT Source Override.
 * Spec layout remains madt_Source_Override in modules/acpi.
 * Empty slot using gsi == GSI_ID_INVALID (GSI 0 is a legal override target).
 */
struct madt_so_entry {
        gsi_id_t gsi;
        u16 flags;
};

static struct madt_so_entry madt_so_table[MADT_SO_ISA_IRQ_MAX];

static void add_madt_so_record(const struct madt_Source_Override *so_entry)
{
        if (so_entry->Bus != MADT_SO_BUS_ISA)
                return;
        if (so_entry->Source >= MADT_SO_ISA_IRQ_MAX)
                return;
        madt_so_table[so_entry->Source].gsi =
                (gsi_id_t)so_entry->Global_Sys_Int;
        madt_so_table[so_entry->Source].flags = so_entry->flags;
}

/*
 * Decode the source override flags to the irq trigger or polarity attribute.
 */
static void decode_madt_so_flag(u16 flags, bool pci_bus,
                                enum irq_trigger *trigger_out,
                                enum irq_polarity *polarity_out)
{
        /* bus defaults value: [0] = ISA, [1] = PCI  */
        static const u16 confirm_polarity[2] = {
                MADT_SO_FLAG_POLARITY_HIGH,
                MADT_SO_FLAG_POLARITY_LOW,
        };
        static const u16 confirm_trigger[2] = {
                MADT_SO_FLAG_TRIGGER_EDGE,
                MADT_SO_FLAG_TRIGGER_LEVEL,
        };
        static const enum irq_polarity polarity_table[4] = {
                IRQ_POLARITY_ACTIVE_HIGH, /* 0: unused after expand */
                IRQ_POLARITY_ACTIVE_HIGH, /* 1: high */
                IRQ_POLARITY_ACTIVE_HIGH, /* 2: unused after expand */
                IRQ_POLARITY_ACTIVE_LOW, /* 3: low */
        };
        static const enum irq_trigger trigger_table[4] = {
                IRQ_TRIGGER_EDGE, /* 0: unused after expand */
                IRQ_TRIGGER_EDGE, /* 1: edge */
                IRQ_TRIGGER_EDGE, /* 2: unused after expand */
                IRQ_TRIGGER_LEVEL, /* 3: level */
        };
        u16 polarity_bits = flags & MADT_SO_FLAG_POLARITY_MASK;
        u16 trigger_bits = flags & MADT_SO_FLAG_TRIGGER_MASK;

        if (polarity_bits == MADT_SO_FLAG_POLARITY_CONF)
                polarity_bits = confirm_polarity[pci_bus];
        if (trigger_bits == MADT_SO_FLAG_TRIGGER_CONF)
                trigger_bits = confirm_trigger[pci_bus];

        if (polarity_out)
                *polarity_out = polarity_table[polarity_bits];
        if (trigger_out)
                *trigger_out =
                        trigger_table[trigger_bits >> MADT_SO_FLAG_TRIGGER_OFF];
}

error_t madt_irq_route(u8 irq_line, bool pci_bus, gsi_id_t *gsi_out,
                              enum irq_trigger *trig_out,
                              enum irq_polarity *pol_out)
{
        if (!gsi_out)
                return -E_IN_PARAM;
        if (irq_line == 0xff)
                return -E_IN_PARAM;
        u16 flags = 0;

        if (irq_line < MADT_SO_ISA_IRQ_MAX
            && madt_so_table[irq_line].gsi != GSI_ID_INVALID) {
                *gsi_out = madt_so_table[irq_line].gsi;
                flags = madt_so_table[irq_line].flags;
        } else {
                *gsi_out = (gsi_id_t)irq_line;
        }
        decode_madt_so_flag(flags, pci_bus, trig_out, pol_out);
        return REND_SUCCESS;
}

static void ioapics_sort_by_gsi_base(void)
{
        for (size_t i = 1; i < nr_ioapics; i++) {
                struct ioapic key = ioapics[i];
                size_t j = i;

                while (j > 0 && ioapics[j - 1].gsi_base > key.gsi_base) {
                        ioapics[j] = ioapics[j - 1];
                        j--;
                }
                ioapics[j] = key;
        }
}

error_t arch_parser_madt(void)
{
        struct allocator *cpu_kallocator;
        struct ioapic *ioapic_entry;

        NR_CPU = 1;
        for (int i = 0; i < RENDEZVOS_MAX_CPU_NUMBER; i++)
                per_cpu(CPU_STATE, i) = no_cpu;

        per_cpu(CPU_STATE, BSP_ID) = cpu_disable;

        for (u8 i = 0; i < MADT_SO_ISA_IRQ_MAX; i++)
                madt_so_table[i].gsi = GSI_ID_INVALID;

        /* Pass 1: Local APIC → logical map + count IOAPIC entries. */
        for_each_madt_ctrl_head(madt_table)
        {
                print("curr ctrl head type %d\n", curr_ctrl_head->type);
                switch (curr_ctrl_head->type) {
                case madt_ctrl_type_Local_APIC: {
                        struct madt_Local_APIC *lapic =
                                (struct madt_Local_APIC *)curr_ctrl_head;
                        cpu_hwid_t apic_id = (cpu_hwid_t)lapic->_APIC_ID;

                        if (!(lapic->flags & Local_APIC_flags_enable)) {
                                print("Local APIC id %d disabled in MADT, skip\n",
                                      (int)apic_id);
                                break;
                        }
                        print("Local APIC id is %d\n", (int)apic_id);
                        if (apic_id == cpu_hw_id(BSP_ID))
                                break;
                        if (NR_CPU >= RENDEZVOS_MAX_CPU_NUMBER)
                                break;
#ifdef NR_CPUS
                        if (NR_CPU >= NR_CPUS)
                                break;
#endif
                        set_cpu_hw_id((cpu_id_t)NR_CPU, apic_id);
                        per_cpu(CPU_STATE, NR_CPU) = cpu_disable;
                        NR_CPU++;
                        break;
                }
                case madt_ctrl_type_IO_APIC:
                        nr_ioapics++;
                        break;
                case madt_ctrl_type_Source_Override:
                        break;
                default:
                        break;
                }
        }

        /* ACPI allows zero IOAPIC */
        if (nr_ioapics) {
                cpu_kallocator = per_cpu(kallocator, BSP_ID);
                if (!cpu_kallocator || !cpu_kallocator->m_alloc) {
                        print("[ MADT ] ERROR: no kallocator for ioapics\n");
                        nr_ioapics = 0;
                        return -E_RENDEZVOS;
                }
                ioapics = cpu_kallocator->m_alloc(
                        cpu_kallocator, sizeof(struct ioapic) * nr_ioapics);
                if (!ioapics) {
                        print("[ MADT ] ERROR: ioapics alloc failed\n");
                        nr_ioapics = 0;
                        return -E_RENDEZVOS;
                }
        } else {
                print("[ MADT ] no IOAPIC entries\n");
        }

        /* Pass 2: fill IOAPIC descriptors + ISA IRQ Source Override table;
         * other types later. */
        ioapic_entry = ioapics;
        for_each_madt_ctrl_head(madt_table)
        {
                switch (curr_ctrl_head->type) {
                case madt_ctrl_type_IO_APIC: {
                        struct madt_IO_APIC *madt_io =
                                (struct madt_IO_APIC *)curr_ctrl_head;

                        ioapic_entry->ioapic_id = madt_io->IO_APIC_ID;
                        ioapic_entry->mmio_phy_base =
                                (paddr)madt_io->IO_APIC_Addr;
                        ioapic_entry->gsi_base =
                                (gsi_id_t)madt_io->Global_Sys_Int_Base;
                        ioapic_entry++;
                        break;
                }
                case madt_ctrl_type_Source_Override: {
                        add_madt_so_record(
                                (struct madt_Source_Override *)curr_ctrl_head);
                        break;
                }
                default:
                        break;
                }
        }

        if (nr_ioapics)
                ioapics_sort_by_gsi_base();
        return REND_SUCCESS;
}
