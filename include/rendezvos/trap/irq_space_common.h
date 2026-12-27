#ifndef _RENDEZVOS_IRQ_SPACE_COMMON_H_
#define _RENDEZVOS_IRQ_SPACE_COMMON_H_

#include <common/stddef.h>
#include <common/types.h>
#include <common/stdbool.h>
#include <common/bit.h>
#include <common/atomic.h>
#include <common/refcount.h>
#include <common/dsa/list.h>
#include <rendezvos/ipc/ipc.h>
#include <rendezvos/smp/cpu_id.h>

/* Forward declaration (defined in arch-specific trap.h) */
struct trap_frame;
/* Defined in irq_space.h after arch entry type is known. */
struct irq_space;

/**
 * Software irq number.
 */
typedef size_t local_irq_id_t;
typedef size_t global_irq_id_t;

/**
 * Bind a claimed global IRQ to an @c ipc_dest.
 * @c dest must name exactly one of thread / port. Both NULL unbinds.
 * Both set is @c -E_IN_PARAM.
 * Port path: @c dest.port_put NULL → @c free_message_port_ref.
 *
 * The same type is the bind request and the payload stored on the global
 * IRQ entry. Bind copies this payload onto the entry and takes one dest ref.
 * Only the IRQ owner CPU writes or reads @c dest.
 */
struct irq_notify_bind {
        struct ipc_dest dest;
        u32 module;
        u32 opcode;
        i64 token;
};

/**
 * Device-side IRQ ack run in the ISR before notify.
 * Distinct from controller EOI in @c trap_handler.
 */
struct irq_ack {
        void (*fn)(void *ctx);
        void *ctx;
};

/**
 * Optional deferred work on a local or claimed global IRQ.
 * Leave-path delivery calls @c deliver; it does not name timer or notify.
 * @c deliver returns true if this IRQ still owes deferred work and must stay
 * on the pending list. NULL @c deliver means no deferred work.
 * Once installed, the hooks stay until a later register replaces them.
 * @c link is used only while this IRQ is on the pending list.
 */
struct irq_deferred {
        bool (*deliver)(void *ctx);
        void *ctx;
        struct list_entry link;
};

/**
 * Fields shared by every arch's @c struct arch_global_irq.
 * Arch headers embed this macro, then append arch-only fields (controller
 * topology). @c space selects how enable/disable/eoi program hardware.
 * Machine-wide @c global_irq_id is not stored here — it is the registry /
 * space span coordinate used at alloc/lookup time.
 *
 * Entry lifetime (recyclable slot; memory freed only with the space):
 *   @c IRQ_ATTR_USED — alloc admission (CAS). Owner-exclusive ops apply from
 *   line enable until free; before enable, other CPUs may touch soft state
 *   (migrate). No per-entry refcount. Claimed global delivery is always
 *   @c irq_notify_isr; there is no per-entry ISR pointer.
 * Local IRQs use @c struct local_irq and do not carry this bind payload.
 *
 * @c ack and @c notify are delivery state, not occupancy. Space creation
 * zeros them. @c irq_global_free unclaims USED and does not clear them.
 * Unload unbinds dest and clears ack separately.
 */
#define GLOBAL_IRQ_COMMON                                              \
        atomic64_t irq_attr; /* CAS USED at alloc; NEED_EOI, … */    \
        local_irq_id_t local_irq_id; /* per-CPU id mapped on cpu_id */ \
        cpu_id_t cpu_id;                                               \
        struct irq_space *space;                                       \
        struct irq_ack ack;                                            \
        struct irq_deferred deferred;                                  \
        struct irq_notify_bind notify;

#define IRQ_NO_ATTR (0ull)
/* trap_handler need EOI after the ISR returns */
#define IRQ_NEED_EOI BIT_U64(0)
/* this irq has been used */
#define IRQ_ATTR_USED BIT_U64(1)

/* No valid global_irq_id (not owned by any registered space range). */
#define IRQ_GLOBAL_ID_INVALID ((global_irq_id_t)-1)
/* No valid local_irq_id, or entry unset. */
#define IRQ_LOCAL_ID_INVALID ((local_irq_id_t)-1)

#endif
