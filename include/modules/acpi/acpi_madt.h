#ifndef _ACPI_TABLE_MADT_H_
#define _ACPI_TABLE_MADT_H_
#include "acpi_table.h"
#include <common/stdbool.h>
struct acpi_table_madt {
        ACPI_TABLE_HEAD;
        u32 Local_int_ctrl_address;
        u32 flags;
#define MADT_PCAT_COMPAT 1
        char int_ctrl_structure[];
} __attribute__((packed));
#define MADT_CTRL_HEAD \
        u8 type;       \
        u8 length

struct madt_int_ctrl_head {
        MADT_CTRL_HEAD;
} __attribute__((packed));
enum madt_int_ctrl_type {
        madt_ctrl_type_Local_APIC,
        madt_ctrl_type_IO_APIC,
        madt_ctrl_type_Source_Override,
        madt_ctrl_type_NMI_Src,
        madt_ctrl_type_Local_APIC_NMI,
        madt_ctrl_type_Local_APIC_Addr_Override,
        madt_ctrl_type_IO_SAPIC,
        madt_ctrl_type_Local_SAPIC,
        madt_ctrl_type_Plt_Int_Src,
        madt_ctrl_type_Local_x2APIC,
        madt_ctrl_type_Local_x2APIC_NMI,
        madt_ctrl_type_GICC,
        madt_ctrl_type_GICD,
        madt_ctrl_type_GIC_MSI_Frame,
        madt_ctrl_type_GICR,
        madt_ctrl_type_GIC_ITS,
        madt_ctrl_type_Multiprocessor_wakeup,
        madt_ctrl_type_CORE_PIC,
        madt_ctrl_type_LIO_PIC,
        madt_ctrl_type_HT_PIC,
        madt_ctrl_type_EIO_PIC,
        madt_ctrl_type_MSI_PIC,
        madt_ctrl_type_BIO_PIC,
        madt_ctrl_type_LPC_PIC,
};
struct madt_Local_APIC { // type = 0
        MADT_CTRL_HEAD;
        u8 _ACPI_P_UID;
        u8 _APIC_ID;
        u32 flags;
#define Local_APIC_flags_enable         (1 << 0)
#define Local_APIC_flags_online_capable (1 << 1)
} __attribute__((packed));
struct madt_IO_APIC {
        MADT_CTRL_HEAD;
        u8 IO_APIC_ID;
        u8 res;
        u32 IO_APIC_Addr;
        u32 Global_Sys_Int_Base;
} __attribute__((packed));
struct madt_Source_Override {
        MADT_CTRL_HEAD;
        u8 Bus;
        u8 Source;
        u32 Global_Sys_Int;
        u16 flags; /*MPS INTI flags*/
} __attribute__((packed));

/*bit 0 and 1 represent for the polarity*/
#define MADT_SO_FLAG_POLARITY_MASK 0x3
#define MADT_SO_FLAG_POLARITY_CONF 0x0
#define MADT_SO_FLAG_POLARITY_HIGH 0x1
/*0x2 is reserved, and 0x0 means bus-defaulting, not set*/
#define MADT_SO_FLAG_POLARITY_LOW 0x3

/*bit 2 and 3 represent for the trigger mode*/
#define MADT_SO_FLAG_TRIGGER_OFF  2
#define MADT_SO_FLAG_TRIGGER_MASK 0xc
#define MADT_SO_FLAG_TRIGGER_CONF 0x0
#define MADT_SO_FLAG_TRIGGER_EDGE 0x4
/*0x8 is reserved, and 0x0 means bus-defaulting, not set*/
#define MADT_SO_FLAG_TRIGGER_LEVEL 0xc

/* for Spec only defined Bus 0, which means Source is a PIC-compatible IRQ. */
/* ISA means Industry Standard Architecture. */
#define MADT_SO_BUS_ISA 0u
/* for Bus 0 , only defined 0-15. */
#define MADT_SO_ISA_IRQ_MAX 16

/**
 * @brief Advance to next MADT interrupt-controller record by length.
 */
struct madt_int_ctrl_head*
get_next_ctrl_head(struct madt_int_ctrl_head* curr_ctrl_head);
/**
 * @brief True when walking past the last record .
 */
bool final_madt_int_ctrl_head(struct acpi_table_madt* madt_table,
                              struct madt_int_ctrl_head* curr_ctrl_head);
/**
 * @brief Iterate MADT @c int_ctrl_structure[] until past table end.
 */
#define for_each_madt_ctrl_head(madt_table)                                      \
        for (struct madt_int_ctrl_head* curr_ctrl_head =                         \
                     (struct madt_int_ctrl_head*)(((struct acpi_table_madt*)     \
                                                           madt_table)           \
                                                          ->int_ctrl_structure); \
             !final_madt_int_ctrl_head((struct acpi_table_madt*)madt_table,      \
                                       curr_ctrl_head);                          \
             curr_ctrl_head = get_next_ctrl_head(curr_ctrl_head))

#endif