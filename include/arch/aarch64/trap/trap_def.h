#ifndef _RENDEZVOS_TRAP_DEF_H_
#define _RENDEZVOS_TRAP_DEF_H_

/**
 * In order to put 64 sync trap and irqs into one vector, we add this offset.
 * The first 64 number is used for sync trap, and the later part is irqs.
 */
#define AARCH64_IRQ_OFFSET 64

#define TRAP_TYPE_SYNC      1
#define TRAP_TYPE_IRQ       2
#define TRAP_TYPE_FIQ       3
#define AARCH64_TRAP_ID_FIQ (U32_MAX - 1)

/*esr*/
#define AARCH64_ESR_EC_SHIFT 26
#define AARCH64_ESR_IL_SHIFT 25
#endif