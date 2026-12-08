/*
 * x86_64 MADT consumption (signature in RSDP table is still "APIC").
 */
#ifndef _ARCH_X86_64_ACPI_ARCH_MADT_H_
#define _ARCH_X86_64_ACPI_ARCH_MADT_H_

#include <modules/acpi/acpi_madt.h>
#include <arch/x86_64/PIC/IOAPIC.h>
#include <rendezvos/error.h>
#include <rendezvos/trap/trap_common.h>

extern struct acpi_table_madt *madt_table;

/**
 * @brief Walk MADT records (now only Local APIC, IOAPIC, Interrupt Source
 * Override).
 */
error_t arch_parser_madt(void);

/**
 * @brief Route a PIC-compatible IRQ line to GSI and get trigger and polarity.
 *
 * If the irq line is a PIC-compatible irq line and have source override record,
 * it will be route to the record. Otherwise just directly map.
 */
error_t madt_irq_route(u8 irq_line, bool pci_bus, gsi_id_t *gsi_out,
                       enum irq_trigger *trigger_out,
                       enum irq_polarity *polarity_out);

#endif
