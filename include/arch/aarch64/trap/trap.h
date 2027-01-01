#ifndef _RENDEZVOS_AARCH64_TRAP_H_
#define _RENDEZVOS_AARCH64_TRAP_H_
#include <common/types.h>
#include <arch/aarch64/sys_ctrl_def.h>
#include <arch/aarch64/gic/gic.h>
#include <rendezvos/smp/cpu_id.h>
#include <rendezvos/trap/trap_common.h>
#include "irq_space.h"
#include "trap_def.h"

#define TRAP_ID(trap_info) (((union irq_source)trap_info).id)

/*
 * aarch64 specific trap information structure.
 *
 * Contains TRAP_COMMON fields and ARM-specific parsed information.
 * Does NOT duplicate trap_frame fields (ESR, FAR, etc.),
 * instead stores reference to trap_frame for accessing them.
 */
struct aarch64_trap_info {
        TRAP_COMMON

        /* ARM-specific parsed fields */
        struct {
                u32 ec : 6; /* Exception Class [5:0] */
                u32 iss : 25; /* Instruction Specific Syndrome [24:0] */
                u8 dfsc : 6; /* Data Fault Status Code */
                u8 ifsc : 6; /* Instruction Fault Status Code */
                u8 wnR : 1; /* Write not Read */
                u8 isv : 1; /* Instruction Syndrome Valid */
        } esr_fields;
};

/**
 * @brief Parser and fill aarch64_trap_info from a trap_frame
 * including TRAP_COMMON and ESR fields.
 */
void arch_populate_trap_info(struct trap_frame *tf,
                             struct aarch64_trap_info *info);

/*
 * EC → class + inherit. Index is ESR.EC / local trap id in
 * [0, AARCH64_IRQ_OFFSET). 
 */
extern const struct arch_trap_desc aarch64_ec_map[AARCH64_IRQ_OFFSET];

struct trap_frame {
        u64 trap_info;
        u64 REGS[31];

        u64 SPSR;
        u64 ELR;
        u64 SP;
        u64 ESR;
        u64 FAR;
        u64 HPFAR;
};
/*
 * Cross arch macro for kernel using the same macro.
 * which means the syscall args and syscall id using what reg.
 */
#define ARCH_SYSCALL_ID    REGS[8]
#define ARCH_SYSCALL_RET   REGS[0]
#define ARCH_SYSCALL_ARG_1 REGS[0]
#define ARCH_SYSCALL_ARG_2 REGS[1]
#define ARCH_SYSCALL_ARG_3 REGS[2]
#define ARCH_SYSCALL_ARG_4 REGS[3]
#define ARCH_SYSCALL_ARG_5 REGS[4]
#define ARCH_SYSCALL_ARG_6 REGS[5]

#define AARCH64_ESR_EC_MASK (0xffUL << AARCH64_ESR_EC_SHIFT)
#define AARCH64_ESR_GET_EC(esr_value) \
        (((u64)(esr_value)&AARCH64_ESR_EC_MASK) >> AARCH64_ESR_EC_SHIFT)

/**
 * @brief Set VBAR_EL1 to trap_vec_table and enable IRQ.
 */
void arch_init_interrupt(void);

/**
 * @brief if this trap have not register a handler, using this default handler.
 * it just print the trap frame and just return.
 * a panic is recommend after this function.
 */
void arch_unknown_trap_handler(struct trap_frame *tf);

/**
 * @brief whether this trap comes from kernel, if so, return true, else false.
 */
static inline bool arch_int_from_kernel(struct trap_frame *tf)
{
        return SPSR_EL1_M_3_0(tf->SPSR) != SPSR_EL1_M_64_EL0;
}

/**
 * @brief get faulting VA after sync abort from tf->FAR(FAR_ELx); 0 if @p tf is
 * NULL.
 */
static inline vaddr arch_get_fault_addr(struct trap_frame *tf)
{
        return tf ? (vaddr)tf->FAR : (vaddr)0;
}
#endif