#include <arch/x86_64/PIC/APIC.h>
#include <arch/x86_64/PIC/IRQ.h>
#include <arch/x86_64/cpuinfo.h>
#include <arch/x86_64/msr.h>
#include <arch/x86_64/sync/barrier.h>
#include <arch/x86_64/sys_ctrl.h>
#include <arch/x86_64/trap/trap.h>
#include <common/types.h>
#include <common/bit.h>
#include <modules/log/log.h>
#include <rendezvos/error.h>
#include <rendezvos/mm/map_handler.h>
#include <rendezvos/mm/mm_kernel_utils.h>
#include <rendezvos/mm/vmm.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/time.h>
#include <rendezvos/trap/trap.h>
inline bool xAPIC_support(void)
{
        return (cpu_info.feature_2 & X86_CPUID_FEATURE_EDX_APIC);
}
inline bool x2APIC_support(void)
{
        return (cpu_info.feature_1 & X86_CPUID_FEATURE_ECX_x2APIC);
}
inline bool TSC_DDL_support(void)
{
        return (cpu_info.feature_1 & X86_CPUID_FEATURE_ECX_TSC_Deadline);
}
inline bool ARAT_support(void)
{
        return (cpu_info.thermal_eax & X86_CPUID_THERMAL_EAX_ARAT);
}
inline void enable_xAPIC(void)
{
        u64 APIC_BASE_val;

        APIC_BASE_val = rdmsr(IA32_APIC_BASE_addr);
        APIC_BASE_val = set_mask_u64(APIC_BASE_val, IA32_APIC_BASE_X_ENABLE);
        wrmsr(IA32_APIC_BASE_addr, APIC_BASE_val);
}
inline void enable_x2APIC(void)
{
        u64 APIC_BASE_val;

        APIC_BASE_val = rdmsr(IA32_APIC_BASE_addr);
        APIC_BASE_val = set_mask_u64(APIC_BASE_val,
                                     IA32_APIC_BASE_X_ENABLE
                                             | IA32_APIC_BASE_X2_ENABLE);
        wrmsr(IA32_APIC_BASE_addr, APIC_BASE_val);
}
inline void disable_APIC(void)
{
        u64 APIC_BASE_val;

        APIC_BASE_val = rdmsr(IA32_APIC_BASE_addr);
        APIC_BASE_val = clear_mask_u64(APIC_BASE_val,
                                       (IA32_APIC_BASE_X_ENABLE
                                        | IA32_APIC_BASE_X2_ENABLE));
        wrmsr(IA32_APIC_BASE_addr, APIC_BASE_val);
}
void reset_xAPIC_LDR(void)
{
        // DFR is not used in x2APIC mode, and LDR is read only in x2APIC mode
        xAPIC_WR_REG(DFR, KERNEL_VIRT_OFFSET, 0xFFFFFFFF);
        u32 ldr_val = APIC_RD_REG(LDR, KERNEL_VIRT_OFFSET);
        ldr_val = set_mask_u32(ldr_val, 0xFFFFFF);
        ldr_val = ldr_val | 1;
        xAPIC_WR_REG(LDR, KERNEL_VIRT_OFFSET, ldr_val);
}
void reset_APIC(void)
{
        APIC_WR_REG(LVT_TIME, KERNEL_VIRT_OFFSET, APIC_LVT_MASKED);
        APIC_WR_REG(LVT_PERF, KERNEL_VIRT_OFFSET, APIC_LVT_DEL_MODE_NMI);
        APIC_WR_REG(LVT_LINT_0, KERNEL_VIRT_OFFSET, APIC_LVT_MASKED);
        APIC_WR_REG(LVT_LINT_1, KERNEL_VIRT_OFFSET, APIC_LVT_MASKED);
        APIC_WR_REG(TPR, KERNEL_VIRT_OFFSET, 0);
}
static void lapic_spurious_irq(struct trap_frame *tf)
{
        (void)tf;
}

void software_enable_APIC(void)
{
        u32 spurious_vec_reg_val;
        u32 spurious_vec_irq_num = ARCH_IRQ_ID_SPURIOUS;

        register_irq_handler(ARCH_IRQ_ID_SPURIOUS,
                             percpu(cpu_number),
                             lapic_spurious_irq,
                             IRQ_NO_ATTR);

        spurious_vec_reg_val = APIC_RD_REG(SVR, KERNEL_VIRT_OFFSET);

        spurious_vec_reg_val =
                set_mask_u32(spurious_vec_reg_val, APIC_SVR_SW_ENABLE);
        spurious_vec_reg_val =
                clear_mask_u32(spurious_vec_reg_val, APIC_SVR_VEC_MASK);
        spurious_vec_reg_val =
                set_mask_u32(spurious_vec_reg_val, spurious_vec_irq_num);

        APIC_WR_REG(SVR, KERNEL_VIRT_OFFSET, spurious_vec_reg_val);
}
bool map_LAPIC(void)
{
        if (arch_irq_type != xAPIC_IRQ)
                return false; /* only xAPIC needs MMIO */

        const ENTRY_FLAGS_t lapic_flags = PAGE_ENTRY_UNCACHED
                                          | PAGE_ENTRY_GLOBAL | PAGE_ENTRY_READ
                                          | PAGE_ENTRY_VALID | PAGE_ENTRY_WRITE;

        error_t error = ensure_kernel_identity_range(percpu(current_vspace),
                                                     xAPIC_MMIO_BASE,
                                                     PAGE_SIZE,
                                                     lapic_flags,
                                                     &percpu(Map_Handler));
        if (error != REND_SUCCESS) {
                print("[ LAPIC ] ERROR: ensure identity map failed\n");
                return false;
        }
        return true;
}

static tick_t apic_hz_per_second;
static tick_t tsc_hz_per_second;
#define APIC_CALIBRATE_MS   25
#define APIC_CALIBRATE_TIME 10
// Here we use PIT to calibration
// if possible, use HPET instead
tick_t APIC_timer_calibration(void)
{
        u32 timer_value = 0;
        u32 hz_cnt = 0;
        u64 total_hz_cnt = 0;

        timer_value = set_mask_u32(timer_value, arch_get_timer_irq_num(false));
        // first set to one shot mode
        timer_value = set_mask_u32(timer_value, APIC_LVT_TIMER_MODE_ONE_SHOT);
        APIC_WR_REG(DCR, KERNEL_VIRT_OFFSET, APIC_DCR_DIV_16);

        for (int i = 0; i < APIC_CALIBRATE_TIME; i++) {
                APIC_WR_REG(LVT_TIME, KERNEL_VIRT_OFFSET, timer_value);
                APIC_WR_REG(INIT_CNT, KERNEL_VIRT_OFFSET, 0xFFFFFFFF);
                PIT_mdelay(APIC_CALIBRATE_MS);
                APIC_WR_REG(LVT_TIME,
                            KERNEL_VIRT_OFFSET,
                            set_mask_u32(timer_value, APIC_LVT_MASKED));
                hz_cnt = APIC_RD_REG(CURR_CNT, KERNEL_VIRT_OFFSET);
                hz_cnt = -hz_cnt;
                hz_cnt = hz_cnt << 4;
                hz_cnt = hz_cnt * (1000 / APIC_CALIBRATE_MS);
                total_hz_cnt += hz_cnt;
        }
        total_hz_cnt = total_hz_cnt / APIC_CALIBRATE_TIME;
        print("apic hz count is about %d.%03d MHZ\n",
              (total_hz_cnt / (1000 * 1000)),
              (total_hz_cnt / 1000) % 1000);
        apic_hz_per_second = total_hz_cnt;
        return total_hz_cnt;
}
tick_t TSC_timer_calibration(void)
{
        tick_t tsc_count = 0;
        tick_t tsc_start, tsc_end;
        u32 hz_cnt = 0;
        u64 total_hz_cnt = 0;

        for (int i = 0; i < APIC_CALIBRATE_TIME; i++) {
                tsc_start = rdtsc();
                PIT_mdelay(APIC_CALIBRATE_MS);
                tsc_end = rdtsc();
                tsc_count = tsc_end - tsc_start;
                hz_cnt = tsc_count * 1000ULL / APIC_CALIBRATE_MS;
                total_hz_cnt += hz_cnt;
        }
        total_hz_cnt /= APIC_CALIBRATE_TIME;
        print("apic(tsc) hz count is about %d.%03d MHZ\n",
              (total_hz_cnt / (1000 * 1000)),
              (total_hz_cnt / 1000) % 1000);
        tsc_hz_per_second = total_hz_cnt;
        return total_hz_cnt;
}
DEFINE_PER_CPU(tick_t, apic_timer_base);
DEFINE_PER_CPU(tick_t, apic_timer_gap);
u64 APIC_timer_init(enum timer_type sys_timer_type)
{
        u32 lvt_timer_val = 0;
        u32 init_cnt;
        if (sys_timer_type == TIMER_TYPE_X86_TSC_DDL) {
                init_cnt = (tsc_hz_per_second / INT_PER_SECOND);
                lvt_timer_val = set_mask_u32(lvt_timer_val,
                                             arch_get_timer_irq_num(false));
                lvt_timer_val = set_mask_u32(lvt_timer_val,
                                             APIC_LVT_TIMER_MODE_TSC_DDL);
        } else { /* periodic or one shot*/
                init_cnt = (apic_hz_per_second / INT_PER_SECOND) >> 4;
                lvt_timer_val = set_mask_u32(lvt_timer_val,
                                             arch_get_timer_irq_num(false));
                if (sys_timer_type == TIMER_TYPE_PERIODIC) {
                        lvt_timer_val = set_mask_u32(
                                lvt_timer_val, APIC_LVT_TIMER_MODE_PERIODIC);
                } else if (sys_timer_type == TIMER_TYPE_ONE_SHOT) {
                        lvt_timer_val = set_mask_u32(
                                lvt_timer_val, APIC_LVT_TIMER_MODE_ONE_SHOT);
                } else {
                        ;
                }
                percpu(apic_timer_base) = 0;
                percpu(apic_timer_gap) = init_cnt;
                APIC_WR_REG(INIT_CNT, KERNEL_VIRT_OFFSET, init_cnt);
                APIC_WR_REG(DCR, KERNEL_VIRT_OFFSET, APIC_DCR_DIV_16);
        }
        APIC_WR_REG(LVT_TIME, KERNEL_VIRT_OFFSET, lvt_timer_val);
        if (sys_timer_type == TIMER_TYPE_X86_TSC_DDL) {
                /* SDM 10.5.4.1: in xAPIC mode an MFENCE is required between
                 * the LVT Timer MMIO write (mode switch to TSC-deadline) and
                 * the IA32_TSC_DEADLINE WRMSR. x2APIC mode needs no fence
                 * (both are WRMSR, ordered by the processor). */
                if (arch_irq_type == xAPIC_IRQ)
                        mfence();
                APIC_timer_reset(sys_timer_type, init_cnt);
        }
        return (u64)init_cnt;
}
inline tick_t APIC_timer_hz(enum timer_type sys_timer_type)
{
        if (sys_timer_type == TIMER_TYPE_X86_TSC_DDL) {
                return tsc_hz_per_second;
        } else {
                return apic_hz_per_second >> 4;
        }
}
inline tick_t APIC_timer_read(enum timer_type sys_timer_type)
{
        if (sys_timer_type == TIMER_TYPE_X86_TSC_DDL) {
                return rdtsc();
        } else {
                return percpu(apic_timer_base) + percpu(apic_timer_gap)
                       - (tick_t)APIC_RD_REG(CURR_CNT, KERNEL_VIRT_OFFSET);
        }
}
inline void APIC_timer_reset(enum timer_type sys_timer_type, u64 next_event_gap)
{
        if (sys_timer_type == TIMER_TYPE_X86_TSC_DDL) {
                u64 tsc_time = rdtsc();
                tsc_time += next_event_gap;
                wrmsrq(IA32_TSC_DEADLINE, tsc_time);
        } else if (sys_timer_type == TIMER_TYPE_ONE_SHOT) {
                percpu(apic_timer_base) += percpu(apic_timer_gap);
                percpu(apic_timer_gap) = next_event_gap;
                APIC_WR_REG(INIT_CNT, KERNEL_VIRT_OFFSET, next_event_gap);
        } else {
                /*only record the timer add for periodic type*/
                percpu(apic_timer_base) += percpu(apic_timer_gap);
                percpu(apic_timer_gap) = next_event_gap;
        }
}
u64 isr_reg[8] = {
        APIC_REG_ISR_0,
        APIC_REG_ISR_1,
        APIC_REG_ISR_2,
        APIC_REG_ISR_3,
        APIC_REG_ISR_4,
        APIC_REG_ISR_5,
        APIC_REG_ISR_6,
        APIC_REG_ISR_7,
};
u64 tmr_reg[8] = {
        APIC_REG_TMR_0,
        APIC_REG_TMR_1,
        APIC_REG_TMR_2,
        APIC_REG_TMR_3,
        APIC_REG_TMR_4,
        APIC_REG_TMR_5,
        APIC_REG_TMR_6,
        APIC_REG_TMR_7,
};
u64 irr_reg[8] = {
        APIC_REG_IRR_0,
        APIC_REG_IRR_1,
        APIC_REG_IRR_2,
        APIC_REG_IRR_3,
        APIC_REG_IRR_4,
        APIC_REG_IRR_5,
        APIC_REG_IRR_6,
        APIC_REG_IRR_7,
};
bool lapic_get_vec(int bit, enum lapic_vec_type t)
{
        if (bit < 0 || bit > 255)
                return false;
        int index = bit / APIC_REG_SIZE;
        int offset = bit % APIC_REG_SIZE;
        u32 reg_val = 0;

        if (arch_irq_type == xAPIC_IRQ) {
                if (t == lapic_isr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(isr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                } else if (t == lapic_tmr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(tmr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                } else if (t == lapic_irr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(irr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                } else {
                        return false;
                }
        } else if (arch_irq_type == x2APIC_IRQ) {
                if (t == lapic_isr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(isr_reg[index]));
                } else if (t == lapic_tmr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(tmr_reg[index]));
                } else if (t == lapic_irr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(irr_reg[index]));
                } else {
                        return false;
                }
        } else {
                return false;
        }
        return (reg_val & BIT_U32(offset)) != 0;
}
void lapic_set_vec(int bit, enum lapic_vec_type t)
{
        if (bit < 0 || bit > 255)
                return;
        int index = bit / APIC_REG_SIZE;
        int offset = bit % APIC_REG_SIZE;
        u32 reg_val = 0;
        if (arch_irq_type == xAPIC_IRQ) {
                if (t == lapic_isr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(isr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                        reg_val = set_bit_u32(reg_val, offset);
                        (*((u32 *)(xAPIC_REG_PHY_ADDR(isr_reg[index])
                                   + KERNEL_VIRT_OFFSET))) = reg_val;
                } else if (t == lapic_tmr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(tmr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                        reg_val = set_bit_u32(reg_val, offset);
                        (*((u32 *)(xAPIC_REG_PHY_ADDR(tmr_reg[index])
                                   + KERNEL_VIRT_OFFSET))) = reg_val;
                } else if (t == lapic_irr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(irr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                        reg_val = set_bit_u32(reg_val, offset);
                        (*((u32 *)(xAPIC_REG_PHY_ADDR(irr_reg[index])
                                   + KERNEL_VIRT_OFFSET))) = reg_val;
                } else {
                        return;
                }
        } else if (arch_irq_type == x2APIC_IRQ) {
                if (t == lapic_isr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(isr_reg[index]));
                        reg_val = set_bit_u32(reg_val, offset);
                        wrmsr(x2APIC_REG_ADDR(isr_reg[index]), reg_val);
                } else if (t == lapic_tmr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(tmr_reg[index]));
                        reg_val = set_bit_u32(reg_val, offset);
                        wrmsr(x2APIC_REG_ADDR(tmr_reg[index]), reg_val);
                } else if (t == lapic_irr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(irr_reg[index]));
                        reg_val = set_bit_u32(reg_val, offset);
                        wrmsr(x2APIC_REG_ADDR(irr_reg[index]), reg_val);
                } else {
                        return;
                }
        }
}
void lapic_clear_vec(int bit, enum lapic_vec_type t)
{
        if (bit < 0 || bit > 255)
                return;
        int index = bit / APIC_REG_SIZE;
        int offset = bit % APIC_REG_SIZE;
        u32 reg_val = 0;
        if (arch_irq_type == xAPIC_IRQ) {
                if (t == lapic_isr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(isr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                        reg_val = clear_bit_u32(reg_val, offset);
                        (*((u32 *)(xAPIC_REG_PHY_ADDR(isr_reg[index])
                                   + KERNEL_VIRT_OFFSET))) = reg_val;
                } else if (t == lapic_tmr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(tmr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                        reg_val = clear_bit_u32(reg_val, offset);
                        (*((u32 *)(xAPIC_REG_PHY_ADDR(tmr_reg[index])
                                   + KERNEL_VIRT_OFFSET))) = reg_val;
                } else if (t == lapic_irr_type) {
                        reg_val = (*((u32 *)(xAPIC_REG_PHY_ADDR(irr_reg[index])
                                             + KERNEL_VIRT_OFFSET)));
                        reg_val = clear_bit_u32(reg_val, offset);
                        (*((u32 *)(xAPIC_REG_PHY_ADDR(irr_reg[index])
                                   + KERNEL_VIRT_OFFSET))) = reg_val;
                } else {
                        return;
                }
        } else if (arch_irq_type == x2APIC_IRQ) {
                if (t == lapic_isr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(isr_reg[index]));
                        reg_val = clear_bit_u32(reg_val, offset);
                        wrmsr(x2APIC_REG_ADDR(isr_reg[index]), reg_val);
                } else if (t == lapic_tmr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(tmr_reg[index]));
                        reg_val = clear_bit_u32(reg_val, offset);
                        wrmsr(x2APIC_REG_ADDR(tmr_reg[index]), reg_val);
                } else if (t == lapic_irr_type) {
                        reg_val = rdmsr(x2APIC_REG_ADDR(irr_reg[index]));
                        reg_val = clear_bit_u32(reg_val, offset);
                        wrmsr(x2APIC_REG_ADDR(irr_reg[index]), reg_val);
                } else {
                        return;
                }
        }
}
void APIC_EOI(void)
{
        APIC_WR_REG(EOI, KERNEL_VIRT_OFFSET, 0);
}
void APIC_send_IPI(u8 dest_field, u32 dest_sh, u32 trigger_mode, u32 level,
                   u32 dest_mode, u32 del_mode, u32 vector)
{
        /*
                here we must deal with the x2APIC case
                for the x2APIC mode, no ICR high reg
                and ICR reg is a 64 bit MSR reg, so they are different
        */
        u64 icr_value = 0;
        icr_value |= dest_sh | del_mode | vector | dest_mode | level
                     | trigger_mode
                     | (((u64)dest_field) << APIC_ICR_HIGH_DEST_FIELD_SHIFT);
        if (arch_irq_type == xAPIC_IRQ) {
                u32 icr_low_value = icr_value & 0xffffffff;
                u32 icr_high_value = (icr_value >> 32) & 0xffffffff;
                /*
                 * For xAPIC, if a ICR bit 12 is set, the previous IPI is left
                 * on the target CPU, we must wait. But it's not used for
                 * x2APIC, no ICR read and wait need.
                 */
                while (xAPIC_RD_REG(ICR, KERNEL_VIRT_OFFSET)
                       & APIC_ICR_DELIVERY_STATUS) {
                        arch_cpu_relax();
                }
                /*The write of ICR LOW will send ipi, so we must write high
                 * first*/
                xAPIC_WR_REG(ICR_HIGH, KERNEL_VIRT_OFFSET, icr_high_value);
                xAPIC_WR_REG(ICR, KERNEL_VIRT_OFFSET, icr_low_value);
        } else if (arch_irq_type == x2APIC_IRQ) {
                x2APIC_WR_REG(ICR, KERNEL_VIRT_OFFSET, icr_value);
        } else {
                /*unexpected irq type*/
                return;
        }
}