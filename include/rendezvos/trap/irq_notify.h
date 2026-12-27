#ifndef _RENDEZVOS_IRQ_NOTIFY_H_
#define _RENDEZVOS_IRQ_NOTIFY_H_

#include <common/stdbool.h>
#include <common/types.h>
#include <rendezvos/error.h>
#include <rendezvos/ipc/ipc.h>
#include <rendezvos/trap/irq_space.h>

/*
 * for normal global irq( for devices ), we just set the ISR as just send a
 * message to a target thread or port. Unbound lines ack only. Local IRQs keep
 * their registered handlers. Claimed global IRQ delivery stays in core, so
 * that we can simplify the irq reentry problem. As for local IRQs, it also need
 * register_irq_handler to put into some handlers, and should also just send
 * messages.
 */

/**
 * Send the claimed-IRQ notify. Used by @c irq_notify_isr and by leave-path
 * retry. @p ctx is the live @c struct irq_notify_bind on that entry.
 * Returns true if it still need to delay; the caller pushes it back to the
 * pending list. Return false if it no need to delay the notify message.
 * Unbound or NULL @p ctx returns false. This function does not enqueue, it just
 * try run the deferred function and judge should it deferred again.
 */
bool irq_notify_deliver_deferred(void *ctx);

/*
 * Core ISR for every claimed global IRQ. @c trap_handler calls this directly.
 */
void irq_notify_isr(struct trap_frame *tf);

/**
 * Per-CPU bring-up for remote dest bind.
 * Call once on each CPU from @c arch_start_core after @c smp_ipi_init.
 * Inits this CPU's bind IPI slot; BSP also registers the soft IPI handler.
 */
void irq_notify_bind_ipi_init(void);

/**
 * Bind or rebind the message target for a claimed global IRQ.
 * @p bind is @c struct irq_notify_bind from @c irq_space_common.h.
 * @p cpu_id is the IRQ owner (affinity). Dest is written only on that CPU:
 * same-core bind irqsave; another CPU waits on the owner IPI. Bind stores dest
 * only; it does not send and does not replay unbound IRQs. Bind takes one dest
 * ref; unbind and rebind drop it. Empty dest unbinds. @c irq_global_free does
 * not drop dest.
 */
error_t irq_notify_global_bind(cpu_id_t cpu_id, local_irq_id_t local_irq_id,
                               const struct irq_notify_bind *bind);

#endif
