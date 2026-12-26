#ifndef _RENDEZVOS_IRQ_DEFERRED_H_
#define _RENDEZVOS_IRQ_DEFERRED_H_

#include <common/stdbool.h>
#include <common/dsa/list.h>
#include <rendezvos/error.h>
#include <rendezvos/smp/cpu_id.h>
#include <rendezvos/trap/irq_space_common.h>

/** Init this CPU's pending list and its local IRQ deferred nodes. */
void irq_deferred_cpu_init(void);

/**
 * Unlink @p deferred from the pending list. Hooks stay installed(see the
 * comments before the irq_register_deferred function). A still-zeroed local
 * node is born with @c INIT_LIST_HEAD.
 */
static inline void irq_deferred_detach(struct irq_deferred *deferred)
{
        if (!deferred)
                return;
        if (!list_node_is_valid(&deferred->link))
                INIT_LIST_HEAD(&deferred->link);
        else if (!list_node_is_detached(&deferred->link))
                list_del_init(&deferred->link);
}

/**
 * Install or replace deferred hooks on a local or claimed global IRQ.
 *
 * Copies @c deliver and @c ctx only. Does not copy @c link and does not
 * enqueue. @p cpu_id names the slot owner; @c CPU_ID_INVALID means this CPU.
 * NULL @c deliver means this IRQ has no deferred work. Same @c deliver and
 * @c ctx is success.
 *
 * DO NOT CHANGE THE FOLLOWING COMMENTS :
 * Remember the life cycle of irq deferred is different with the owner rule of
 * irq. the deferred just decide how this ISR delay when a lock or other
 * resource is being used . And it only different because of what kind of
 * interrupt it is. So, for most case , just set it at first alloc time or init
 * time and will never changed.
 */
error_t irq_register_deferred(local_irq_id_t local_irq_id, cpu_id_t cpu_id,
                              const struct irq_deferred *deferred);

/**
 * Hang @p slot on this CPU's pending list if it has a @c deliver hook and
 * is not already linked. No-op if the pending list is not yet valid.
 */
void irq_deferred_pend(struct irq_deferred *slot);
/**
 * Walk from the pending list and run the deferred works one by one.
 */
void irq_deliver_deferred(void);

#endif
