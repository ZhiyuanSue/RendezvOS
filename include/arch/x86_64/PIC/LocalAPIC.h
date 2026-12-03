#ifndef _RENDEZVOS_LOCAL_APIC_H_
#define _RENDEZVOS_LOCAL_APIC_H_

#include <common/types.h>
#include <common/stdbool.h>
#include <arch/x86_64/sys_ctrl.h>
#include <rendezvos/time.h>
#define APIC_REG_SIZE 32
#define APIC_REG_ID   (0x2)
#define APIC_ID_MASK  (0xFF000000)
/*
        for apic id register, if xAPIC, only bit 31-24 is uesd, and all bit used
   for x2APIC
*/

#define APIC_REG_VERSION        (0x3)
#define APIC_VERSION_MASK       (0xFF)
#define APIC_MAX_LVT_ENTRY_MASK (0xFF << 16)
#define APCI_EOI_BC_SUPPORT     (0x1 << 24)

#define APIC_REG_TPR (0x8)
#define APIC_REG_PPR (0xA)
#define APIC_REG_EOI (0xB)
#define APIC_REG_LDR (0xD)
#define APIC_REG_DFR (0xE)
#define APIC_REG_SVR (0xF)

// spurious vector register
#define APIC_SVR_EOI_BC      (1 << 12)
#define APIC_SVR_FOCUS_CHECK (1 << 9)
#define APIC_SVR_SW_ENABLE   (1 << 8)
#define APIC_SVR_VEC_MASK    (0xFF)

#define APIC_REG_ISR_0 (0x10)
#define APIC_REG_ISR_1 (0x11)
#define APIC_REG_ISR_2 (0x12)
#define APIC_REG_ISR_3 (0x13)
#define APIC_REG_ISR_4 (0x14)
#define APIC_REG_ISR_5 (0x15)
#define APIC_REG_ISR_6 (0x16)
#define APIC_REG_ISR_7 (0x17)

#define APIC_REG_TMR_0 (0x18)
#define APIC_REG_TMR_1 (0x19)
#define APIC_REG_TMR_2 (0x1A)
#define APIC_REG_TMR_3 (0x1B)
#define APIC_REG_TMR_4 (0x1C)
#define APIC_REG_TMR_5 (0x1D)
#define APIC_REG_TMR_6 (0x1E)
#define APIC_REG_TMR_7 (0x1F)

#define APIC_REG_IRR_0 (0x20)
#define APIC_REG_IRR_1 (0x21)
#define APIC_REG_IRR_2 (0x22)
#define APIC_REG_IRR_3 (0x23)
#define APIC_REG_IRR_4 (0x24)
#define APIC_REG_IRR_5 (0x25)
#define APIC_REG_IRR_6 (0x26)
#define APIC_REG_IRR_7 (0x27)

#define APIC_REG_ESR              (0x28)
#define APIC_ESR_SEND_CHECK_ERR   (0x1 << 0)
#define APIC_ESR_RECV_CHECK_ERR   (0x1 << 1)
#define APIC_ESR_SEND_ACCEPT_ERR  (0x1 << 2)
#define APIC_ESR_RECV_ACCEPT_ERR  (0x1 << 3)
#define APIC_ESR_REDIRECTABLE_IPI (0x1 << 4)
#define APIC_ESR_SEND_ILLEGAL_VEC (0x1 << 5)
#define APIC_ESR_RECV_ILLEGAL_VEC (0x1 << 6)
#define APIC_ESR_ILLEGAL_REG_ADDR (0x1 << 7)

#define APIC_REG_LVT_CMCI (0x2F)
#define APIC_REG_ICR      (0x30)
#define APIC_REG_ICR_HIGH \
        (0x31) /*only used in xAPIC, no 831H MSR reg in x2APIC*/

#define APIC_ICR_VECTOR_MASK       (0xff)
#define APIC_ICR_DEL_MODE_SHIFT    (8)
#define APIC_ICR_DEL_MODE_FIXED    (0x0 << APIC_ICR_DEL_MODE_SHIFT)
#define APIC_ICR_DEL_MODE_LOW_PRIO (0x1 << APIC_ICR_DEL_MODE_SHIFT)
#define APIC_ICR_DEL_MODE_SMI      (0x2 << APIC_ICR_DEL_MODE_SHIFT)
#define APIC_ICR_DEL_MODE_NMI      (0x4 << APIC_ICR_DEL_MODE_SHIFT)
#define APIC_ICR_DEL_MODE_INIT     (0x5 << APIC_ICR_DEL_MODE_SHIFT)
#define APIC_ICR_DEL_MODE_START_UP (0x6 << APIC_ICR_DEL_MODE_SHIFT)
/* ICR bit 11: 0 = physical dest, 1 = logical dest */
#define APIC_ICR_DEST_PHYSICAL   (0x0)
#define APIC_ICR_DEST_LOGICAL    (0x1 << 11)
#define APIC_ICR_DELIVERY_STATUS (0x1 << 12)
/* ICR bit 14: 0 = de-assert, 1 = assert (for INIT etc.) */
#define APIC_ICR_LEVEL_DEASSERT (0x0)
#define APIC_ICR_LEVEL_ASSERT   (0x1 << 14)
/* ICR bit 15: 0 = edge, 1 = level trigger */
#define APIC_ICR_TRIGGER_EDGE             (0x0)
#define APIC_ICR_TRIGGER_LEVEL            (0x1 << 15)
#define APIC_ICR_DEST_SH_SHIFT            (18)
#define APIC_ICR_DEST_SH_NO               (0x0 << APIC_ICR_DEST_SH_SHIFT)
#define APIC_ICR_DEST_SH_SELF             (0x1 << APIC_ICR_DEST_SH_SHIFT)
#define APIC_ICR_DEST_SH_ALL_INCLUDE_SELF (0x2 << APIC_ICR_DEST_SH_SHIFT)
#define APIC_ICR_DEST_SH_ALL_EXCLUDE_SELF (0x3 << APIC_ICR_DEST_SH_SHIFT)

#define APIC_ICR_HIGH_DEST_FIELD_SHIFT (56)
#define APIC_ICR_HIGH_DEST_FIELD_MASKT (0xff << APIC_ICR_HIGH_DEST_FIELD_SHIFT)

#define APIC_REG_LVT_TIME   (0x32)
#define APIC_REG_LVT_THER   (0x33)
#define APIC_REG_LVT_PERF   (0x34)
#define APIC_REG_LVT_LINT_0 (0x35)
#define APIC_REG_LVT_LINT_1 (0x36)
#define APIC_REG_LVT_ERR    (0x37)

// Some LVT Value
#define APIC_LVT_TIMER_MODE_ONE_SHOT (0x0 << 17)
#define APIC_LVT_TIMER_MODE_PERIODIC (0x1 << 17)
#define APIC_LVT_TIMER_MODE_TSC_DDL  (0x2 << 17)
#define APIC_LVT_TIMER_MODE_MASK     (0x2 << 17)
#define APIC_LVT_MASKED              (0x00010000)
#define APIC_LVT_TRIGGER_MODE_LEVEL  (0x1 << 15)
#define APIC_LVT_REMOTE_IRR          (0x1 << 14)
#define APIC_LVT_INT_PIN_POLARITY    (0x1 << 13)
#define APIC_LVT_DEL_STATUS          (0x1 << 12)
#define APIC_LVT_DEL_MODE_FIXED      (0x0 << 8)
#define APIC_LVT_DEL_MODE_SMI        (0x2 << 8)
#define APIC_LVT_DEL_MODE_NMI        (0x4 << 8)
#define APIC_LVT_DEL_MODE_ExtINT     (0x7 << 8)
#define APIC_LVT_DEL_MODE_INIT       (0x5 << 8)
#define APIC_LVT_VECTOR_MASK         (0xFF)

#define APIC_REG_INIT_CNT (0x38)
#define APIC_REG_CURR_CNT (0x39)
#define APIC_REG_DCR      (0x3E)

// APIC_DCR_DIV_VALUE
#define APIC_DCR_DIV_1   (0b1011)
#define APIC_DCR_DIV_2   (0b0000)
#define APIC_DCR_DIV_4   (0b0001)
#define APIC_DCR_DIV_8   (0b0010)
#define APIC_DCR_DIV_16  (0b0011)
#define APIC_DCR_DIV_32  (0b1000)
#define APIC_DCR_DIV_64  (0b1001)
#define APIC_DCR_DIV_128 (0b1010)

#define APIC_REG_SELF_IPI (0x3F) /*only in x2APIC*/

#define APIC_REG_INDEX(reg_name) (APIC_REG_##reg_name)

#define xAPIC_MMIO_BASE               0xFEE00000
#define xAPIC_REG_PHY_ADDR(reg_index) (xAPIC_MMIO_BASE + reg_index * 0x10)
#define xAPIC_RD_REG(reg_name, vaddr_off)                                \
        (*((volatile u32 *)(xAPIC_REG_PHY_ADDR(APIC_REG_INDEX(reg_name)) \
                            + vaddr_off)))
#define xAPIC_WR_REG(reg_name, vaddr_off, value)                         \
        (*((volatile u32 *)(xAPIC_REG_PHY_ADDR(APIC_REG_INDEX(reg_name)) \
                            + vaddr_off)) = value)

#define x2APIC_MSR_BASE            0x800
#define x2APIC_REG_ADDR(reg_index) (x2APIC_MSR_BASE + reg_index)
#define x2APIC_RD_REG(reg_name, vaddr_off) \
        (rdmsr(x2APIC_REG_ADDR(APIC_REG_INDEX(reg_name))))
#define x2APIC_WR_REG(reg_name, vaddr_off, value) \
        (wrmsr(x2APIC_REG_ADDR(APIC_REG_INDEX(reg_name)), value))
#include <arch/x86_64/PIC/IRQ.h>
extern enum IRQ_type arch_irq_type;
#define APIC_RD_REG(reg_name, vaddr_off)                                    \
        ((arch_irq_type == xAPIC_IRQ) ? xAPIC_RD_REG(reg_name, vaddr_off) : \
                                        x2APIC_RD_REG(reg_name, vaddr_off))
#define APIC_WR_REG(reg_name, vaddr_off, value)             \
        ((arch_irq_type == xAPIC_IRQ) ?                     \
                 xAPIC_WR_REG(reg_name, vaddr_off, value) : \
                 x2APIC_WR_REG(reg_name, vaddr_off, value))
// this is used to r/w the 256bits, include isr tmr irr regs
enum lapic_vec_type {
        lapic_isr_type,
        lapic_tmr_type,
        lapic_irr_type,
};
bool lapic_get_vec(int bit, enum lapic_vec_type t);
void lapic_set_vec(int bit, enum lapic_vec_type t);
void lapic_clear_vec(int bit, enum lapic_vec_type t);

bool xAPIC_support(void);
bool x2APIC_support(void);
bool TSC_DDL_support(void);
bool ARAT_support(void);

/**
 * @brief Set IA32_APIC_BASE global enable (xAPIC MMIO mode).
 */
void enable_xAPIC(void);
/**
 * @brief Set IA32_APIC_BASE enable + x2APIC enable bits.
 */
void enable_x2APIC(void);
/**
 * @brief Clear APIC enable bits in IA32_APIC_BASE.
 */
void disable_APIC(void);

/**
 * @brief let the APIC to a init state
 */
void reset_APIC(void);
/**
 * @brief xAPIC only: set DFR as flat, set LDR bit0.
 */
void reset_xAPIC_LDR(void);

/*apic timer part*/
tick_t APIC_timer_calibration(void);
tick_t TSC_timer_calibration(void);

u64 APIC_timer_init(enum timer_type sys_timer_type);
tick_t APIC_timer_hz(enum timer_type sys_timer_type);
tick_t APIC_timer_read(enum timer_type sys_timer_type);
void APIC_timer_reset(enum timer_type sys_timer_type, tick_t next_event_gap);

/**
 * @brief Soft-enable LAPIC : register empty local spurious ISR, then SVR
 *        SW_ENABLE + spurious = @c ARCH_IRQ_ID_SPURIOUS (0x27).
 */
void software_enable_APIC(void);

/**
 * @brief Ensure physical 0xFEE00000 is identity-mapped UNCACHED (xAPIC only).
 *
 * Uses @c ensure_kernel_identity_range; skips if already identity.
 * Requires @c arch_irq_type == @c xAPIC_IRQ.
 *
 * @return true on success / already identity; false if not xAPIC or ensure
 * fails
 */
bool map_LAPIC(void);

/**
 * @brief Write Local APIC EOI register
 */
void APIC_EOI(void);

/**
 * @brief Send an IPI via ICR (bring-up INIT/SIPI or soft IPI).
 *
 * xAPIC:
 * - wait Delivery Status clear
 * - write ICR_HIGH (dest) then ICR_LOW(fires).
 * x2APIC: single 64-bit MSR write (no Delivery Status poll).
 *
 * @param dest_field Destination APIC ID when shorthand is NO
 * @param dest_sh    APIC_ICR_DEST_SH_*
 * @param trigger_mode APIC_ICR_TRIGGER_*
 * @param level      APIC_ICR_LEVEL_*
 * @param dest_mode  APIC_ICR_DEST_PHYSICAL / LOGICAL
 * @param del_mode   APIC_ICR_DEL_MODE_* (FIXED / INIT / START_UP / …)
 * @param vector     IDT vector
 *
 * @note @p dest_field is u8: placed at ICR bits [63:56], so x2APIC's 32-bit
 *       dest field [63:32] keeps [55:32] zero (and APIC id > 255 unsupported).
 */
void APIC_send_IPI(u8 dest_field, u32 dest_sh, u32 trigger_mode, u32 level,
                   u32 dest_mode, u32 del_mode, u32 vector);

#endif